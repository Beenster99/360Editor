#include "project/CameraTrack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

using Values = std::array<double, 5>;

// How far each value moves over segment i. Angles go the short way round.
Values change(const std::vector<Keyframe>& k, size_t i) {
    const CameraPose &a = k[i].pose, &b = k[i + 1].pose;
    return {std::remainder(b.yaw - a.yaw, 360.0), b.pitch - a.pitch, std::remainder(b.roll - a.roll, 360.0),
            b.fov - a.fov, b.wide - a.wide};
}

// Speeds at keyframe i for a smooth move. The weighted harmonic mean (Fritsch and Butland)
// never overshoots a keyframe, and is zero where a value turns round.
Values speeds(const std::vector<Keyframe>& k, size_t i) {
    Values out{};
    if (i == 0 || i + 1 >= k.size() || k[i - 1].ease != Ease::Smooth || k[i].ease != Ease::Smooth) return out;
    const double h0 = k[i].time - k[i - 1].time, h1 = k[i + 1].time - k[i].time;
    const Values d0 = change(k, i - 1), d1 = change(k, i);
    for (size_t v = 0; v < out.size(); ++v) {
        const double s0 = d0[v] / h0, s1 = d1[v] / h1;
        if (s0 * s1 > 0) out[v] = 3 * (h0 + h1) / ((2 * h1 + h0) / s0 + (h1 + 2 * h0) / s1);
    }
    return out;
}

}  // namespace

MoveCurve curveOf(Ease ease) {
    constexpr double third = 1.0 / 3, most = 2.0 / 3;
    switch (ease) {
        case Ease::Linear: return {third, third, most, most};
        case Ease::EaseIn: return {third, 0, most, third};
        case Ease::EaseOut: return {third, most, most, 1};
        default: return {third, 0, most, 1};
    }
}

MoveCurve tidy(MoveCurve c) {
    for (size_t i : {0u, 2u}) c[i] = std::clamp(c[i], 0.0, 1.0);
    for (size_t i : {1u, 3u}) c[i] = std::clamp(c[i], kCurveLow, kCurveHigh);
    return c;
}

double progress(const MoveCurve& c, double time) {
    if (time <= 0) return 0;
    if (time >= 1) return 1;
    const auto along = [](double a, double b, double s) { return s * ((1 - s) * (3 * (1 - s) * a + 3 * s * b) + s * s); };
    // Time never runs backwards along the curve, so halving always finds the place.
    double low = 0, high = 1;
    for (int i = 0; i < 40; ++i) (along(c[0], c[2], (low + high) / 2) < time ? low : high) = (low + high) / 2;
    return along(c[1], c[3], (low + high) / 2);
}

int CameraTrack::before(double time) const {
    const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](double t, const Keyframe& k) { return t < k.time; });
    return int(next - keys.begin()) - 1;
}

int CameraTrack::find(double time, double within) const {
    const int i = before(time);
    int best = -1;
    for (int c : {i, i + 1}) {
        if (c < 0 || c >= int(keys.size())) continue;
        const double off = std::abs(keys[size_t(c)].time - time);
        if (off <= within) { within = off; best = c; }
    }
    return best;
}

int CameraTrack::insert(const Keyframe& key) {
    const auto at = std::lower_bound(keys.begin(), keys.end(), key.time, [](const Keyframe& k, double t) { return k.time < t; });
    if (at != keys.end() && at->time == key.time) {
        *at = key;
        return int(at - keys.begin());
    }
    return int(keys.insert(at, key) - keys.begin());
}

int CameraTrack::insert(double time, const CameraPose& pose) {
    const int from = before(time);
    Keyframe key = from >= 0 ? keys[size_t(from)] : Keyframe{};
    key.time = time;
    key.pose = pose;
    return insert(key);
}

CameraPose CameraTrack::at(double time) const {
    if (keys.empty()) return still;
    const int found = before(time);
    if (found < 0) return keys.front().pose;
    const size_t i = size_t(found);
    const Keyframe& a = keys[i];
    if (i + 1 == keys.size() || a.ease == Ease::Hold) return a.pose;

    const double length = keys[i + 1].time - a.time, t = (time - a.time) / length;
    const Values d = change(keys, i);
    Values moved{};
    if (a.ease == Ease::Smooth) {
        const Values v0 = speeds(keys, i), v1 = speeds(keys, i + 1);
        const double t2 = t * t, t3 = t2 * t;
        for (size_t v = 0; v < d.size(); ++v)
            moved[v] = d[v] * (3 * t2 - 2 * t3) + length * (v0[v] * (t3 - 2 * t2 + t) + v1[v] * (t3 - t2));
    } else {
        double done = t;
        if (a.ease == Ease::EaseIn) done = t * t;
        if (a.ease == Ease::EaseOut) done = t * (2 - t);
        if (a.ease == Ease::Curve) done = progress(a.curve, t);
        for (size_t v = 0; v < d.size(); ++v) moved[v] = d[v] * done;
    }
    CameraPose p;
    p.yaw = std::remainder(a.pose.yaw + moved[0], 360.0);
    p.pitch = a.pose.pitch + moved[1];
    p.roll = std::remainder(a.pose.roll + moved[2], 360.0);
    p.fov = a.pose.fov + moved[3];
    p.wide = a.pose.wide + moved[4];
    if (a.ease == Ease::Curve) {
        // A curve that overshoots must not leave what a view can be.
        p.pitch = std::clamp(p.pitch, -90.0, 90.0);
        p.wide = std::clamp(p.wide, 0.0, 2.0);
        p.fov = std::clamp(p.fov, kNarrowestFov, maxFov(p.wide));
    }
    return p;
}

Sweep CameraTrack::sweep(double time, double from, double to) const {
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (keys[i].ease != Ease::Hold) continue;
        const double jump = keys[i + 1].time;
        if (jump <= time) from = std::max(from, jump);
        else to = std::min(to, std::nextafter(jump, time));
    }
    return {at(from), at(to)};
}

CameraPose presetPose(ViewPreset preset, const CameraPose& from, double aspect) {
    CameraPose p;
    p.yaw = from.yaw;
    // Coming from a planet, look at the horizon again instead of at the ground.
    if (preset != ViewPreset::TinyPlanet && preset != ViewPreset::CrystalBall) p.pitch = std::abs(from.pitch) > 60 ? 0 : from.pitch;
    switch (preset) {
        case ViewPreset::Linear: p.fov = 90; break;
        case ViewPreset::Dewarp: p.fov = 110; break;  // wider than Linear, and lines still straight
        case ViewPreset::UltraWide: p.fov = 150; p.wide = 0.6; break;
        case ViewPreset::TinyPlanet: p.pitch = -90; p.fov = 290; p.wide = 1; break;
        case ViewPreset::CrystalBall: p.fov = 246; p.wide = 2; break;
    }
    // A planet or ball has to fit across an upright picture. fov is measured for a wide one, so open it up.
    if (aspect < 1 && p.wide >= 1)
        p.fov = std::min(maxFov(p.wide), std::atan(std::tan(p.fov * std::numbers::pi / 720) / aspect) * 720 / std::numbers::pi);
    return p;
}

}  // namespace e360
