// The camera over time: keyframes, the moves between them, and ready-made views. Plain maths, no Qt.
#pragma once

#include "render/ViewUniforms.h"

#include <array>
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
    Curve,    // as drawn by the person
};
inline constexpr int kEaseCount = 6;

// How far along a move is as time passes: a cubic Bezier from (0, 0) to (1, 1). These are its two handles,
// time then progress. Time stays within 0 to 1; progress may go past an end, which overshoots the keyframe.
using MoveCurve = std::array<double, 4>;
inline constexpr double kCurveLow = -0.5, kCurveHigh = 1.5;
// The curve that is the same as this way of moving. Smooth is taken as a move on its own; Hold has none.
MoveCurve curveOf(Ease ease);
// Handles put within limits.
MoveCurve tidy(MoveCurve curve);
double progress(const MoveCurve& curve, double time);

struct Keyframe {
    double time = 0;  // seconds from the start of the clip
    CameraPose pose;
    Ease ease = Ease::Smooth;  // for the move that starts here
    MoveCurve curve = curveOf(Ease::Smooth);  // only used by Ease::Curve
    bool operator==(const Keyframe&) const = default;
};

struct CameraTrack {
    CameraPose still;            // the view while there are no keyframes
    std::vector<Keyframe> keys;  // in time order, no two at the same time
    bool operator==(const CameraTrack&) const = default;

    CameraPose at(double time) const;
    // How the view moves between two times either side of `time`. A jump is a cut: nothing from beyond it counts.
    Sweep sweep(double time, double from, double to) const;
    // The keyframe nearest to `time` and no further than `within` seconds, or -1.
    int find(double time, double within) const;
    // The last keyframe at or before `time`, or -1.
    int before(double time) const;
    // Adds a keyframe, or replaces the one at exactly that time. Returns its index.
    int insert(const Keyframe& key);
    // The same, moving on from there the way the view already moves at that time.
    int insert(double time, const CameraPose& pose);
};

// What export needs: the camera at any time in the clip.
using CameraFunction = std::function<CameraPose(double)>;

// And for motion blur: `time`, and when the shutter opens and closes.
using SweepFunction = std::function<Sweep(double, double, double)>;

enum class ViewPreset { Linear, Dewarp, UltraWide, TinyPlanet, CrystalBall };
inline constexpr int kPresetCount = 5;

// Keeps the direction you are looking in where the preset allows. `aspect` is picture width over height.
CameraPose presetPose(ViewPreset preset, const CameraPose& from, double aspect);

}  // namespace e360
