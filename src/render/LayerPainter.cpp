#include "render/LayerPainter.h"

#include <QFile>
#include <QMatrix4x4>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

// The frame at the other end of a layer that is in between two.
Layer endOf(const Layer& layer) {
    Layer end = layer;
    end.frames = layer.between->after;
    end.bodyFromView = layer.between->bodyFromView;
    end.shadow = layer.between->shadow;
    end.between.reset();
    return end;
}

}  // namespace

LayerPainter::LayerPainter(QRhi* rhi) : m_rhi(rhi), m_join(rhi), m_shadow(rhi), m_look(rhi), m_effects(rhi) {
    for (auto& t : m_source) t = std::make_unique<PictureTextures>(rhi);
    const auto linear = QRhiSampler::Linear;
    const auto clamp = QRhiSampler::ClampToEdge;
    m_smooth.reset(rhi->newSampler(linear, linear, QRhiSampler::None, clamp, clamp));
    // A 360 panorama joins up left to right.
    m_wrap.reset(rhi->newSampler(linear, linear, QRhiSampler::None, QRhiSampler::Repeat, clamp));
    m_correction.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
    m_view.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(ViewUniforms)));
    m_smooth->create();
    m_wrap->create();
    m_correction->create();
    m_view->create();
    m_bindings.reset(rhi->newShaderResourceBindings());
    bind();
}

bool LayerPainter::bind() {
    const auto fragment = QRhiShaderResourceBinding::FragmentStage;
    QRhiSampler* s = m_clip && m_clip->projection == Projection::Equirect ? m_wrap.get() : m_smooth.get();
    m_bindings->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, m_correction.get()),
        QRhiShaderResourceBinding::uniformBuffer(1, fragment, m_view.get()),
        QRhiShaderResourceBinding::sampledTexture(2, fragment, m_source[0]->luma(), s),
        QRhiShaderResourceBinding::sampledTexture(3, fragment, m_source[0]->chroma(), s),
        QRhiShaderResourceBinding::sampledTexture(4, fragment, m_source[1]->luma(), s),
        QRhiShaderResourceBinding::sampledTexture(5, fragment, m_source[1]->chroma(), s),
        m_look.binding(),
        m_shadow.binding(),
    });
    return m_bindings->create();
}

void LayerPainter::forget() {
    m_clip.reset();
    m_effects.forget();
    for (auto& p : m_loaded) p.reset();
}

bool LayerPainter::load(const Layer& layer, QRhiResourceUpdateBatch* batch) {
    m_made = false;
    m_replaced = m_clip != layer.clip;
    if (m_replaced) {
        forget();
        m_join.forget();
        m_shadow.forget();
        m_clip = layer.clip;
    }
    bool ok = true;
    for (int p = 0; p < 2; ++p) {
        const auto& picture = layer.frames.picture[p];
        if (!picture || m_loaded[p] == picture) continue;
        switch (m_source[p]->load(*picture, batch, m_replaced)) {
            case PictureTextures::Route::Direct: ++m_direct; break;
            case PictureTextures::Route::Memory: ++m_memory; break;
            case PictureTextures::Route::Failed: ok = false; continue;
        }
        m_loaded[p] = picture;
    }
    const bool look = m_look.load(layer.look, batch);
    if (m_replaced || look) ok = bind() && ok;
    if (layer.between) {
        // A painter of its own sees every frame in order too, so its lens join comes out the same as here a frame later.
        if (!m_after) m_after = std::make_unique<LayerPainter>(m_rhi);
        ok = m_after->load(endOf(layer), batch) && ok;
    }
    return ok;
}

bool LayerPainter::compare(const Layer& layer, QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch) {
    const bool replaced = std::exchange(m_replaced, false);
    bool used = false;
    // Whoever uses up the batch leaves the next one a new one.
    const auto step = [&](auto&& draw) {
        if (draw()) batch = m_rhi->nextResourceUpdateBatch(), used = true;
    };
    step([&] { return m_join.draw(cb, batch, m_source, replaced, *layer.clip, layer.frames, layer.join); });
    step([&] { return m_shadow.draw(cb, batch, m_source, replaced, *layer.clip, layer.frames, m_join.fix(), layer.shadow); });
    if (layer.between) step([&] { return m_after->compare(endOf(layer), cb, batch); });
    if (used) batch->release();
    return used;
}

bool LayerPainter::startBetween(const Layer& layer, QSize size, QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch) {
    if (!layer.between) return false;
    if (!m_between) m_between = std::make_unique<BetweenPass>(m_rhi);
    if (!m_between->prepare(size, batch)) {
        qWarning("no room for a frame in between");
        return false;
    }
    if (!m_end) m_end = pipeline(m_rhi, m_bindings.get(), ":/e360/view.frag.qsb", m_between->target(), 1);
    if (!m_end) return false;
    aim(layer, size, batch);
    m_after->aim(endOf(layer), size, batch);
    m_between->run(cb, batch, [&] { draw(cb, m_end.get(), m_bindings.get(), size, 1, 1); },
                   [&] { draw(cb, m_end.get(), m_after->m_bindings.get(), size, 1, 1); });
    return true;
}

bool LayerPainter::finishBetween(const Layer& layer, QRhiResourceUpdateBatch* batch) {
    m_made = layer.between && m_between && m_between->find(*layer.between, batch);
    return m_made;
}

void LayerPainter::aim(const Layer& layer, QSize size, QRhiResourceUpdateBatch* batch) {
    auto u = makeUniforms(*layer.clip, *layer.frames.picture[0], layer.pose, size.width(), size.height(), layer.bodyFromView,
                                m_join.fix(), m_look.size(), layer.framing);
    if (layer.sweep) addSweep(u, *layer.sweep, size.width(), size.height(), layer.bodyFromView, layer.framing);
    m_shadow.apply(u, layer.shadow, batch);
    batch->updateDynamicBuffer(m_view.get(), 0, sizeof u, &u);
    const QMatrix4x4 correction = m_rhi->clipSpaceCorrMatrix();
    batch->updateDynamicBuffer(m_correction.get(), 0, 64, correction.constData());
}

bool LayerPainter::applyEffects(const Layer& layer, QSize size, QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch) {
    m_changed = (layer.effects.any() || m_made) && m_effects.prepare(layer, size, batch);
    if (m_changed && !m_first) m_first = pipeline(m_rhi, m_bindings.get(), ":/e360/view.frag.qsb", m_effects.target(), 1);
    if (m_changed && !m_first) m_changed = false;
    if (m_changed && m_made && !m_mixed) m_mixed = pipeline(m_rhi, m_between->result(), ":/e360/between.frag.qsb", m_effects.target(), 1);
    m_made = m_made && m_mixed;
    if (!m_changed) {
        if (layer.effects.any()) qWarning("no room for the effects");
        return false;
    }
    // A frame made in between comes this way even without effects.
    m_effects.run(cb, batch, [&] {
        if (m_made) draw(cb, m_mixed.get(), m_between->result(), size, 1, 1);
        else draw(cb, m_first.get(), m_bindings.get(), size, 1, 1);
    });
    return true;
}

std::unique_ptr<QRhiGraphicsPipeline> LayerPainter::pipeline(QRhi* rhi, QRhiShaderResourceBindings* bindings, const char* fragment,
                                                             QRhiRenderPassDescriptor* target, int samples) {
    std::unique_ptr<QRhiGraphicsPipeline> p(rhi->newGraphicsPipeline());
    p->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")},
                        {QRhiShaderStage::Fragment, loadShader(fragment)}});
    p->setVertexInputLayout({});
    p->setSampleCount(samples);
    p->setFlags(QRhiGraphicsPipeline::UsesBlendConstants | QRhiGraphicsPipeline::UsesScissor);
    QRhiGraphicsPipeline::TargetBlend over;
    over.enable = true;
    over.srcColor = over.srcAlpha = QRhiGraphicsPipeline::ConstantColor;
    over.dstColor = over.dstAlpha = QRhiGraphicsPipeline::OneMinusConstantColor;
    p->setTargetBlends({over});
    p->setShaderResourceBindings(bindings);
    p->setRenderPassDescriptor(target);
    if (!p->create()) return nullptr;
    return p;
}

LayerPipelines LayerPainter::pipelines(QRhi* rhi, LayerPainter& any, QRhiRenderPassDescriptor* target, int samples) {
    LayerPipelines p{pipeline(rhi, any.m_bindings.get(), ":/e360/view.frag.qsb", target, samples),
                     pipeline(rhi, any.m_effects.result(), ":/e360/effects.frag.qsb", target, samples)};
    if (!p) return {};
    return p;
}

void LayerPainter::draw(QRhiCommandBuffer* cb, const LayerPipelines& p, QSize size, double strength, double part) {
    if (m_changed) draw(cb, p.effects.get(), m_effects.result(), size, strength, part);
    else draw(cb, p.plain.get(), m_bindings.get(), size, strength, part);
}

void LayerPainter::draw(QRhiCommandBuffer* cb, QRhiGraphicsPipeline* pipeline, QRhiShaderResourceBindings* bindings, QSize size,
                        double strength, double part) {
    const int width = int(std::lround(part * size.width()));
    if (strength <= 0 || width <= 0) return;
    cb->setGraphicsPipeline(pipeline);
    cb->setViewport({0, 0, float(size.width()), float(size.height())});
    cb->setScissor({0, 0, width, size.height()});
    cb->setBlendConstants(QColor::fromRgbF(float(strength), float(strength), float(strength), float(strength)));
    cb->setShaderResources(bindings);
    cb->draw(3);
}

void LayerPair::draw(QRhiCommandBuffer* cb, const LayerPipelines& p, QSize size, int own, bool two, const Mix& mix) {
    LayerPainter &mine = m_painter[own], &other = m_painter[1 - own];
    if (mix.ownOnTop) {
        if (two) other.draw(cb, p, size, mix.other, 1);
        mine.draw(cb, p, size, mix.own, mix.wiping && two ? mix.wipe : 1);
    } else {
        mine.draw(cb, p, size, mix.own, 1);
        if (two) other.draw(cb, p, size, mix.other, mix.wiping ? mix.wipe : 1);
    }
}

}  // namespace e360
