#include "render/JoinPass.h"

namespace e360 {

JoinPass::JoinPass(QRhi* rhi) : m_strip(rhi, {2 * JoinFinder::kWidth, JoinFinder::kHeight}) {
    if (!m_strip) qWarning("the lens join can't be improved: its textures could not be created");
}

const JoinFix* JoinPass::fix() const { return m_found ? &m_fix : nullptr; }

void JoinPass::forget() {
    m_strip.forget();
    m_found = false;
    m_finder = {};
    m_picture.reset();
}

bool JoinPass::draw(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* updates, const std::unique_ptr<PictureTextures> (&from)[2],
                    bool replaced, const ClipInfo& clip, const FrameSet& frames, const JoinSettings& settings) {
    if (replaced) m_strip.replaced();
    const double reach = joinReach(clip);
    if (!m_strip || !settings.any() || reach <= 0) {
        if (m_found || m_strip.waiting()) forget();
        return false;
    }
    if (m_strip.waiting() || (m_picture.lock() == frames.picture[0] && m_settings == settings)) return false;
    if (!m_strip.draw(cb, updates, from, makeJoinUniforms(clip, *frames.picture[0]),
                      [this, reach, settings, time = frames.time](const uint8_t* pixels, bool rowsDown) {
                          m_fix = m_finder.update(pixels, rowsDown, reach, time, settings);
                          m_found = true;
                          if (changed) changed();
                      }))
        return false;
    m_picture = frames.picture[0];
    m_settings = settings;
    return true;
}

}  // namespace e360
