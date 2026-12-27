#include "project/ReadyMove.h"

#include <algorithm>
#include <cmath>

namespace e360 {

CameraTrack withMove(const CameraTrack& track, ReadyMove move, const std::function<double(double)>& place, bool otherWay, double aspect) {
    const double start = place(0), end = place(1);
    const auto during = [&](double t) { return t > start - 1e-9 && t < end + 1e-9; };
    CameraTrack out = track;
    if (move == ReadyMove::FromPlanet || move == ReadyMove::ToPlanet) {
        const bool from = move == ReadyMove::FromPlanet;
        const CameraPose view = track.at(from ? end : start), planet = presetPose(ViewPreset::TinyPlanet, view, aspect);
        // What the camera does after the move is not touched.
        const int last = track.before(end + 1e-9);
        Keyframe leaving = last >= 0 ? track.keys[size_t(last)] : Keyframe{};
        std::erase_if(out.keys, [&](const Keyframe& k) { return during(k.time); });
        out.insert({start, from ? planet : view, Ease::Smooth});
        leaving.time = end;
        leaving.pose = from ? view : planet;
        out.insert(leaving);
        return out;
    }

    // Once round, slowly at both ends. The view always takes the short way between two keyframes, so a third of the way
    // is as far as one can go.
    const double way = otherWay ? -360 : 360, third = 0.387;  // where 3x² - 2x³ is a third
    const auto turned = [&](double t) {
        double low = 0, high = 1;
        for (int i = 0; i < 40; ++i) (place((low + high) / 2) < t ? low : high) = (low + high) / 2;
        const double x = (low + high) / 2;
        return way * x * x * (3 - 2 * x);
    };
    const auto add = [&](CameraPose pose, double by) {
        double& angle = move == ReadyMove::BarrelRoll ? pose.roll : pose.yaw;
        angle = std::remainder(angle + by, 360.0);
        return pose;
    };
    for (Keyframe& k : out.keys)
        if (during(k.time)) k.pose = add(k.pose, turned(k.time));
    const double at[] = {0, third, 1 - third, 1}, by[] = {0, way / 3, way * 2 / 3, 0};
    for (int i = 0; i < 4; ++i) {
        const double t = place(at[i]);
        if (track.find(t, 1e-6) < 0) out.insert(t, add(track.at(t), by[i]));
    }
    // Different speeds on the way would show as a jerk. A jump is meant to be one.
    for (Keyframe& k : out.keys)
        if (during(k.time) && k.time < end - 1e-9 && k.ease != Ease::Hold) k.ease = Ease::Smooth, k.curve = Keyframe{}.curve;
    return out;
}

}  // namespace e360
