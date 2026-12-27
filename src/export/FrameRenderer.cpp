#include "export/FrameRenderer.h"

#include "render/JoinPass.h"
#include "render/LookTexture.h"
#include "render/PictureTextures.h"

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
    PixelLayout layout = PixelLayout::Nv12;
    std::unique_ptr<QRhiBuffer> clip;
    std::unique_ptr<QRhiSampler> smooth, wrap, exact;
    std::unique_ptr<PictureTextures> source[2];  // one for each lens
    Pass view, yuv;
    std::unique_ptr<JoinPass> join;
    std::unique_ptr<LookTexture> look;
    std::shared_ptr<const Cube> wantedLook;
    bool panorama = false;
    std::shared_ptr<const Picture> loaded[2];  // held, so that a new picture can't turn up at the same address
    bool prepared = false, sameClip = false;
    int64_t direct = 0;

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

    bool bindView() {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        QRhiSampler* s = panorama ? wrap.get() : smooth.get();
        view.bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, view.uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, source[0]->luma(), s),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, source[0]->chroma(), s),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, source[1]->luma(), s),
            QRhiShaderResourceBinding::sampledTexture(5, fragment, source[1]->chroma(), s),
            look->binding(),
        });
        return view.bindings->create();
    }

    bool bindYuv() {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        yuv.bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, yuv.uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, view.texture.get(), exact.get()),
        });
        return yuv.bindings->create();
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
        for (auto& t : source) t = std::make_unique<PictureTextures>(rhi.get());
        join = std::make_unique<JoinPass>(rhi.get());
        look = std::make_unique<LookTexture>(rhi.get());

        // More than 8 bits in between, so 10-bit footage is rounded only once.
        const auto deep = QRhiTexture::RGBA16F;
        const auto rgb = rhi->isTextureFormatSupported(deep, QRhiTexture::RenderTarget) ? deep : QRhiTexture::RGBA8;
        return makeTarget(view, rgb, size, sizeof(ViewUniforms)) && bindView() &&
               makePipeline(view, ":/e360/view.frag.qsb") &&
               makeTarget(yuv, QRhiTexture::R8,
                          {layout == PixelLayout::Nv12 ? size.width() : size.width() * 2, layout == PixelLayout::P210 ? size.height() * 2 : size.height() * 3 / 2}, 16) && bindYuv() &&
               makePipeline(yuv, ":/e360/yuv.frag.qsb");
    }

    bool load(QRhiResourceUpdateBatch* batch, const ClipInfo& info, const FrameSet& frames, bool& replaced) {
        replaced = !std::exchange(sameClip, true);
        for (int p = 0; p < 2; ++p) {
            if (!frames.picture[p] || loaded[p] == frames.picture[p]) continue;
            const auto route = source[p]->load(*frames.picture[p], batch, replaced);
            if (route == PictureTextures::Route::Failed) return false;
            if (route == PictureTextures::Route::Direct) ++direct;
            loaded[p] = frames.picture[p];
        }
        const bool other = look->load(wantedLook, batch);
        panorama = info.projection == Projection::Equirect;
        return (!replaced && !other) || bindView();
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
void FrameRenderer::setLook(std::shared_ptr<const Cube> cube) { d->wantedLook = std::move(cube); }
void FrameRenderer::changeClip() {
    d->sameClip = false;
    d->join->forget();
    for (auto& p : d->loaded) p.reset();
}
int64_t FrameRenderer::directPictures() const { return d->direct; }

std::unique_ptr<FrameRenderer> FrameRenderer::create(int width, int height, PixelLayout layout,
                                                     QOffscreenSurface* surface, std::string& error) {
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
    r->d->layout = layout;
    if (!r->d->init({width, height})) {
        error = "The graphics card could not make room for the export. Close other programs that use it and try again.";
        return nullptr;
    }
    return r;
}

bool FrameRenderer::draw(const ClipInfo& clip, const FrameSet& frames, const CameraPose& pose,
                         const Rotation& bodyFromView, const JoinSettings& join, QByteArray& pixels,
                         std::string& error) {
    QRhi* rhi = d->rhi.get();
    QRhiCommandBuffer* cb = nullptr;
    if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) {
        error = "The graphics card stopped responding during the export.";
        return false;
    }
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    // The same source frame can be drawn again when the export has more frames per second than the clip.
    bool replaced = false;
    if (!d->load(batch, clip, frames, replaced)) {
        batch->release();
        rhi->endOffscreenFrame();
        error = "The graphics card ran out of room for this clip.";
        return false;
    }
    if (d->join->draw(cb, batch, d->source, replaced, clip, frames, join)) {
        // Ending the frame waits for the graphics card, so this picture is drawn with its own answer.
        if (rhi->endOffscreenFrame() != QRhi::FrameOpSuccess || rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) {
            error = "The graphics card stopped responding during the export.";
            return false;
        }
        batch = rhi->nextResourceUpdateBatch();
    }
    const auto u = makeUniforms(clip, *frames.picture[0], pose, d->size.width(), d->size.height(), bodyFromView, d->join->fix(),
                                d->look->size());
    batch->updateDynamicBuffer(d->view.uniforms.get(), 0, sizeof u, &u);
    if (!d->prepared) {
        const QMatrix4x4 correction = rhi->clipSpaceCorrMatrix();
        batch->updateDynamicBuffer(d->clip.get(), 0, 64, correction.constData());
        const qint32 info[4] = {rhi->isYUpInFramebuffer() ? 1 : 0, qint32(d->layout), d->size.width(), d->size.height()};
        batch->updateDynamicBuffer(d->yuv.uniforms.get(), 0, sizeof info, info);
        d->prepared = true;
    }
    d->run(cb, d->view, batch);
    d->run(cb, d->yuv, nullptr);

    QRhiReadbackResult result;
    QRhiResourceUpdateBatch* read = rhi->nextResourceUpdateBatch();
    read->readBackTexture(QRhiReadbackDescription(d->yuv.texture.get()), &result);
    cb->resourceUpdate(read);
    // Waits for the graphics card, so the read-back is complete afterwards.
    const bool ok = rhi->endOffscreenFrame() == QRhi::FrameOpSuccess;
    if (!ok || result.data.size() != pictureBytes(d->layout, d->size.width(), d->size.height())) {
        error = "The graphics card stopped responding during the export.";
        return false;
    }
    pixels = std::move(result.data);
    return true;
}

}  // namespace e360
