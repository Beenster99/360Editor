// Finds how the two lenses of a 360 camera disagree along the line where they meet, so that view.frag can hide it.
//
// The lenses sit a few centimetres apart, so a close object appears at two slightly different angles. Both see the
// ring around the join, so each picture tells us how far apart, and also how much brighter one lens is there.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace e360 {

struct JoinSettings {
    bool align = true;  // line up close objects
    bool even = true;   // match brightness and colour
    bool any() const { return align || even; }
    bool operator==(const JoinSettings&) const = default;
};

// What to change, for equal steps of angle round the join. Step 0 is centred on "up" and they run towards the right.
struct JoinFix {
    static constexpr int kSteps = 128;
    // [0..2]: natural log of half the brightness ratio, front lens over rear, for red, green and blue.
    // [3]: half the angle between the two sightings, in radians; positive for anything real.
    float step[kSteps][4] = {};
};

class JoinFinder {
public:
    // The size of the pictures it works on: angle round the join across, angle from the join towards the front up.
    static constexpr int kWidth = 512, kHeight = 256;

    // `strip` holds rows of 2 * kWidth RGBA pixels: the front lens, then the rear one. Row 0 is `reach` radians
    // behind the join, or in front of it with `rowsDown`, and the last row the same on the other side.
    // `time` is the picture's. Answers settle over a few pictures in a row and start afresh after a jump.
    const JoinFix& update(const uint8_t* strip, bool rowsDown, double reach, double time, const JoinSettings& settings);

private:
    void findShift(double reach, double blend);
    void findGain(double reach, double blend);

    std::vector<float> m_luma[2], m_edge[2];  // kHeight rows of kWidth
    std::vector<float> m_rgb[2];              // kHeight rows of kSteps, RGB
    std::vector<float> m_cost;                // kSteps rows of candidate shifts
    std::array<float, JoinFix::kSteps> m_shift{};
    std::array<std::array<float, 3>, JoinFix::kSteps> m_gain{};
    JoinSettings m_settings;
    JoinFix m_fix;
    double m_time = -1;
};

}  // namespace e360
