#include "render/EffectPass.h"

#include "render/CleanPass.h"

#include <QFile>
#include <QMatrix4x4>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

// These two match blur.frag and effects.frag.
struct BlurUniforms {
    float hop[2];        // from one sample to the next, in parts of the source
    float sigma;         // in samples; 0 makes a smaller copy instead
    float yUp;
    float threshold;     // a smaller copy keeps what is brighter than this
    float side;          // it reads this many samples each way
    float unused[2];
};
struct EffectUniforms {
    float size[2], yUp, seed;
    float softEdges, sharpen, glow, vignette;
    float grain, fringe, cell, grainCell;
};

struct Target {
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiTextureRenderTarget> target;

    bool make(QRhi* rhi, QRhiTexture::Format format, QSize size, std::unique_ptr<QRhiRenderPassDescriptor>& descriptor) {
        std::unique_ptr<QRhiTexture> t(rhi->newTexture(format, size, 1, QRhiTexture::RenderTarget));
        if (!t->create()) return false;
        std::unique_ptr<QRhiTextureRenderTarget> r(rhi->newTextureRenderTarget({QRhiColorAttachment(t.get())}));
        if (!descriptor) descriptor.reset(r->newCompatibleRenderPassDescriptor());
        r->setRenderPassDescriptor(descriptor.get());
        if (!r->create()) return false;
        target = std::move(r);
        texture = std::move(t);
        return true;
    }
};

}  // namespace

struct EffectPass::Impl {
    // One picture blurred by any amount. Wide blurs work on a smaller copy, which looks the same and costs far less.
    struct Blur {
        struct Step {
            std::unique_ptr<QRhiBuffer> uniforms;
            std::unique_ptr<QRhiShaderResourceBindings> bindings;
            QRhiTexture* from = nullptr;
            Target* to = nullptr;
        };
        Target a, b;
        Step steps[3];
        int first = 0;
        bool on = false;
        QRhiTexture* result() const { return a.texture.get(); }
    };

    QRhi* rhi;
    QRhiTexture::Format format;
    std::unique_ptr<QRhiBuffer> clip, uniforms;
    std::unique_ptr<QRhiSampler> smooth;
    std::unique_ptr<QRhiTexture> nothing;
    std::unique_ptr<QRhiRenderPassDescriptor> descriptor;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline;
    std::unique_ptr<QRhiShaderResourceBindings> result;
    QRhiTexture* shown[3] = {};
    Target picture;
    Blur all, edges, glow;
    std::unique_ptr<CleanPass> clean;  // once it was needed
    bool cleaning = false;

    explicit Impl(QRhi* r) : rhi(r) {
        // More than 8 bits in between, as in the export.
        const auto deep = QRhiTexture::RGBA16F;
        format = rhi->isTextureFormatSupported(deep, QRhiTexture::RenderTarget) ? deep : QRhiTexture::RGBA8;
        clip.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(EffectUniforms)));
        const auto edge = QRhiSampler::ClampToEdge;
        smooth.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, edge, edge));
        nothing.reset(rhi->newTexture(QRhiTexture::RGBA8, {1, 1}));
        clip->create();
        uniforms->create();
        smooth->create();
        nothing->create();
        result.reset(rhi->newShaderResourceBindings());
        show(nothing.get(), nothing.get(), nothing.get());
    }

    // Room for a picture of this size. A new texture can turn up at the address of an old one, so everything is bound again.
    bool room(Target& t, QSize size) {
        if (t.texture && t.texture->pixelSize() == size) return true;
        for (Blur* b : {&all, &edges, &glow})
            for (auto& s : b->steps) s.from = nullptr;
        std::fill(std::begin(shown), std::end(shown), nullptr);
        return t.make(rhi, format, size, descriptor);
    }

    bool show(QRhiTexture* main, QRhiTexture* soft, QRhiTexture* bright) {
        if (shown[0] == main && shown[1] == soft && shown[2] == bright) return true;
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        result->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, uniforms.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, main, smooth.get()),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, soft, smooth.get()),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, bright, smooth.get()),
        });
        shown[0] = main, shown[1] = soft, shown[2] = bright;
        return result->create();
    }

    // `sigma` is in pixels of `from`.
    bool blur(Blur& b, QRhiTexture* from, double sigma, double threshold, QRhiResourceUpdateBatch* batch) {
        b.on = true;
        int shrink = 1;
        while (shrink < 16 && sigma / shrink >= 4) shrink *= 2;
        const QSize full = from->pixelSize();
        const QSize small((full.width() + shrink - 1) / shrink, (full.height() + shrink - 1) / shrink);
        if (!room(b.a, small) || !room(b.b, small)) return false;
        const bool copy = shrink > 1 || threshold > 0;
        b.first = copy ? 0 : 1;
        // Shrinking and growing back blur a little too.
        const double each = shrink > 1 ? std::sqrt(sigma * sigma / shrink / shrink - 0.25) : std::max(sigma, 0.01);
        const float yUp = rhi->isYUpInFramebuffer() ? 1.0f : 0.0f;
        const float x = 1.0f / float(small.width()), y = 1.0f / float(small.height());
        const BlurUniforms u[3] = {{{x, y}, 0, yUp, float(threshold), float(std::max(1, shrink / 2)), {}},
                                   {{x, 0}, float(each), yUp, 0, 0, {}},
                                   {{0, y}, float(each), yUp, 0, 0, {}}};
        QRhiTexture* const sources[3] = {from, copy ? b.a.texture.get() : from, b.b.texture.get()};
        Target* const targets[3] = {&b.a, &b.b, &b.a};
        for (int i = b.first; i < 3; ++i) {
            Blur::Step& s = b.steps[i];
            if (!s.uniforms) {
                s.uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(BlurUniforms)));
                s.bindings.reset(rhi->newShaderResourceBindings());
                if (!s.uniforms->create()) return false;
            }
            s.to = targets[i];
            if (s.from != sources[i]) {
                s.from = sources[i];
                const auto fragment = QRhiShaderResourceBinding::FragmentStage;
                s.bindings->setBindings({
                    QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
                    QRhiShaderResourceBinding::uniformBuffer(1, fragment, s.uniforms.get()),
                    QRhiShaderResourceBinding::sampledTexture(2, fragment, s.from, smooth.get()),
                });
                if (!s.bindings->create()) return false;
            }
            batch->updateDynamicBuffer(s.uniforms.get(), 0, sizeof u[i], &u[i]);
        }
        if (pipeline) return true;
        pipeline.reset(rhi->newGraphicsPipeline());
        pipeline->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")},
                                   {QRhiShaderStage::Fragment, loadShader(":/e360/blur.frag.qsb")}});
        pipeline->setVertexInputLayout({});
        pipeline->setShaderResourceBindings(b.steps[2].bindings.get());
        pipeline->setRenderPassDescriptor(descriptor.get());
        if (pipeline->create()) return true;
        pipeline.reset();
        return false;
    }

    void run(QRhiCommandBuffer* cb, Blur& b) {
        if (!b.on) return;
        for (int i = b.first; i < 3; ++i) {
            const QSize size = b.steps[i].to->texture->pixelSize();
            cb->beginPass(b.steps[i].to->target.get(), Qt::black, {1.0f, 0});
            cb->setGraphicsPipeline(pipeline.get());
            cb->setViewport({0, 0, float(size.width()), float(size.height())});
            cb->setShaderResources(b.steps[i].bindings.get());
            cb->draw(3);
            cb->endPass();
        }
    }
};

EffectPass::EffectPass(QRhi* rhi) : d(std::make_unique<Impl>(rhi)) {}
EffectPass::~EffectPass() = default;
QRhiRenderPassDescriptor* EffectPass::target() const { return d->descriptor.get(); }
QRhiShaderResourceBindings* EffectPass::result() const { return d->result.get(); }

void EffectPass::forget() {
    if (d->clean) d->clean->forget();
}

bool EffectPass::prepare(const Layer& layer, QSize size, QRhiResourceUpdateBatch* batch) {
    const EffectSettings& s = layer.effects;
    const double time = layer.frames.time;
    if (!d->room(d->picture, size)) return false;
    const double side = std::min(size.width(), size.height());
    const auto amount = [&](Effect e) { return std::clamp(s[e], 0.0, 1.0); };
    d->all.on = d->edges.on = d->glow.on = false;
    // The first half of a slider is for the fine work.
    const auto width = [&](Effect e, double most) { return side * most * std::pow(amount(e), 1.5); };
    QRhiTexture* from = d->picture.texture.get();
    d->cleaning = s.noise > 0;
    if (d->cleaning) {
        if (!d->clean) d->clean = std::make_unique<CleanPass>(d->rhi);
        if (!d->clean->prepare(layer, from, batch)) return false;
        from = d->clean->result();
    } else if (d->clean) {
        d->clean->forget();
    }
    if (amount(Effect::Blur) > 0) {
        if (!d->blur(d->all, from, width(Effect::Blur, 0.05), 0, batch)) return false;
        from = d->all.result();
    }
    QRhiTexture *soft = d->nothing.get(), *bright = soft;
    // These two read a picture that may be smaller by now.
    const double scale = double(from->pixelSize().width()) / size.width();
    if (amount(Effect::SoftEdges) > 0) {
        if (!d->blur(d->edges, from, scale * width(Effect::SoftEdges, 0.03), 0, batch)) return false;
        soft = d->edges.result();
    }
    if (amount(Effect::Glow) > 0) {
        if (!d->blur(d->glow, from, scale * side * 0.022, 0.5, batch)) return false;
        bright = d->glow.result();
    }
    if (!d->show(from, soft, bright)) return false;

    EffectUniforms u{};
    u.size[0] = float(size.width());
    u.size[1] = float(size.height());
    u.yUp = d->rhi->isYUpInFramebuffer() ? 1.0f : 0.0f;
    u.seed = float(std::fmod(std::floor(std::max(0.0, time) * 24 + 0.01), 65536));  // film grain moves 24 times a second
    u.softEdges = amount(Effect::SoftEdges) > 0 ? 1.0f : 0.0f;
    u.sharpen = float(amount(Effect::Sharpen));
    u.glow = float(amount(Effect::Glow));
    u.vignette = float(amount(Effect::Vignette));
    u.grain = float(amount(Effect::Grain));
    u.fringe = float(0.03 * amount(Effect::Fringe));
    u.cell = float(amount(Effect::Pixelate) > 0 ? side * (0.004 + 0.076 * std::pow(amount(Effect::Pixelate), 1.5)) : 0);
    u.grainCell = float(std::max(1.0, side / 900));
    batch->updateDynamicBuffer(d->uniforms.get(), 0, sizeof u, &u);
    const QMatrix4x4 correction = d->rhi->clipSpaceCorrMatrix();
    batch->updateDynamicBuffer(d->clip.get(), 0, 64, correction.constData());
    return true;
}

void EffectPass::run(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch, const std::function<void()>& picture) {
    cb->beginPass(d->picture.target.get(), Qt::black, {1.0f, 0}, batch);
    picture();
    cb->endPass();
    if (d->cleaning) d->clean->run(cb);
    for (auto* b : {&d->all, &d->edges, &d->glow}) d->run(cb, *b);
}

}  // namespace e360
