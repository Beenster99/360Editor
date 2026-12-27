#include "export/FrameRenderer.h"

#include "render/LayerPainter.h"
#include "render/OverlayPainter.h"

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
    std::unique_ptr<QRhiSampler> exact;
    std::unique_ptr<LayerPair> layers;
    LayerPipelines onView;
    std::unique_ptr<OverlayPainter> over;
    Pass view, yuv;
    bool prepared = false;
    int64_t direct = 0;
    QRhiCommandBuffer* commands = nullptr;  // of the frame being drawn

    bool makeTarget(Pass& p, QRhiTexture::Format format, QSize s) {
        p.texture.reset(rhi->newTexture(format, s, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        if (!p.texture->create()) return false;
        p.target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(p.texture.get())}));
        p.descriptor.reset(p.target->newCompatibleRenderPassDescriptor());
        p.target->setRenderPassDescriptor(p.descriptor.get());
        return p.target->create();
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

    bool bindYuv() {
        yuv.uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16));
        yuv.bindings.reset(rhi->newShaderResourceBindings());
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        yuv.bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, yuv.uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, view.texture.get(), exact.get()),
        });
        return yuv.uniforms->create() && yuv.bindings->create();
    }

    bool init(QSize s) {
        size = s;
        const auto nearest = QRhiSampler::Nearest;
        const auto clamp = QRhiSampler::ClampToEdge;
        exact.reset(rhi->newSampler(nearest, nearest, QRhiSampler::None, clamp, clamp));
        clip.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        if (!exact->create() || !clip->create()) return false;
        layers = std::make_unique<LayerPair>(rhi.get());

        // More than 8 bits in between, so 10-bit footage is rounded only once.
        const auto deep = QRhiTexture::RGBA16F;
        const auto rgb = rhi->isTextureFormatSupported(deep, QRhiTexture::RenderTarget) ? deep : QRhiTexture::RGBA8;
        if (!makeTarget(view, rgb, size)) return false;
        onView = LayerPainter::pipelines(rhi.get(), (*layers)[0], view.descriptor.get(), 1);
        over = OverlayPainter::create(rhi.get(), view.descriptor.get(), 1);
        return onView && over && makeTarget(yuv, QRhiTexture::R8,
                          {layout == PixelLayout::Nv12 ? size.width() : size.width() * 2, layout == PixelLayout::P210 ? size.height() * 2 : size.height() * 3 / 2}) && bindYuv() &&
               makePipeline(yuv, ":/e360/yuv.frag.qsb");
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

bool FrameRenderer::paint(const Layer& mine, const Layer* neighbour, const Mix& mix, const std::vector<Overlay>& overlays, std::string& error) {
    QRhi* rhi = d->rhi.get();
    QRhiCommandBuffer*& cb = d->commands;
    if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) {
        error = "The graphics card stopped responding during the export.";
        return false;
    }
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    if (mix.other <= 0) neighbour = nullptr;
    const int own = d->layers->choose(mine, neighbour);
    const Layer* todo[2] = {&mine, neighbour};
    const auto painter = [&](int i) -> LayerPainter& { return (*d->layers)[i ? 1 - own : own]; };
    // The same source frame can be drawn again when the export has more frames per second than the clip.
    bool loaded = true, compared = false;
    for (int i = 0; i < 2 && todo[i]; ++i) {
        loaded = painter(i).load(*todo[i], batch) && loaded;
        d->direct += painter(i).takeRoutes().first;
    }
    if (!loaded) {
        batch->release();
        rhi->endOffscreenFrame();
        error = "The graphics card ran out of room for this clip.";
        return false;
    }
    for (int i = 0; i < 2 && todo[i]; ++i)
        if (painter(i).compare(*todo[i], cb, batch)) {
            compared = true;
            batch = rhi->nextResourceUpdateBatch();
        }
    // Ending the frame waits for the graphics card, so what was read back can be used for this same picture.
    const auto turnOver = [&] {
        batch->release();
        if (rhi->endOffscreenFrame() != QRhi::FrameOpSuccess || rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) {
            error = "The graphics card stopped responding during the export.";
            return false;
        }
        batch = rhi->nextResourceUpdateBatch();
        return true;
    };
    if (compared && !turnOver()) return false;
    bool between = false;
    for (int i = 0; i < 2 && todo[i]; ++i)
        if (painter(i).startBetween(*todo[i], d->size, cb, batch)) {
            between = true;
            batch = rhi->nextResourceUpdateBatch();
        }
    if (between) {
        if (!turnOver()) return false;
        for (int i = 0; i < 2 && todo[i]; ++i) painter(i).finishBetween(*todo[i], batch);
    }
    for (int i = 0; i < 2 && todo[i]; ++i) painter(i).aim(*todo[i], d->size, batch);
    if (!d->over->load(overlays, batch)) {
        batch->release();
        rhi->endOffscreenFrame();
        error = "The graphics card ran out of room for a title.";
        return false;
    }
    if (!d->prepared) {
        const QMatrix4x4 correction = rhi->clipSpaceCorrMatrix();
        batch->updateDynamicBuffer(d->clip.get(), 0, 64, correction.constData());
        const qint32 info[4] = {rhi->isYUpInFramebuffer() ? 1 : 0, qint32(d->layout), d->size.width(), d->size.height()};
        batch->updateDynamicBuffer(d->yuv.uniforms.get(), 0, sizeof info, info);
        d->prepared = true;
    }
    for (int i = 0; i < 2 && todo[i]; ++i)
        if (painter(i).applyEffects(*todo[i], d->size, cb, batch)) batch = rhi->nextResourceUpdateBatch();
    cb->beginPass(d->view.target.get(), mix.white ? Qt::white : Qt::black, {1.0f, 0}, batch);
    d->layers->draw(cb, d->onView, d->size, own, neighbour != nullptr, mix);
    d->over->draw(cb, d->size);
    cb->endPass();
    return true;
}

bool FrameRenderer::draw(const Layer& mine, const Layer* neighbour, const Mix& mix, const std::vector<Overlay>& overlays, QByteArray& pixels, std::string& error) {
    if (!paint(mine, neighbour, mix, overlays, error)) return false;
    QRhi* rhi = d->rhi.get();
    QRhiCommandBuffer* cb = d->commands;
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

bool FrameRenderer::drawStill(const Layer& layer, const std::vector<Overlay>& overlays, QImage& image, std::string& error) {
    if (!paint(layer, nullptr, {}, overlays, error)) return false;
    QRhi* rhi = d->rhi.get();
    QRhiReadbackResult result;
    QRhiResourceUpdateBatch* read = rhi->nextResourceUpdateBatch();
    read->readBackTexture(QRhiReadbackDescription(d->view.texture.get()), &result);
    d->commands->resourceUpdate(read);
    const bool deep = d->view.texture->format() == QRhiTexture::RGBA16F;
    const int w = d->size.width(), h = d->size.height(), stride = w * (deep ? 8 : 4);
    if (rhi->endOffscreenFrame() != QRhi::FrameOpSuccess || result.data.size() != qsizetype(stride) * h) {
        error = "The graphics card stopped responding while it drew the picture.";
        return false;
    }
    const QImage raw(reinterpret_cast<const uchar*>(result.data.constData()), w, h, stride, deep ? QImage::Format_RGBX16FPx4 : QImage::Format_RGBX8888);
    image = (rhi->isYUpInFramebuffer() ? raw.mirrored() : raw).convertToFormat(QImage::Format_RGB888);
    if (!image.isNull()) return true;
    error = "There is not enough memory for the picture.";
    return false;
}

}  // namespace e360
