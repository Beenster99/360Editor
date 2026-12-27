#include "export/FrameRenderer.h"

#include <QFile>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <rhi/qrhi.h>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

// One drawing step: a target, what it reads, and the pipeline that fills it.
struct Pass {
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> descriptor;
    std::unique_ptr<QRhiBuffer> uniforms;
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline;
};

}  // namespace

struct FrameRenderer::Impl {
    std::unique_ptr<QRhi> rhi;  // first, so it outlives everything made from it
    QSize size;
    std::unique_ptr<QRhiBuffer> clip;
    std::unique_ptr<QRhiSampler> smooth, wrap, exact;
    std::unique_ptr<QRhiTexture> source[4];  // luma and chroma of picture 0, then of picture 1
    Pass view, nv12;
    const Picture* uploaded[2] = {};
    bool prepared = false;

    bool makeTarget(Pass& p, QRhiTexture::Format format, QSize s, quint32 uniformSize) {
        p.texture.reset(rhi->newTexture(format, s, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        if (!p.texture->create()) return false;
        p.target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(p.texture.get())}));
        p.descriptor.reset(p.target->newCompatibleRenderPassDescriptor());
        p.target->setRenderPassDescriptor(p.descriptor.get());
        p.uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, uniformSize));
        p.bindings.reset(rhi->newShaderResourceBindings());
        return p.target->create() && p.uniforms->create();
    }

    bool makePipeline(Pass& p, const char* fragment) {
        p.pipeline.reset(rhi->newGraphicsPipeline());
        p.pipeline->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")},
                                     {QRhiShaderStage::Fragment, loadShader(fragment)}});
        p.pipeline->setVertexInputLayout({});
        p.pipeline->setShaderResourceBindings(p.bindings.get());
        p.pipeline->setRenderPassDescriptor(p.descriptor.get());
        return p.pipeline->create();
    }

    bool ensureSource(int i, QRhiTexture::Format format, QSize s, bool& changed) {
        auto& t = source[i];
        if (t && t->pixelSize() == s && t->format() == format) return true;
        t.reset(rhi->newTexture(format, s));
        changed = true;
        return t->create();
    }

    bool bindView(bool panorama) {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        QRhiSampler* s = panorama ? wrap.get() : smooth.get();
        view.bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, view.uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, source[0].get(), s),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, source[1].get(), s),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, source[2].get(), s),
            QRhiShaderResourceBinding::sampledTexture(5, fragment, source[3].get(), s),
        });
        return view.bindings->create();
    }

    bool bindNv12() {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        nv12.bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, nv12.uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, view.texture.get(), exact.get()),
        });
        return nv12.bindings->create();
    }

    bool init(QSize s) {
        size = s;
        const auto linear = QRhiSampler::Linear, nearest = QRhiSampler::Nearest;
        const auto clamp = QRhiSampler::ClampToEdge;
        smooth.reset(rhi->newSampler(linear, linear, QRhiSampler::None, clamp, clamp));
        wrap.reset(rhi->newSampler(linear, linear, QRhiSampler::None, QRhiSampler::Repeat, clamp));
        exact.reset(rhi->newSampler(nearest, nearest, QRhiSampler::None, clamp, clamp));
        clip.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        if (!smooth->create() || !wrap->create() || !exact->create() || !clip->create()) return false;
        bool changed = false;
        for (int i = 0; i < 4; ++i)
            if (!ensureSource(i, i % 2 ? QRhiTexture::RG8 : QRhiTexture::R8, QSize(16, 16), changed)) return false;

        // More than 8 bits in between, so 10-bit footage is rounded only once.
        const auto deep = QRhiTexture::RGBA16F;
        const auto rgb = rhi->isTextureFormatSupported(deep, QRhiTexture::RenderTarget) ? deep : QRhiTexture::RGBA8;
        return makeTarget(view, rgb, size, sizeof(ViewUniforms)) && bindView(false) &&
               makePipeline(view, ":/e360/view.frag.qsb") &&
               makeTarget(nv12, QRhiTexture::R8, {size.width(), size.height() * 3 / 2}, 16) && bindNv12() &&
               makePipeline(nv12, ":/e360/nv12.frag.qsb");
    }

    bool upload(QRhiResourceUpdateBatch* batch, const ClipInfo& info, const FrameSet& frames) {
        bool changed = !prepared;
        for (int p = 0; p < 2; ++p) {
            const Picture* pic = frames.picture[p].get();
            if (!pic) continue;
            const QSize full(pic->width(), pic->height());
            const QSize sizes[2] = {full, {(full.width() + 1) / 2, (full.height() + 1) / 2}};
            const QRhiTexture::Format formats[2] = {pic->tenBit() ? QRhiTexture::R16 : QRhiTexture::R8,
                                                    pic->tenBit() ? QRhiTexture::RG16 : QRhiTexture::RG8};
            for (int i = 0; i < 2; ++i) {
                if (!ensureSource(p * 2 + i, formats[i], sizes[i], changed)) return false;
                const auto stride = quint32(pic->stride(i));
                QRhiTextureSubresourceUploadDescription desc(pic->plane(i), stride * quint32(sizes[i].height()));
                desc.setDataStride(stride);
                desc.setSourceSize(sizes[i]);
                batch->uploadTexture(source[p * 2 + i].get(), QRhiTextureUploadDescription({0, 0, desc}));
            }
        }
        return !changed || bindView(info.projection == Projection::Equirect);
    }

    void run(QRhiCommandBuffer* cb, Pass& p, QRhiResourceUpdateBatch* batch) {
        const QSize s = p.texture->pixelSize();
        cb->beginPass(p.target.get(), Qt::black, {1.0f, 0}, batch);
        cb->setGraphicsPipeline(p.pipeline.get());
        cb->setViewport({0, 0, float(s.width()), float(s.height())});
        cb->setShaderResources();
        cb->draw(3);
        cb->endPass();
    }
};

FrameRenderer::FrameRenderer() : d(std::make_unique<Impl>()) {}
FrameRenderer::~FrameRenderer() = default;

std::unique_ptr<FrameRenderer> FrameRenderer::create(int width, int height, QOffscreenSurface* surface,
                                                     std::string& error) {
    std::unique_ptr<FrameRenderer> r(new FrameRenderer);
#ifdef Q_OS_WIN
    Q_UNUSED(surface);
    QRhiD3D11InitParams params;
    r->d->rhi.reset(QRhi::create(QRhi::D3D11, &params));
#else
    QRhiGles2InitParams params;
    params.fallbackSurface = surface;
    // Outside the core profile Qt reads an R8 texture's alpha instead of its red.
    params.format.setVersion(3, 3);
    params.format.setProfile(QSurfaceFormat::CoreProfile);
    r->d->rhi.reset(QRhi::create(QRhi::OpenGLES2, &params));
#endif
    if (!r->d->rhi) {
        error = "The graphics card could not be started for the export.";
        return nullptr;
    }
    if (!r->d->init({width, height})) {
        error = "The graphics card could not make room for the export. Close other programs that use it and try again.";
        return nullptr;
    }
    return r;
}

bool FrameRenderer::draw(const ClipInfo& clip, const FrameSet& frames, const CameraPose& pose,
                         const Rotation& bodyFromView, QByteArray& nv12, std::string& error) {
    QRhi* rhi = d->rhi.get();
    QRhiCommandBuffer* cb = nullptr;
    if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) {
        error = "The graphics card stopped responding during the export.";
        return false;
    }
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    // The same source frame can be drawn again when the export has more frames per second than the clip.
    if (d->uploaded[0] != frames.picture[0].get() || d->uploaded[1] != frames.picture[1].get()) {
        if (!d->upload(batch, clip, frames)) {
            batch->release();
            rhi->endOffscreenFrame();
            error = "The graphics card ran out of room for this clip.";
            return false;
        }
        d->uploaded[0] = frames.picture[0].get();
        d->uploaded[1] = frames.picture[1].get();
    }
    const auto u = makeUniforms(clip, *frames.picture[0], pose, d->size.width(), d->size.height(), bodyFromView);
    batch->updateDynamicBuffer(d->view.uniforms.get(), 0, sizeof u, &u);
    if (!d->prepared) {
        const QMatrix4x4 correction = rhi->clipSpaceCorrMatrix();
        batch->updateDynamicBuffer(d->clip.get(), 0, 64, correction.constData());
        const qint32 info[4] = {rhi->isYUpInFramebuffer() ? 1 : 0, 0, d->size.width(), d->size.height()};
        batch->updateDynamicBuffer(d->nv12.uniforms.get(), 0, sizeof info, info);
        d->prepared = true;
    }
    d->run(cb, d->view, batch);
    d->run(cb, d->nv12, nullptr);

    QRhiReadbackResult result;
    QRhiResourceUpdateBatch* read = rhi->nextResourceUpdateBatch();
    read->readBackTexture(QRhiReadbackDescription(d->nv12.texture.get()), &result);
    cb->resourceUpdate(read);
    // Waits for the graphics card, so the read-back is complete afterwards.
    const bool ok = rhi->endOffscreenFrame() == QRhi::FrameOpSuccess;
    if (!ok || result.data.size() != qsizetype(d->size.width()) * d->size.height() * 3 / 2) {
        error = "The graphics card stopped responding during the export.";
        return false;
    }
    nv12 = std::move(result.data);
    return true;
}

}  // namespace e360
