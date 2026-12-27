#include "render/Glimpse.h"

#include "render/LookTexture.h"

#include <QFile>
#include <QMatrix4x4>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

}  // namespace

struct Glimpse::Impl {
    QRhi* rhi = nullptr;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> descriptor;
    std::unique_ptr<QRhiBuffer> clip, uniforms;
    std::unique_ptr<QRhiSampler> sampler;
    std::unique_ptr<LookTexture> look;      // empty; the shader wants one
    std::unique_ptr<QRhiTexture> noShadow;  // the same
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline;
    bool bound = false, working = false, waiting = false;
    int generation = 0;  // goes up when an answer on its way has become useless

    bool make(QSize size) {
        texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        noShadow.reset(rhi->newTexture(QRhiTexture::R8, {1, 1}));
        clip.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(ViewUniforms)));
        const auto edge = QRhiSampler::ClampToEdge;
        sampler.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, edge, edge));
        if (!texture->create() || !noShadow->create() || !clip->create() || !uniforms->create() || !sampler->create()) return false;
        look = std::make_unique<LookTexture>(rhi);
        target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(texture.get())}));
        descriptor.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(descriptor.get());
        bindings.reset(rhi->newShaderResourceBindings());
        return target->create();
    }

    bool bind(const std::unique_ptr<PictureTextures> (&from)[2]) {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, from[0]->luma(), sampler.get()),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, from[0]->chroma(), sampler.get()),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, from[1]->luma(), sampler.get()),
            QRhiShaderResourceBinding::sampledTexture(5, fragment, from[1]->chroma(), sampler.get()),
            look->binding(),
            QRhiShaderResourceBinding::sampledTexture(7, fragment, noShadow.get(), sampler.get()),
        });
        if (!bindings->create()) return false;
        if (pipeline) return true;
        pipeline.reset(rhi->newGraphicsPipeline());
        pipeline->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")},
                                   {QRhiShaderStage::Fragment, loadShader(":/e360/view.frag.qsb")}});
        pipeline->setVertexInputLayout({});
        pipeline->setShaderResourceBindings(bindings.get());
        pipeline->setRenderPassDescriptor(descriptor.get());
        return pipeline->create();
    }
};

Glimpse::Glimpse(QRhi* rhi, QSize size) : d(std::make_shared<Impl>()) {
    d->rhi = rhi;
    d->working = d->make(size);
}
Glimpse::~Glimpse() { d->working = false; }
Glimpse::operator bool() const { return d->working; }
bool Glimpse::waiting() const { return d->waiting; }
void Glimpse::replaced() { d->bound = false; }

void Glimpse::forget() {
    ++d->generation;
    d->waiting = false;
}

bool Glimpse::draw(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* updates, const std::unique_ptr<PictureTextures> (&from)[2],
                   const ViewUniforms& view, Seen seen) {
    Impl& i = *d;
    if (!i.working || i.waiting) return false;
    if (!i.bound && !(i.bound = i.bind(from))) {
        i.working = false;
        return false;
    }
    i.waiting = true;
    const QMatrix4x4 correction = i.rhi->clipSpaceCorrMatrix();
    updates->updateDynamicBuffer(i.clip.get(), 0, 64, correction.constData());
    updates->updateDynamicBuffer(i.uniforms.get(), 0, sizeof view, &view);
    const QSize size = i.texture->pixelSize();
    cb->beginPass(i.target.get(), Qt::black, {1.0f, 0}, updates);
    cb->setGraphicsPipeline(i.pipeline.get());
    cb->setViewport({0, 0, float(size.width()), float(size.height())});
    cb->setShaderResources();
    cb->draw(3);
    cb->endPass();

    // Each request has a result of its own, because one that was given up is still filled in later.
    auto* result = new QRhiReadbackResult;
    result->completed = [result, keep = std::weak_ptr<Impl>(d), size, seen = std::move(seen), mine = i.generation,
                         rowsDown = !i.rhi->isYUpInFramebuffer()] {
        const std::unique_ptr<QRhiReadbackResult> owned(result);
        const auto self = keep.lock();
        if (!self || !self->working || mine != self->generation) return;
        self->waiting = false;
        if (result->data.size() == qsizetype(size.width()) * size.height() * 4)
            seen(reinterpret_cast<const uint8_t*>(result->data.constData()), rowsDown);
    };
    QRhiResourceUpdateBatch* read = i.rhi->nextResourceUpdateBatch();
    read->readBackTexture(QRhiReadbackDescription(i.texture.get()), result);
    cb->resourceUpdate(read);
    return true;
}

}  // namespace e360
