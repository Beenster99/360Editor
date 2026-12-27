#include "render/BetweenPass.h"

#include <QFile>
#include <QMatrix4x4>
#include <QtNumeric>
#include <algorithm>
#include <cmath>
#include <qfloat16.h>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

struct ShrinkUniforms {  // see blur.frag
    float hop[2], sigma, yUp, threshold, side, unused[2];
};
struct MixUniforms {  // see between.frag
    float size[2], small[2], yUp, unused[3];
};

struct Target {
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiShaderResourceBindings> shrink;  // reads it; only for the big ones
    QRhiReadbackResult read;                             // only for the small ones
};

}  // namespace

struct BetweenPass::Impl {
    QRhi* rhi;
    QRhiTexture::Format format;
    QSize full, small;
    std::unique_ptr<QRhiBuffer> clip, shrinkInfo, mixInfo;
    std::unique_ptr<QRhiSampler> smooth;
    std::unique_ptr<QRhiRenderPassDescriptor> bigDescriptor, smallDescriptor;
    std::unique_ptr<QRhiGraphicsPipeline> shrink;
    std::unique_ptr<QRhiShaderResourceBindings> result;
    Target big[2], little[2];
    std::unique_ptr<QRhiTexture> ways, share;

    explicit Impl(QRhi* r) : rhi(r) {
        // More than 8 bits in between, as in the export.
        const auto deep = QRhiTexture::RGBA16F;
        format = rhi->isTextureFormatSupported(deep, QRhiTexture::RenderTarget) ? deep : QRhiTexture::RGBA8;
        const auto edge = QRhiSampler::ClampToEdge;
        smooth.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, edge, edge));
        clip.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        shrinkInfo.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(ShrinkUniforms)));
        mixInfo.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(MixUniforms)));
        smooth->create();
        clip->create();
        shrinkInfo->create();
        mixInfo->create();
    }

    bool make(Target& t, QRhiTexture::Format f, QSize size, QRhiTexture::Flags flags, std::unique_ptr<QRhiRenderPassDescriptor>& descriptor) {
        t.texture.reset(rhi->newTexture(f, size, 1, QRhiTexture::RenderTarget | flags));
        if (!t.texture->create()) return false;
        t.target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(t.texture.get())}));
        if (!descriptor) descriptor.reset(t.target->newCompatibleRenderPassDescriptor());
        t.target->setRenderPassDescriptor(descriptor.get());
        return t.target->create();
    }

    bool room(QSize size) {
        if (size == full) return true;
        full = {};
        small = smallSize(size);
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        for (int i = 0; i < 2; ++i) {
            if (!make(big[i], format, size, {}, bigDescriptor) || !make(little[i], QRhiTexture::RGBA8, small, QRhiTexture::UsedAsTransferSource, smallDescriptor)) return false;
            big[i].shrink.reset(rhi->newShaderResourceBindings());
            big[i].shrink->setBindings({
                QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
                QRhiShaderResourceBinding::uniformBuffer(1, fragment, shrinkInfo.get()),
                QRhiShaderResourceBinding::sampledTexture(2, fragment, big[i].texture.get(), smooth.get()),
            });
            if (!big[i].shrink->create()) return false;
        }
        ways.reset(rhi->newTexture(QRhiTexture::RGBA16F, small));
        share.reset(rhi->newTexture(QRhiTexture::R16F, small));
        if (!ways->create() || !share->create()) return false;
        result.reset(rhi->newShaderResourceBindings());
        result->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, clip.get()),
            QRhiShaderResourceBinding::uniformBuffer(1, fragment, mixInfo.get()),
            QRhiShaderResourceBinding::sampledTexture(2, fragment, big[0].texture.get(), smooth.get()),
            QRhiShaderResourceBinding::sampledTexture(3, fragment, big[1].texture.get(), smooth.get()),
            QRhiShaderResourceBinding::sampledTexture(4, fragment, ways.get(), smooth.get()),
            QRhiShaderResourceBinding::sampledTexture(5, fragment, share.get(), smooth.get()),
        });
        if (!result->create()) return false;
        if (!shrink) {
            std::unique_ptr<QRhiGraphicsPipeline> p(rhi->newGraphicsPipeline());
            p->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")},
                                {QRhiShaderStage::Fragment, loadShader(":/e360/blur.frag.qsb")}});
            p->setVertexInputLayout({});
            p->setShaderResourceBindings(big[0].shrink.get());
            p->setRenderPassDescriptor(smallDescriptor.get());
            if (!p->create()) return false;
            shrink = std::move(p);
        }
        full = size;
        return true;
    }
};

BetweenPass::BetweenPass(QRhi* rhi) : d(std::make_unique<Impl>(rhi)) {}
BetweenPass::~BetweenPass() = default;
QRhiRenderPassDescriptor* BetweenPass::target() const { return d->bigDescriptor.get(); }
QRhiShaderResourceBindings* BetweenPass::result() const { return d->result.get(); }

QSize BetweenPass::smallSize(QSize full) {
    // As many pixels as 1024 x 576, in about the same shape. Being a little stretched does no harm.
    const double shape = double(full.width()) / full.height(), area = std::min(1024.0 * 576, double(full.width()) * full.height());
    const auto side = [](double v) { return std::max(1, int(std::lround(v / MotionFinder::kStep))) * MotionFinder::kStep; };
    return {side(std::sqrt(area * shape)), side(std::sqrt(area / shape))};
}

bool BetweenPass::prepare(QSize size, QRhiResourceUpdateBatch* batch) {
    if (!d->room(size)) return false;
    const QMatrix4x4 correction = d->rhi->clipSpaceCorrMatrix();
    batch->updateDynamicBuffer(d->clip.get(), 0, 64, correction.constData());
    const float yUp = d->rhi->isYUpInFramebuffer() ? 1.0f : 0.0f;
    const float w = float(d->small.width()), h = float(d->small.height());
    const ShrinkUniforms s{{1 / w, 1 / h}, 0, yUp, 0, float(std::max(1, int(std::ceil(size.width() / double(w))))), {}};
    const MixUniforms m{{float(size.width()), float(size.height())}, {w, h}, yUp, {}};
    batch->updateDynamicBuffer(d->shrinkInfo.get(), 0, sizeof s, &s);
    batch->updateDynamicBuffer(d->mixInfo.get(), 0, sizeof m, &m);
    return true;
}

void BetweenPass::run(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* batch, const std::function<void()>& before, const std::function<void()>& after) {
    for (int i = 0; i < 2; ++i) {
        cb->beginPass(d->big[i].target.get(), Qt::black, {1.0f, 0}, i ? nullptr : batch);
        (i ? after : before)();
        cb->endPass();
        cb->beginPass(d->little[i].target.get(), Qt::black, {1.0f, 0});
        cb->setGraphicsPipeline(d->shrink.get());
        cb->setViewport({0, 0, float(d->small.width()), float(d->small.height())});
        cb->setShaderResources(d->big[i].shrink.get());
        cb->draw(3);
        QRhiResourceUpdateBatch* read = d->rhi->nextResourceUpdateBatch();
        d->little[i].read = {};
        read->readBackTexture(QRhiReadbackDescription(d->little[i].texture.get()), &d->little[i].read);
        cb->endPass(read);
    }
}

bool BetweenPass::find(const InBetween& between, QRhiResourceUpdateBatch* batch) {
    const auto pixels = size_t(d->small.width()) * size_t(d->small.height());
    const auto seen = [&](int i) { return reinterpret_cast<const uint8_t*>(d->little[i].read.data.constData()); };
    for (const Target& t : d->little)
        if (size_t(t.read.data.size()) != pixels * 4) return false;
    // Rows are in the order of the texture's own, here and on the way back, so which way is up makes no difference.
    std::vector<float> found;
    if (!between.finder || !between.finder->find(seen(0), seen(1), d->small, between.part, found) || found.size() != pixels * 5) return false;
    QByteArray ways(qsizetype(pixels * 4 * sizeof(qfloat16)), Qt::Uninitialized), share(qsizetype(pixels * sizeof(qfloat16)), Qt::Uninitialized);
    auto* w = reinterpret_cast<qfloat16*>(ways.data());
    for (size_t i = 0; i < pixels; ++i)
        for (size_t c = 0; c < 4; ++c) w[i * 4 + c] = qfloat16(found[c * pixels + i]);
    qFloatToFloat16(reinterpret_cast<qfloat16*>(share.data()), found.data() + pixels * 4, qsizetype(pixels));
    batch->uploadTexture(d->ways.get(), QRhiTextureUploadDescription({0, 0, QRhiTextureSubresourceUploadDescription(ways)}));
    // Two bytes a pixel, and rows without gaps, whatever the texture prefers.
    QRhiTextureSubresourceUploadDescription one(share);
    one.setDataStride(quint32(d->small.width()) * 2);
    batch->uploadTexture(d->share.get(), QRhiTextureUploadDescription({0, 0, one}));
    return true;
}

}  // namespace e360
