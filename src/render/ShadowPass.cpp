#include "render/ShadowPass.h"

namespace e360 {
namespace {
constexpr int N = ShadowFinder::kSize;
}

ShadowPass::ShadowPass(QRhi* rhi) : m_glimpse(rhi, {N, N}) {
    const auto edge = QRhiSampler::ClampToEdge;
    m_cover.reset(rhi->newTexture(QRhiTexture::R8, {N, N}));
    m_sampler.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, edge, edge));
    if (!m_cover->create() || !m_sampler->create() || !m_glimpse) qWarning("shadows can't be taken away: the textures could not be created");
}

void ShadowPass::forget() {
    m_glimpse.forget();
    m_found = false;
    m_finder = {};
    m_picture.reset();
}

bool ShadowPass::draw(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* updates, const std::unique_ptr<PictureTextures> (&from)[2],
                      bool replaced, const ClipInfo& clip, const FrameSet& frames, const JoinFix* join, const ShadowSettings& settings) {
    if (replaced) m_glimpse.replaced();
    if (!m_glimpse || !settings.any() || clip.projection == Projection::Flat) {
        if (m_found || m_glimpse.waiting()) forget();
        return false;
    }
    const bool same = m_picture.lock() == frames.picture[0];
    if (same && m_box == settings.box) return false;
    if (same) forget();  // somebody marked another shadow
    if (m_glimpse.waiting()) return false;
    // Thirty looks a second are enough.
    if (m_found && frames.time > m_time && frames.time - m_time < 0.025) {
        m_picture = frames.picture[0];
        m_box = settings.box;
        return false;
    }
    if (!m_glimpse.draw(cb, updates, from, makeBoxUniforms(clip, *frames.picture[0], settings.box, join),
                        [this, time = frames.time](const uint8_t* pixels, bool rowsDown) {
                            m_shadow = m_finder.update(pixels, rowsDown, time);
                            m_found = true;
                            m_loaded = false;
                            if (changed) changed();
                        }))
        return false;
    m_picture = frames.picture[0];
    m_box = settings.box;
    m_time = frames.time;
    return true;
}

void ShadowPass::apply(ViewUniforms& view, const ShadowSettings& settings, QRhiResourceUpdateBatch* updates) {
    if (!m_found || !settings.any()) return;
    if (!m_loaded) {
        updates->uploadTexture(m_cover.get(), QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(m_shadow.cover.data(), quint32(m_shadow.cover.size()))));
        m_loaded = true;
    }
    addShadow(view, settings, m_shadow);
}

}  // namespace e360
