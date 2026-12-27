// A look on the graphics card, as the 3D texture view.frag samples at binding 6.
#pragma once

#include "color/Cube.h"

#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class LookTexture {
public:
    explicit LookTexture(QRhi* rhi);
    // Loads `cube` if it isn't there already; null for none. True when texture() is a new object that needs binding again.
    bool load(std::shared_ptr<const Cube> cube, QRhiResourceUpdateBatch* batch);
    // How many points a side, for the shader. 0 for no look.
    int size() const { return m_cube ? m_cube->size : 0; }

    QRhiShaderResourceBinding binding() const {
        return QRhiShaderResourceBinding::sampledTexture(6, QRhiShaderResourceBinding::FragmentStage, m_texture.get(), m_sampler.get());
    }

private:
    bool make(int size);
    QRhi* m_rhi;
    std::unique_ptr<QRhiTexture> m_texture;  // never null: something has to be bound
    std::unique_ptr<QRhiSampler> m_sampler;
    std::shared_ptr<const Cube> m_cube;
};

}  // namespace e360
