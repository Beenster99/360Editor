// One clip's pictures and how to draw them.
#pragma once

#include "color/Cube.h"
#include "media/ClipReader.h"
#include "render/Blend.h"
#include "render/Effects.h"
#include "render/InBetween.h"
#include "render/ViewUniforms.h"

#include <memory>

namespace e360 {

// Everything that decides what a clip looks like at one moment.
struct Layer {
    std::shared_ptr<const ClipInfo> clip;
    FrameSet frames;
    CameraPose pose;
    Rotation bodyFromView = kNoRotation;
    JoinSettings join;
    std::shared_ptr<const Cube> look;  // null for the clip's own colours
    EffectSettings effects;
    Framing framing;
    ShadowSettings shadow = {};
    std::optional<Sweep> sweep = {};   // for motion blur; none for a sharp picture
    std::optional<InBetween> between = {};  // for a moment between two frames; exports only
};

}  // namespace e360
