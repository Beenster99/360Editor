// How one section of the timeline takes over from another. Plain numbers, shared by preview, playback and export.
#pragma once

#include <algorithm>
#include <cmath>

namespace e360 {

enum class Blend {
    None,
    Dissolve,  // one picture turns into the other
    Black,     // through black
    White,     // through white
    Wipe       // the new picture is uncovered from the left
};
constexpr int kBlendCount = 5;

// One end of a section. The change starts `half` seconds before the cut and ends `half` seconds after it, so nothing
// on the timeline moves. Each clip shows what it filmed beyond its trim, or holds its first or last picture.
struct Joint {
    Blend kind = Blend::None;
    double half = 0;
    // Pictures and sound of both sections are needed at once.
    bool both() const { return half > 0 && (kind == Blend::Dissolve || kind == Blend::Wipe); }
    bool operator==(const Joint&) const = default;
};

// How to draw the picture of the section at the playhead, and that of its neighbour if there is one.
struct Mix {
    double own = 1, other = 0;   // how strongly each covers what is under it
    double wipe = 0;             // the left part of the frame, 0 to 1, that belongs to the one on top
    bool ownOnTop = true;        // the later section goes on top
    bool white = false;          // what lies under everything
    bool wiping = false;
    bool plain() const { return own == 1 && other == 0 && !wiping; }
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
    switch (j.kind) {
        case Blend::None: return {};
        case Blend::Dissolve:
            m.own = arriving ? p : 1;
            m.other = arriving ? 1 : p;
            break;
        case Blend::White: m.white = true; [[fallthrough]];
        case Blend::Black: m.own = std::abs(2 * p - 1); break;
        case Blend::Wipe:
            m.other = 1;
            m.wipe = p;
            m.wiping = true;
            break;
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
