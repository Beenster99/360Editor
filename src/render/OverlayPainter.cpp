#include "render/OverlayPainter.h"

#include <QFile>
#include <QMatrix4x4>

namespace e360 {
namespace {

struct Uniforms {
    float correction[16];
    float place[4];  // left, bottom, width and height, in clip space
    float strength[4];
};

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

}  // namespace

std::unique_ptr<OverlayPainter::Item> OverlayPainter::make(const std::shared_ptr<const QImage>& image, QRhiResourceUpdateBatch* batch) {
    auto item = std::make_unique<Item>();
    item->image = image;
    item->texture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, image->size()));
    item->uniforms.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Uniforms)));
    if (!item->texture->create() || !item->uniforms->create()) return nullptr;
    item->bindings.reset(m_rhi->newShaderResourceBindings());
    const auto both = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    item->bindings->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, both, item->uniforms.get()),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, item->texture.get(), m_smooth.get()),
    });
    if (!item->bindings->create()) return nullptr;
    if (batch) batch->uploadTexture(item->texture.get(), image->convertToFormat(QImage::Format_RGBA8888_Premultiplied));
    return item;
}

std::unique_ptr<OverlayPainter> OverlayPainter::create(QRhi* rhi, QRhiRenderPassDescriptor* target, int samples) {
    std::unique_ptr<OverlayPainter> p(new OverlayPainter);
    p->m_rhi = rhi;
    const auto linear = QRhiSampler::Linear;
    const auto clamp = QRhiSampler::ClampToEdge;
    p->m_smooth.reset(rhi->newSampler(linear, linear, QRhiSampler::None, clamp, clamp));
    if (!p->m_smooth->create()) return nullptr;
    p->m_layout = p->make(std::make_shared<QImage>(1, 1, QImage::Format_RGBA8888_Premultiplied), nullptr);
    if (!p->m_layout) return nullptr;
    p->m_pipeline.reset(rhi->newGraphicsPipeline());
    p->m_pipeline->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/overlay.vert.qsb")},
                                    {QRhiShaderStage::Fragment, loadShader(":/e360/overlay.frag.qsb")}});
    p->m_pipeline->setVertexInputLayout({});
    p->m_pipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    p->m_pipeline->setSampleCount(samples);
    QRhiGraphicsPipeline::TargetBlend over;
    over.enable = true;
    over.srcColor = over.srcAlpha = QRhiGraphicsPipeline::One;
    over.dstColor = over.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    p->m_pipeline->setTargetBlends({over});
    p->m_pipeline->setShaderResourceBindings(p->m_layout->bindings.get());
    p->m_pipeline->setRenderPassDescriptor(target);
    return p->m_pipeline->create() ? std::move(p) : nullptr;
}

bool OverlayPainter::load(const std::vector<Overlay>& overlays, QRhiResourceUpdateBatch* batch) {
    bool ok = true;
    m_order.clear();
    for (auto& i : m_items) i->used = false;
    for (const Overlay& o : overlays) {
        if (!o.image || o.image->isNull() || o.strength <= 0) continue;
        auto found = std::find_if(m_items.begin(), m_items.end(), [&](const auto& i) { return !i->used && i->image == o.image; });
        if (found == m_items.end()) {
            auto item = make(o.image, batch);
            if (!item) {
                ok = false;
                continue;
            }
            found = m_items.insert(m_items.end(), std::move(item));
        }
        (*found)->used = true;
        Uniforms u;
        const QMatrix4x4 correction = m_rhi->clipSpaceCorrMatrix();
        std::copy_n(correction.constData(), 16, u.correction);
        const QRectF& r = o.place;
        const float place[4] = {float(r.left() * 2 - 1), float(1 - r.bottom() * 2), float(r.width() * 2), float(r.height() * 2)};
        std::copy_n(place, 4, u.place);
        std::fill_n(u.strength, 4, float(std::min(1.0, o.strength)));
        batch->updateDynamicBuffer((*found)->uniforms.get(), 0, sizeof u, &u);
        m_order.push_back(found->get());
    }
    // One that is gone for good would otherwise stay on the graphics card.
    std::erase_if(m_items, [](const auto& i) { return !i->used; });
    return ok;
}

void OverlayPainter::draw(QRhiCommandBuffer* cb, QSize size) {
    if (m_order.empty()) return;
    cb->setGraphicsPipeline(m_pipeline.get());
    cb->setViewport({0, 0, float(size.width()), float(size.height())});
    for (Item* i : m_order) {
        cb->setShaderResources(i->bindings.get());
        cb->draw(4);
    }
}

}  // namespace e360
