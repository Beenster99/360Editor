#include "render/SphereView.h"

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
            for (auto& t : m_tex) t.reset();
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
        for (int i = 0; i < 4; ++i) ensureTexture(i, i % 2 ? QRhiTexture::RG8 : QRhiTexture::R8, QSize(16, 16));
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
        m_bodyFromView = view->bodyFromView();
    }

    void render(QRhiCommandBuffer* cb) override {
        const QSize size = renderTarget()->pixelSize();
        QRhiResourceUpdateBatch* batch = m_rhi->nextResourceUpdateBatch();
        const bool ready = m_shown && m_shown->frames.picture[0];
        if (ready) {
            if (m_upload) uploadPictures(batch);
            m_upload = false;
            const auto u = makeUniforms(*m_shown->clip, *m_shown->frames.picture[0], m_pose, size.width(), size.height(),
                                        m_bodyFromView);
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
    bool ensureTexture(int i, QRhiTexture::Format format, QSize size) {
        auto& t = m_tex[i];
        if (t && t->pixelSize() == size && t->format() == format) return false;
        t.reset(m_rhi->newTexture(format, size));
        if (!t->create()) qWarning("a %dx%d video texture could not be created", size.width(), size.height());
        return true;
    }

    void bind() {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        const bool wrap = m_shown && m_shown->clip->projection == Projection::Equirect;
        QRhiSampler* s = wrap ? m_wrapSampler.get() : m_sampler.get();
        m_bindings->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, m_clipBuf.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, m_viewBuf.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, m_tex[0].get(), s),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, m_tex[1].get(), s),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, m_tex[2].get(), s),
            QRhiShaderResourceBinding::sampledTexture(5, fragment, m_tex[3].get(), s),
        });
        m_bindings->create();
    }

    void uploadPictures(QRhiResourceUpdateBatch* batch) {
        bool rebind = m_boundClip != m_shown->clip;
        m_boundClip = m_shown->clip;
        for (int p = 0; p < 2; ++p) {
            const Picture* pic = m_shown->frames.picture[p].get();
            if (!pic) continue;
            const QSize full(pic->width(), pic->height());
            const QSize sizes[2] = {full, {(full.width() + 1) / 2, (full.height() + 1) / 2}};
            const QRhiTexture::Format formats[2] = {pic->tenBit() ? QRhiTexture::R16 : QRhiTexture::R8,
                                                    pic->tenBit() ? QRhiTexture::RG16 : QRhiTexture::RG8};
            for (int i = 0; i < 2; ++i) {
                rebind |= ensureTexture(p * 2 + i, formats[i], sizes[i]);
                const quint32 stride = quint32(pic->stride(i));
                QRhiTextureSubresourceUploadDescription desc(pic->plane(i), stride * quint32(sizes[i].height()));
                desc.setDataStride(stride);
                desc.setSourceSize(sizes[i]);
                batch->uploadTexture(m_tex[p * 2 + i].get(), QRhiTextureUploadDescription({0, 0, desc}));
            }
        }
        if (rebind) bind();
    }

    QRhi* m_rhi = nullptr;
    std::unique_ptr<QRhiBuffer> m_clipBuf, m_viewBuf;
    std::unique_ptr<QRhiSampler> m_sampler, m_wrapSampler;
    std::unique_ptr<QRhiTexture> m_tex[4];  // luma and chroma of picture 0, then of picture 1
    std::unique_ptr<QRhiShaderResourceBindings> m_bindings;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    std::shared_ptr<const Shown> m_shown;
    std::shared_ptr<const ClipInfo> m_boundClip;
    CameraPose m_pose;
    Rotation m_bodyFromView = kNoRotation;
    bool m_upload = false;
};

}  // namespace

SphereView::SphereView(QQuickItem* parent) : QQuickRhiItem(parent) {}

QQuickRhiItemRenderer* SphereView::createRenderer() { return new Renderer; }

void SphereView::changed() {
    emit poseChanged();
    update();
}

void SphereView::setYaw(double v) {
    v = std::remainder(v, 360.0);
    if (v == m_pose.yaw) return;
    m_pose.yaw = v;
    changed();
}
void SphereView::setPitch(double v) {
    v = std::clamp(v, -90.0, 90.0);
    if (v == m_pose.pitch) return;
    m_pose.pitch = v;
    changed();
}
void SphereView::setRoll(double v) {
    v = std::remainder(v, 360.0);
    if (v == m_pose.roll) return;
    m_pose.roll = v;
    changed();
}
void SphereView::setFov(double v) {
    v = std::clamp(v, kMinFov, kMaxFov);
    if (v == m_pose.fov) return;
    m_pose.fov = v;
    changed();
}
void SphereView::setWide(double v) {
    v = std::clamp(v, 0.0, 1.0);
    if (v == m_pose.wide) return;
    m_pose.wide = v;
    changed();
}

void SphereView::drag(double dx, double dy) {
    if (height() <= 0) return;
    // At the centre of the view the picture follows the pointer exactly.
    const double perPixel = 2 * std::tan(m_pose.fov * M_PI / 360) * 9 / 16 / height() * 180 / M_PI;
    const double r = m_pose.roll * M_PI / 180;
    const double x = dx * std::cos(r) - dy * std::sin(r), y = dx * std::sin(r) + dy * std::cos(r);
    const double squeeze = std::max(0.2, std::cos(m_pose.pitch * M_PI / 180));
    setYaw(m_pose.yaw - x * perPixel / squeeze);
    setPitch(m_pose.pitch + y * perPixel);
}

void SphereView::resetView() {
    m_pose = {};
    changed();
}

void SphereView::setBodyFromView(const Rotation& r) {
    if (r == m_bodyFromView) return;
    m_bodyFromView = r;
    update();
}

void SphereView::show(std::shared_ptr<const Shown> shown) {
    m_shown = std::move(shown);
    update();
}

}  // namespace e360
