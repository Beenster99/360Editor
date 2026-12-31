// How one section of the timeline takes over from another. Plain numbers, shared by preview, playback and export.
#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>

namespace e360 {

// Projects keep the names, so add new ones at the end only.
enum class Blend {
    None,
    Dissolve,  // one picture turns into the other
    Black,     // through black
    White,     // through white
    // The new picture is uncovered: from the left, towards the left, upwards, downwards, or from the middle.
    Wipe, WipeLeft, WipeUp, WipeDown, Doors, Curtain, Box,
    // The new picture comes in over the old one, moving this way.
    SlideLeft, SlideRight, SlideUp, SlideDown,
    // It pushes the old one out.
    PushLeft, PushRight, PushUp, PushDown,
    // The old one comes closer until it is gone, or the new one comes from close by.
    ZoomIn, ZoomOut
};
constexpr const char* kBlendNames[] = {"none", "dissolve", "black", "white", "wipe", "wipeLeft", "wipeUp", "wipeDown", "doors", "curtain", "box",
                                       "slideLeft", "slideRight", "slideUp", "slideDown", "pushLeft", "pushRight", "pushUp", "pushDown", "zoomIn", "zoomOut"};
constexpr int kBlendCount = int(std::size(kBlendNames));
static_assert(kBlendCount == int(Blend::ZoomOut) + 1);
constexpr bool showsBoth(Blend b) { return b != Blend::None && b != Blend::Black && b != Blend::White; }

// One end of a section. The change starts `half` seconds before the cut and ends `half` seconds after it, so nothing
// on the timeline moves. Each clip shows what it filmed beyond its trim, or holds its first or last picture.
struct Joint {
    Blend kind = Blend::None;
    double half = 0;
    // Pictures and sound of both sections are needed at once.
    bool both() const { return half > 0 && showsBoth(kind); }
    bool operator==(const Joint&) const = default;
};

// Where one of the two pictures is, in parts of the frame, from its top left corner.
struct Place {
    double left = 0, top = 0, right = 1, bottom = 1;  // it shows only in here
    double x = 0, y = 0;  // how far it has moved
    double size = 1;      // about its middle
    bool operator==(const Place&) const = default;
};

// How to draw the picture of the section at the playhead, and that of its neighbour if there is one.
struct Mix {
    double own = 1, other = 0;   // how strongly each covers what is under it
    bool ownOnTop = true;        // the later section goes on top
    bool white = false;          // what lies under everything
    Place ownPlace, otherPlace;
    bool plain() const { return own == 1 && other == 0; }
    bool operator==(const Mix&) const = default;
};

// `since` is how long ago the section began, `left` how long it still has.
inline Mix mixAt(const Joint& in, const Joint& out, double since, double left) {
    const bool leaving = out.half > 0 && left < out.half, arriving = !leaving && in.half > 0 && since < in.half;
    if (!leaving && !arriving) return {};
    const Joint& j = leaving ? out : in;
    const double p = std::clamp(leaving ? 0.5 - left / j.half / 2 : 0.5 + since / j.half / 2, 0.0, 1.0);
    Mix m;
    m.ownOnTop = arriving;
    if (j.kind == Blend::None) return {};
    if (!showsBoth(j.kind)) {
        m.white = j.kind == Blend::White;
        m.own = std::abs(2 * p - 1);
        return m;
    }
    m.other = 1;
    // The new one is always on top.
    double& strength = arriving ? m.own : m.other;
    Place &fresh = arriving ? m.ownPlace : m.otherPlace, &old = arriving ? m.otherPlace : m.ownPlace;
    const double eased = p * p * (3 - 2 * p), far = 1 - eased;  // things that move start and stop gently
    const auto move = [&](double x, double y, bool push) {
        fresh.x = -x * far, fresh.y = -y * far;
        if (push) old.x = x * eased, old.y = y * eased;
    };
    switch (j.kind) {
        case Blend::None: case Blend::Black: case Blend::White: break;
        case Blend::Dissolve: strength = p; break;
        case Blend::Wipe: fresh.right = p; break;
        case Blend::WipeLeft: fresh.left = 1 - p; break;
        case Blend::WipeUp: fresh.top = 1 - p; break;
        case Blend::WipeDown: fresh.bottom = p; break;
        case Blend::Box: [[fallthrough]];
        case Blend::Doors: fresh.left = 0.5 - p / 2, fresh.right = 0.5 + p / 2; if (j.kind == Blend::Doors) break; [[fallthrough]];
        case Blend::Curtain: fresh.top = 0.5 - p / 2, fresh.bottom = 0.5 + p / 2; break;
        case Blend::SlideLeft: move(-1, 0, false); break;
        case Blend::SlideRight: move(1, 0, false); break;
        case Blend::SlideUp: move(0, -1, false); break;
        case Blend::SlideDown: move(0, 1, false); break;
        case Blend::PushLeft: move(-1, 0, true); break;
        case Blend::PushRight: move(1, 0, true); break;
        case Blend::PushUp: move(0, -1, true); break;
        case Blend::PushDown: move(0, 1, true); break;
        case Blend::ZoomIn: strength = eased, old.size = 1 + 1.5 * p * p; break;
        case Blend::ZoomOut: strength = eased, fresh.size = 1 + 1.5 * (1 - p) * (1 - p); break;
    }
    return m;
}

// How loud a section's own sound is at the same moment. Two sounds that cross keep their strength together, so each
// follows a curve rather than a straight line. `since` and `left` go below 0 where the section only shows beside another.
inline double soundAt(const Joint& in, const Joint& out, double since, double left) {
    const auto part = [](const Joint& j, double inside) {
        if (j.half <= 0) return 1.0;
        if (!j.both()) return std::clamp(inside / j.half, 0.0, 1.0);
        return std::sqrt(std::clamp(0.5 + inside / j.half / 2, 0.0, 1.0));
    };
    return part(in, since) * part(out, left);
}

}  // namespace e360
