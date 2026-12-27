#include "render/SphereView.h"

#include "render/JoinPass.h"
#include "render/LookTexture.h"
#include "render/PictureTextures.h"

#include <QFile>
#include <QMatrix4x4>
#include <algorithm>
#include <cmath>
#include <rhi/qrhi.h>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

class Renderer : public QQuickRhiItemRenderer {
public:
    void initialize(QRhiCommandBuffer* cb) override {
        if (m_rhi != rhi()) {
            m_rhi = rhi();
            m_pipeline.reset();
            m_bindings.reset();
            for (auto& t : m_tex) t = std::make_unique<PictureTextures>(m_rhi);
            m_join = std::make_unique<JoinPass>(m_rhi);
            m_look = std::make_unique<LookTexture>(m_rhi);
            m_join->changed = [this] { update(); };
        }
        if (m_pipeline) return;
        m_clipBuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        m_viewBuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(ViewUniforms)));
        m_clipBuf->create();
        m_viewBuf->create();
        m_sampler.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                          QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
        // A 360 panorama joins up left to right.
        m_wrapSampler.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                              QRhiSampler::Repeat, QRhiSampler::ClampToEdge));
        m_sampler->create();
        m_wrapSampler->create();
        m_bindings.reset(m_rhi->newShaderResourceBindings());
        bind();
        m_pipeline.reset(m_rhi->newGraphicsPipeline());
        m_pipeline->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")},
                                     {QRhiShaderStage::Fragment, loadShader(":/e360/view.frag.qsb")}});
        m_pipeline->setVertexInputLayout({});
        m_pipeline->setSampleCount(renderTarget()->sampleCount());
        m_pipeline->setShaderResourceBindings(m_bindings.get());
        m_pipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
        if (!m_pipeline->create()) qWarning("the preview pipeline could not be created");
        Q_UNUSED(cb);
    }

    void synchronize(QQuickRhiItem* item) override {
        auto* view = static_cast<SphereView*>(item);
        if (m_shown != view->shown()) {
            m_shown = view->shown();
            m_upload = true;
        }
        m_pose = view->pose();
        m_routes = view->routes();
        m_bodyFromView = view->bodyFromView();
        m_joinSettings = view->join();
        m_wantedLook = view->look();
    }

    void render(QRhiCommandBuffer* cb) override {
        const QSize size = renderTarget()->pixelSize();
        QRhiResourceUpdateBatch* batch = m_rhi->nextResourceUpdateBatch();
        const bool ready = m_shown && m_shown->frames.picture[0];
        if (ready) {
            const bool replaced = m_upload && uploadPictures(batch);
            m_upload = false;
            if (m_look->load(m_wantedLook, batch)) bind();
            // While playing, a picture is drawn with what was found in the one before it.
            if (m_join->draw(cb, batch, m_tex, replaced, *m_shown->clip, m_shown->frames, m_joinSettings))
                batch = m_rhi->nextResourceUpdateBatch();
            const auto u = makeUniforms(*m_shown->clip, *m_shown->frames.picture[0], m_pose, size.width(), size.height(),
                                        m_bodyFromView, m_join->fix(), m_look->size());
            batch->updateDynamicBuffer(m_viewBuf.get(), 0, sizeof u, &u);
            const QMatrix4x4 correction = m_rhi->clipSpaceCorrMatrix();
            batch->updateDynamicBuffer(m_clipBuf.get(), 0, 64, correction.constData());
        }
        cb->beginPass(renderTarget(), Qt::black, {1.0f, 0}, batch);
        if (ready) {
            cb->setGraphicsPipeline(m_pipeline.get());
            cb->setViewport({0, 0, float(size.width()), float(size.height())});
            cb->setShaderResources();
            cb->draw(3);
        }
        cb->endPass();
    }

private:
    void bind() {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        const bool wrap = m_shown && m_shown->clip->projection == Projection::Equirect;
        QRhiSampler* s = wrap ? m_wrapSampler.get() : m_sampler.get();
        m_bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, m_clipBuf.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, m_viewBuf.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, m_tex[0]->luma(), s),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, m_tex[0]->chroma(), s),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, m_tex[1]->luma(), s),
            QRhiShaderResourceBinding::sampledTexture(5, fragment, m_tex[1]->chroma(), s),
            m_look->binding(),
        });
        m_bindings->create();
    }

    // True when the textures are new objects.
    bool uploadPictures(QRhiResourceUpdateBatch* batch) {
        bool rebind = m_boundClip != m_shown->clip;
        if (rebind) m_join->forget();
        m_boundClip = m_shown->clip;
        for (int p = 0; p < 2; ++p) {
            const Picture* pic = m_shown->frames.picture[p].get();
            if (!pic) continue;
            const auto route = m_tex[p]->load(*pic, batch, rebind);
            if (route == PictureTextures::Route::Direct) ++m_routes->direct;
            if (route == PictureTextures::Route::Memory) ++m_routes->memory;
        }
        if (rebind) bind();
        return rebind;
    }

    QRhi* m_rhi = nullptr;
    std::unique_ptr<QRhiBuffer> m_clipBuf, m_viewBuf;
    std::unique_ptr<QRhiSampler> m_sampler, m_wrapSampler;
    std::unique_ptr<PictureTextures> m_tex[2];
    std::unique_ptr<QRhiShaderResourceBindings> m_bindings;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    std::shared_ptr<const Shown> m_shown;
    std::shared_ptr<const ClipInfo> m_boundClip;
    CameraPose m_pose;
    std::shared_ptr<PictureRoutes> m_routes;
    Rotation m_bodyFromView = kNoRotation;
    std::unique_ptr<JoinPass> m_join;
    JoinSettings m_joinSettings;
    std::unique_ptr<LookTexture> m_look;
    std::shared_ptr<const Cube> m_wantedLook;
    bool m_upload = false;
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
    const double perPixel = 2 * halfHeight(m_pose) / height() * 180 / M_PI;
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
    const auto ray = viewRay(m_pose, width() / height(), 2 * x / width() - 1, 1 - 2 * y / height());
    if (!ray) return {};
    std::array<double, 3> d = *ray;
    for (const Rotation& m : {Rotation(poseMatrix(m_pose)), m_bodyFromView}) {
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

void SphereView::show(std::shared_ptr<const Shown> shown) {
    m_shown = std::move(shown);
    update();
}

}  // namespace e360
