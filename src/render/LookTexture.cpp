#include "render/LookTexture.h"

#include <QFloat16>

namespace e360 {

LookTexture::LookTexture(QRhi* rhi) : m_rhi(rhi) {
    const auto edge = QRhiSampler::ClampToEdge;
    m_sampler.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, edge, edge, edge));
    m_sampler->create();
    make(2);
}

bool LookTexture::make(int size) {
    m_texture.reset(m_rhi->newTexture(QRhiTexture::RGBA16F, size, size, size, 1, QRhiTexture::ThreeDimensional));
    if (m_texture->create()) return true;
    qWarning("the colour table's texture could not be created");
    return false;
}

bool LookTexture::load(std::shared_ptr<const Cube> cube, QRhiResourceUpdateBatch* batch) {
    if (cube == m_cube) return false;
    m_cube = std::move(cube);
    if (!m_cube) return false;
    const int n = m_cube->size;
    const bool replaced = m_texture->pixelSize().width() != n;
    if (replaced && !make(n)) {
        m_cube.reset();
        make(2);
        return true;
    }
    QVarLengthArray<QRhiTextureUploadEntry, 65> slices;
    const Rgb* in = m_cube->rgb.data();
    for (int z = 0; z < n; ++z) {
        QByteArray data(qsizetype(n) * n * 4 * qsizetype(sizeof(qfloat16)), Qt::Uninitialized);
        auto* out = reinterpret_cast<qfloat16*>(data.data());
        for (int i = 0; i < n * n; ++i, ++in, out += 4) {
            for (int c = 0; c < 3; ++c) out[c] = qfloat16((*in)[size_t(c)]);
            out[3] = qfloat16(1.0f);
        }
        slices.append({z, 0, QRhiTextureSubresourceUploadDescription(data)});
    }
    QRhiTextureUploadDescription all;
    all.setEntries(slices.cbegin(), slices.cend());
    batch->uploadTexture(m_texture.get(), all);
    return replaced;
}

}  // namespace e360
