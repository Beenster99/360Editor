#include "render/SphereView.h"

#include "render/LayerPainter.h"
#include "render/OverlayPainter.h"

#include <QQuickWindow>

#include <algorithm>
#include <cmath>
#include <rhi/qrhi.h>

namespace e360 {
namespace {

class Renderer : public QQuickRhiItemRenderer {
public:
    void initialize(QRhiCommandBuffer*) override {
        if (m_rhi != rhi()) {
            m_rhi = rhi();
            m_pipelines = {};
            m_over.reset();
            m_layers = std::make_unique<LayerPair>(m_rhi);
            for (int i = 0; i < 2; ++i) (*m_layers)[i].onJoinFound([this] { update(); });
        }
        if (m_pipelines) return;
        m_pipelines = LayerPainter::pipelines(m_rhi, (*m_layers)[0], renderTarget()->renderPassDescriptor(), renderTarget()->sampleCount());
        m_over = OverlayPainter::create(m_rhi, renderTarget()->renderPassDescriptor(), renderTarget()->sampleCount());
        if (!m_pipelines || !m_over) qWarning("the preview pipeline could not be created");
    }

    void synchronize(QQuickRhiItem* item) override {
        auto* view = static_cast<SphereView*>(item);
        m_routes = view->routes();
        m_mix = view->mix();
        m_overlays = view->overlays();
        m_ready = fill(m_own, view->shown(), view->pose(), view->bodyFromView(), view->join(), view->look(), view->effects(), view->framing(), view->sweep());
        const Beside& b = view->beside();
        m_two = m_mix.other > 0 && fill(m_other, b.shown, b.pose, b.bodyFromView, b.join, b.look, b.effects, b.framing, b.sweep);
        if (!m_two) m_other = {};
    }

    void render(QRhiCommandBuffer* cb) override {
        const QSize size = renderTarget()->pixelSize();
        QRhiResourceUpdateBatch* batch = m_rhi->nextResourceUpdateBatch();
        int own = 0;
        if (m_ready) {
            own = m_layers->choose(m_own, m_two ? &m_other : nullptr);
            for (int i = 0; i < (m_two ? 2 : 1); ++i) {
                LayerPainter& painter = (*m_layers)[i ? 1 - own : own];
                const Layer& layer = i ? m_other : m_own;
                painter.load(layer, batch);
                const auto [direct, memory] = painter.takeRoutes();
                m_routes->direct += direct;
                m_routes->memory += memory;
                // While playing, a picture is drawn with what was found in the one before it.
                if (painter.compare(layer, cb, batch)) batch = m_rhi->nextResourceUpdateBatch();
                painter.aim(layer, size, batch);
                if (painter.applyEffects(layer, size, cb, batch)) batch = m_rhi->nextResourceUpdateBatch();
            }
        }
        if (m_over && !m_over->load(m_ready ? m_overlays : std::vector<Overlay>{}, batch)) qWarning("no room for a title");
        // A second picture that hasn't come leaves the first one alone.
        const Mix mix = m_mix.other > 0 && !m_two ? Mix{} : m_mix;
        cb->beginPass(renderTarget(), mix.white ? Qt::white : Qt::black, {1.0f, 0}, batch);
        if (m_ready && m_pipelines) m_layers->draw(cb, m_pipelines, size, own, m_two, mix);
        if (m_over) m_over->draw(cb, size);
        cb->endPass();
    }

private:
    static bool fill(Layer& layer, const std::shared_ptr<const Shown>& shown, const CameraPose& pose, const Rotation& bodyFromView,
                     const JoinSettings& join, const std::shared_ptr<const Cube>& look, const EffectSettings& effects, const Framing& framing,
                     const std::optional<Sweep>& sweep) {
        if (!shown || !shown->frames.picture[0]) return false;
        layer = {shown->clip, shown->frames, pose, bodyFromView, join, look, effects, framing, sweep};
        return true;
    }

    QRhi* m_rhi = nullptr;
    std::unique_ptr<LayerPair> m_layers;
    LayerPipelines m_pipelines;
    std::unique_ptr<OverlayPainter> m_over;
    std::vector<Overlay> m_overlays;
    Layer m_own, m_other;
    Mix m_mix;
    bool m_ready = false, m_two = false;
    std::shared_ptr<PictureRoutes> m_routes;
};

}  // namespace

SphereView::SphereView(QQuickItem* parent) : QQuickRhiItem(parent) {}

QQuickRhiItemRenderer* SphereView::createRenderer() { return new Renderer; }

void SphereView::changed() {
    emit poseChanged();
    update();
}

void SphereView::setPose(CameraPose p) {
    p.yaw = std::remainder(p.yaw, 360.0);
    p.pitch = std::clamp(p.pitch, -90.0, 90.0);
    p.roll = std::remainder(p.roll, 360.0);
    p.wide = std::clamp(p.wide, 0.0, 2.0);
    p.fov = std::clamp(p.fov, kMinFov, e360::maxFov(p.wide));
    if (p == m_pose) return;
    m_pose = p;
    m_sweep.reset();
    changed();
}

void SphereView::setYaw(double v) { auto p = m_pose; p.yaw = v; setPose(p); }
void SphereView::setPitch(double v) { auto p = m_pose; p.pitch = v; setPose(p); }
void SphereView::setRoll(double v) { auto p = m_pose; p.roll = v; setPose(p); }
void SphereView::setFov(double v) { auto p = m_pose; p.fov = v; setPose(p); }
void SphereView::setWide(double v) { auto p = m_pose; p.wide = v; setPose(p); }

void SphereView::drag(double dx, double dy) {
    if (height() <= 0) return;
    // At the centre of the view the picture follows the pointer exactly.
    const double perPixel = 2 * halfHeight(framedPose()) / height() * 180 / M_PI;
    const double r = m_pose.roll * M_PI / 180;
    const double x = dx * std::cos(r) - dy * std::sin(r), y = dx * std::sin(r) + dy * std::cos(r);
    const double squeeze = std::max(0.2, std::cos(m_pose.pitch * M_PI / 180));
    auto p = m_pose;
    p.yaw -= x * perPixel / squeeze;
    p.pitch += y * perPixel;
    setPose(p);
}

std::optional<std::array<double, 3>> SphereView::directionAt(double x, double y) const {
    if (width() <= 0 || height() <= 0) return {};
    const CameraPose pose = framedPose();
    const auto ray = viewRay(pose, width() / height(), 2 * x / width() - 1, 1 - 2 * y / height());
    if (!ray) return {};
    std::array<double, 3> d = *ray;
    for (const Rotation& m : {Rotation(poseMatrix(pose)), m_bodyFromView}) {
        const auto v = d;
        for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2];
    }
    return d;
}

void SphereView::resetView() { setPose({}); }

void SphereView::setBodyFromView(const Rotation& r) {
    if (r == m_bodyFromView) return;
    m_bodyFromView = r;
    update();
}

void SphereView::setJoin(const JoinSettings& s) {
    if (s == m_join) return;
    m_join = s;
    update();
}

void SphereView::setLook(std::shared_ptr<const Cube> cube) {
    if (cube == m_look) return;
    m_look = std::move(cube);
    update();
}

void SphereView::setEffects(const EffectSettings& s) {
    if (s == m_effects) return;
    m_effects = s;
    update();
}

void SphereView::setFraming(const Framing& f) {
    if (f == m_framing) return;
    m_framing = f;  // not a move of the camera, so poseChanged stays quiet
    update();
}

void SphereView::setSweep(const std::optional<Sweep>& s) {
    if (s == m_sweep) return;
    m_sweep = s;
    update();
}

void SphereView::setMix(const Mix& mix, const Beside& beside) {
    if (mix == m_mix && mix.plain()) return;
    m_mix = mix;
    m_beside = mix.other > 0 ? beside : Beside{};
    update();
}

void SphereView::setOverlays(std::vector<Overlay> overlays) {
    if (overlays == m_overlays) return;
    m_overlays = std::move(overlays);
    update();
}

QSize SphereView::pixels() const {
    const double scale = window() ? window()->effectiveDevicePixelRatio() : 1;
    return {int(std::lround(width() * scale)), int(std::lround(height() * scale))};
}

void SphereView::show(std::shared_ptr<const Shown> shown) {
    m_shown = std::move(shown);
    update();
}

}  // namespace e360
