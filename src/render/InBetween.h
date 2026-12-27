// A picture for a moment between two frames of a clip. BetweenPass makes it out of both.
#pragma once

#include "media/ClipReader.h"
#include "media/Stabilizer.h"
#include "render/Shadow.h"

#include <QSize>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

// Works out where things move between two pictures. The renderer only knows this much of it; src/slow has the real one.
class MotionFinder {
public:
    static constexpr int kStep = 64;  // both sides of a picture must be a multiple of this

    virtual ~MotionFinder() = default;
    // Pictures are RGBA, 8 bits. `part` runs from 0 at `before` to 1 at `after`. For every pixel of the picture in between,
    // `ways` gets how far aside to look in `before` (across and down, in pixels) and in `after` (the same), and how much of
    // the first to take. These five come as planes, one after the other. False when it can't.
    virtual bool find(const uint8_t* before, const uint8_t* after, QSize size, double part, std::vector<float>& ways) = 0;
    // Something the person should know when the export is done; empty when all went well.
    virtual std::string note() const { return {}; }
};

struct InBetween {
    FrameSet after;                       // the clip's next frame; the one before is the layer's own
    Rotation bodyFromView = kNoRotation;  // at that frame
    double part = 0;                      // how far on the way to it
    std::shared_ptr<MotionFinder> finder;
    ShadowSettings shadow = {};           // at that frame
};

}  // namespace e360
