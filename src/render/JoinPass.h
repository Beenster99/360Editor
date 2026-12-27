// Draws the ring where the lenses meet, reads it back and lets JoinFinder work on it. For preview and export alike.
#pragma once

#include "media/ClipReader.h"
#include "render/Glimpse.h"
#include "render/LensJoin.h"

#include <functional>
#include <memory>
#include <rhi/qrhi.h>

namespace e360 {

class JoinPass {
public:
    explicit JoinPass(QRhi* rhi);
    JoinPass(const JoinPass&) = delete;  // answers come back to this address

    // Draws the strip for the pictures in `from`, unless that is done already. Call before beginPass, every time a
    // view is drawn. `updates` that load those pictures are used up when this returns true; false leaves them alone.
    // `replaced` says that `from` holds new textures. The answer is in fix() once the read-back is done: when an
    // offscreen frame ends, or a frame or two later on screen. Until then new pictures are passed over.
    bool draw(QRhiCommandBuffer* cb, QRhiResourceUpdateBatch* updates, const std::unique_ptr<PictureTextures> (&from)[2],
              bool replaced, const ClipInfo& clip, const FrameSet& frames, const JoinSettings& settings);

    // Null until something has been found, and for clips that can't be compared.
    const JoinFix* fix() const;
    void forget();  // when another clip opens
    // Called when an answer arrives, on the thread that draws.
    std::function<void()> changed;

private:
    Glimpse m_strip;
    JoinFinder m_finder;
    JoinFix m_fix;
    bool m_found = false;
    std::weak_ptr<const Picture> m_picture;  // the one the last strip was drawn from
    JoinSettings m_settings;
};

}  // namespace e360
