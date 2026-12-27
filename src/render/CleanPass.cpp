#include "render/CleanPass.h"

#include <QFile>
#include <QMatrix4x4>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace e360 {
namespace {

// These match clean.glsl, clean_find.frag and blur.frag.
struct Info {
    float beforeFromNow[16];
    float lens[4];
    float size[2], aspect, yUp;
    float noise, cell;
    int32_t known, unused;
};
struct Search {
    float hop[2];
    int32_t reach, first;
    float spread[2], none[2];
};
struct Shrink {
    float hop[2], sigma, yUp, threshold, side, unused[2];
};

constexpr double kLongestGap = 0.12;  // seconds between two pictures that can still help each other

}  // namespace

struct CleanPass::Impl {
    struct Target {
        std::unique_ptr<QRhiTexture> texture;
        std::unique_ptr<QRhiTextureRenderTarget> target;
    };
    struct Step {
        std::unique_ptr<QRhiBuffer> extra;  // its own numbers, where it has any
        std::unique_ptr<QRhiShaderResourceBindings> bindings;
        QRhiTexture* from[3] = {};
    };
    enum Kind { kShrink, kFind, kAdd, kSmooth, kKinds };

    QRhi* rhi;
    std::unique_ptr<QRhiBuffer> clip, info;
    std::unique_ptr<QRhiSampler> smooth;
    std::unique_ptr<QRhiTexture> nothing;
    std::unique_ptr<QRhiRenderPassDescriptor> descriptor;
    std::unique_ptr<QRhiGraphicsPipeline> pipelines[kKinds];
    // Of this picture and of the one before, by turns: all that was added up, and two smaller copies to search in.
    Target added[2], small[2], tiny[2];
    Target rough, closer, moved, clean;
    Step shrinkSmall[2], shrinkTiny[2], findRough, findCloser, findMoved, add, finish;
    int now = 0;
    bool follows = false;
    std::shared_ptr<const Picture> picture;
    std::shared_ptr<const ClipInfo> of;
    double time = 0;
    CameraPose pose, before;

    explicit Impl(QRhi* r) : rhi(r) {
        clip.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        info.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Info)));
        const auto edge = QRhiSampler::ClampToEdge;
        smooth.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, edge, edge));
        nothing.reset(rhi->newTexture(QRhiTexture::RGBA8, {1, 1}));
        clip->create();
        info->create();
        smooth->create();
        nothing->create();
    }

    bool room(Target& t, QSize size) {
        if (t.texture && t.texture->pixelSize() == size) return true;
        follows = false;
        picture.reset();
        // A new texture can turn up at the address of an old one, so everything is bound again.
        for (Step* s : {&shrinkSmall[0], &shrinkSmall[1], &shrinkTiny[0], &shrinkTiny[1], &findRough, &findCloser, &findMoved, &add, &finish}) s->bindings.reset();
        t.target.reset();
        t.texture.reset(rhi->newTexture(QRhiTexture::RGBA16F, size, 1, QRhiTexture::RenderTarget));
        if (!t.texture->create()) return t.texture.reset(), false;
        t.target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(t.texture.get())}));
        if (!descriptor) descriptor.reset(t.target->newCompatibleRenderPassDescriptor());
        t.target->setRenderPassDescriptor(descriptor.get());
        if (t.target->create()) return true;
        t.texture.reset();
        return false;
    }

    template <class Extra> bool bind(Step& s, Kind kind, std::initializer_list<QRhiTexture*> from, const Extra* extra, QRhiResourceUpdateBatch* batch) {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        if (extra && !s.extra) {
            s.extra.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Extra)));
            if (!s.extra->create()) return false;
            s.bindings.reset();
        }
        if (extra) batch->updateDynamicBuffer(s.extra.get(), 0, sizeof(Extra), extra);
        if (!s.bindings || !std::equal(from.begin(), from.end(), s.from)) {
            std::copy(from.begin(), from.end(), s.from);
            QList<QRhiShaderResourceBinding> list{QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
                                                  QRhiShaderResourceBinding::uniformBuffer(1, fragment, kind == kShrink ? s.extra.get() : info.get())};
            int at = 2;
            for (QRhiTexture* t : from) list << QRhiShaderResourceBinding::sampledTexture(at++, fragment, t, smooth.get());
            if (kind == kFind) list << QRhiShaderResourceBinding::uniformBuffer(7, fragment, s.extra.get());
            s.bindings.reset(rhi->newShaderResourceBindings());
            s.bindings->setBindings(list.cbegin(), list.cend());
            if (!s.bindings->create()) return s.bindings.reset(), false;
        }
        auto& p = pipelines[kind];
        if (p) return true;
        const auto shader = [](const char* name) {
            QFile f(QString::fromLatin1(name));
            if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
            return QShader::fromSerialized(f.readAll());
        };
        const char* names[kKinds] = {":/e360/blur.frag.qsb", ":/e360/clean_find.frag.qsb", ":/e360/clean_add.frag.qsb", ":/e360/clean_smooth.frag.qsb"};
        p.reset(rhi->newGraphicsPipeline());
        p->setShaderStages({{QRhiShaderStage::Vertex, shader(":/e360/view.vert.qsb")}, {QRhiShaderStage::Fragment, shader(names[kind])}});
        p->setVertexInputLayout({});
        p->setShaderResourceBindings(s.bindings.get());
        p->setRenderPassDescriptor(descriptor.get());
        if (!p->create()) p.reset();
        return p != nullptr;
    }

    void draw(QRhiCommandBuffer* cb, Kind kind, const Step& s, const Target& to) {
        const QSize size = to.texture->pixelSize();
        cb->beginPass(to.target.get(), Qt::black, {1.0f, 0});
        cb->setGraphicsPipeline(pipelines[kind].get());
        cb->setViewport({0, 0, float(size.width()), float(size.height())});
        cb->setShaderResources(s.bindings.get());
        cb->draw(3);
        cb->endPass();
    }
};

CleanPass::CleanPass(QRhi* rhi) : d(std::make_unique<Impl>(rhi)) {}
CleanPass::~CleanPass() = default;
QRhiTexture* CleanPass::result() const { return d->clean.texture.get(); }

void CleanPass::forget() {
    d->picture.reset();
    d->of.reset();
    d->follows = false;
}

bool CleanPass::prepare(const Layer& layer, QRhiTexture* noisy, QRhiResourceUpdateBatch* batch) {
    const QSize size = noisy->pixelSize();
    const auto part = [&](int by) { return QSize((size.width() + by - 1) / by, (size.height() + by - 1) / by); };
    for (int i = 0; i < 2; ++i)
        if (!d->room(d->added[i], size) || !d->room(d->small[i], part(4)) || !d->room(d->tiny[i], part(16))) return false;
    if (!d->room(d->rough, part(16)) || !d->room(d->closer, part(8)) || !d->room(d->moved, part(4)) || !d->room(d->clean, size)) return false;

    if (d->picture != layer.frames.picture[0]) {
        const double since = layer.frames.time - d->time;
        d->follows = d->picture && d->of == layer.clip && since > 0 && since <= kLongestGap;
        d->picture = layer.frames.picture[0];
        d->of = layer.clip;
        d->time = layer.frames.time;
        d->before = d->pose;
        d->now = 1 - d->now;
    }
    const bool flat = layer.clip->projection == Projection::Flat;
    const CameraPose pose = flat ? layer.pose : framed(layer.pose, layer.framing);
    d->pose = pose;

    const double high = size.height(), wide = size.width();
    Info u{};
    const Rotation from = poseMatrix(pose), to = poseMatrix(d->before);
    for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c)
            for (size_t k = 0; k < 3; ++k) u.beforeFromNow[c * 4 + r] += float(to[k * 3 + r] * from[k * 3 + c]);
    u.beforeFromNow[15] = 1;
    u.lens[0] = float(halfHeight(pose));
    u.lens[1] = float(pose.wide);
    u.lens[2] = float(halfHeight(d->before));
    u.lens[3] = float(d->before.wide);
    u.size[0] = float(wide);
    u.size[1] = float(high);
    u.aspect = float(wide / high);
    u.yUp = d->rhi->isYUpInFramebuffer() ? 1.0f : 0.0f;
    // The noise is as coarse as the clip's own pixels, which the view may enlarge.
    const ClipInfo& clip = *layer.clip;
    double cell = 1;
    if (flat) {
        const bool turned = clip.rotation % 180 != 0;
        cell = std::min(high / (turned ? clip.width : clip.height), wide / ((turned ? clip.height : clip.width) * clip.pixelAspect));
    } else {
        const double perRadian = clip.sphere ? clip.sphere->lens[0].focal[0] : clip.width / 6.283;
        cell = (pose.wide < 0 ? high / std::numbers::pi : high / 2 / halfHeight(pose)) / std::max(1.0, perRadian);
    }
    u.cell = float(std::clamp(cell, 1.0, 8.0));
    u.noise = float(0.004 + 0.076 * std::pow(std::clamp(layer.effects.noise, 0.0, 1.0), 1.5));
    const bool moved = !flat && !(pose == d->before);
    // Through a crystal ball there is no way back.
    const bool lost = moved && (pose.wide > 1 || d->before.wide > 1);
    u.known = !d->follows || lost ? 0 : moved ? 2 : 1;
    batch->updateDynamicBuffer(d->info.get(), 0, sizeof u, &u);
    const QMatrix4x4 correction = d->rhi->clipSpaceCorrMatrix();
    batch->updateDynamicBuffer(d->clip.get(), 0, 64, correction.constData());

    const auto shrink = [&](const Impl::Target& target) {
        const QSize s = target.texture->pixelSize();
        return Shrink{{1.0f / float(s.width()), 1.0f / float(s.height())}, 0, u.yUp, 0, 2, {}};
    };
    const auto search = [&](double pixels, int reach, bool first, double spread) {
        return Search{{float(pixels / wide), float(pixels / high)}, reach, first, {float(spread / wide), float(spread / high)}, {}};
    };
    const Shrink toSmall = shrink(d->small[0]), toTiny = shrink(d->tiny[0]);
    const Search rough = search(16, 3, true, 16), closer = search(4, 2, false, 4), last = search(double(u.cell), 2, false, 2.0 * double(u.cell));
    const int now = d->now, before = 1 - now;
    const Info* none = nullptr;
    return d->bind(d->shrinkSmall[now], Impl::kShrink, {noisy}, &toSmall, batch) &&
           d->bind(d->shrinkTiny[now], Impl::kShrink, {d->small[now].texture.get()}, &toTiny, batch) &&
           d->bind(d->findRough, Impl::kFind, {d->tiny[now].texture.get(), d->tiny[before].texture.get(), d->nothing.get()}, &rough, batch) &&
           d->bind(d->findCloser, Impl::kFind, {d->small[now].texture.get(), d->small[before].texture.get(), d->rough.texture.get()}, &closer, batch) &&
           d->bind(d->findMoved, Impl::kFind, {noisy, d->added[before].texture.get(), d->closer.texture.get()}, &last, batch) &&
           d->bind(d->add, Impl::kAdd, {noisy, d->added[before].texture.get(), d->moved.texture.get()}, none, batch) &&
           d->bind(d->finish, Impl::kSmooth, {d->added[now].texture.get()}, none, batch);
}

void CleanPass::run(QRhiCommandBuffer* cb) {
    const int now = d->now;
    d->draw(cb, Impl::kShrink, d->shrinkSmall[now], d->small[now]);
    d->draw(cb, Impl::kShrink, d->shrinkTiny[now], d->tiny[now]);
    d->draw(cb, Impl::kFind, d->findRough, d->rough);
    d->draw(cb, Impl::kFind, d->findCloser, d->closer);
    d->draw(cb, Impl::kFind, d->findMoved, d->moved);
    d->draw(cb, Impl::kAdd, d->add, d->added[now]);
    d->draw(cb, Impl::kSmooth, d->finish, d->clean);
}

}  // namespace e360
