// The camera over time: keyframes, the moves between them, and ready-made views. Plain maths, no Qt.
#pragma once

#include "render/ViewUniforms.h"

#include <functional>
#include <vector>

namespace e360 {

// How the view travels from one keyframe to the next.
enum class Ease {
    Smooth,   // flows through keyframes that carry on the same way, and slows down where the move turns or ends
    Linear,   // constant speed
    EaseIn,   // starts gently
    EaseOut,  // ends gently
    Hold,     // stays put, then jumps
};
inline constexpr int kEaseCount = 5;

struct Keyframe {
    double time = 0;  // seconds from the start of the clip
    CameraPose pose;
    Ease ease = Ease::Smooth;  // for the move that starts here
    bool operator==(const Keyframe&) const = default;
};

struct CameraTrack {
    CameraPose still;            // the view while there are no keyframes
    std::vector<Keyframe> keys;  // in time order, no two at the same time
    bool operator==(const CameraTrack&) const = default;

    CameraPose at(double time) const;
    // The keyframe nearest to `time` and no further than `within` seconds, or -1.
    int find(double time, double within) const;
    // The last keyframe at or before `time`, or -1.
    int before(double time) const;
    // Adds a keyframe, or replaces the one at exactly that time. Returns its index.
    int insert(const Keyframe& key);
};

// What export needs: the camera at any time in the clip.
using CameraFunction = std::function<CameraPose(double)>;

enum class ViewPreset { Linear, Dewarp, UltraWide, TinyPlanet, CrystalBall };
inline constexpr int kPresetCount = 5;

// Keeps the direction you are looking in where the preset allows. `aspect` is picture width over height.
CameraPose presetPose(ViewPreset preset, const CameraPose& from, double aspect);

}  // namespace e360
