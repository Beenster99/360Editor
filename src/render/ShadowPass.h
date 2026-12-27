// Looks at the shadow in each picture, lets ShadowFinder work on it, and keeps the answer where view.frag can take it away.
// For preview and export alike.
#pragma once

#include "media/ClipReader.h"
#include "render/Glimpse.h"
#include "render/Shadow.h"

#include <functional>
#include <memory>

namespace e360 {

class ShadowPass {
public:
    explicit ShadowPass(QRhi* rhi);
    ShadowPass(const ShadowPass&) = delete;  // answers come back to this address

    // Works as JoinPass::draw does. `join` is what that found.
    bool draw(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* updates, const std::unique_ptr<PictureTextures> (&from)[2],
              bool replaced, const ClipInfo& clip, const FrameSet& frames, const JoinFix* join, const ShadowSettings& settings);
    // Brings the last answer into a view that is about to be drawn.
    void apply(ViewUniforms& view, const ShadowSettings& settings, QRhiResourceUpdateBatch* updates);
    void forget();  // when another clip opens
    // Called when an answer arrives, on the thread that draws.
    std::function<void()> changed;

    QRhiShaderResourceBinding binding() const {
        return QRhiShaderResourceBinding::sampledTexture(7, QRhiShaderResourceBinding::FragmentStage, m_cover.get(), m_sampler.get());
    }

private:
    std::unique_ptr<QRhiTexture> m_cover;
    std::unique_ptr<QRhiSampler> m_sampler;
    Glimpse m_glimpse;
    ShadowFinder m_finder;
    ShadowFinder::Shadow m_shadow;
    bool m_found = false, m_loaded = false;
    std::weak_ptr<const Picture> m_picture;  // the last one offered
    ShadowBox m_box;                         // and where
    double m_time = 0;                       // of the last one looked at
};

}  // namespace e360
