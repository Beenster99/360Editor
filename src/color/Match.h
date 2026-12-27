// Makes one clip look like another: measures brightness, white balance and colourfulness of both, and moves
// the first towards the second. It works on what is typical of each picture, so they need not show the same thing.
#pragma once

#include "color/Cube.h"

#include <cstdint>
#include <span>

namespace e360 {

struct ColorStats {
    std::array<float, 5> luma{};  // brightness that 5, 25, 50, 75 and 95 % of the picture stays under
    Rgb neutral{1, 1, 1};         // what grey things look like, as a share of their brightness
    float colourful = 0;          // how far colours are from grey, on average
    bool operator==(const ColorStats&) const = default;
};

// From RGB bytes. The pixels of several pictures can be put together.
ColorStats measureColor(std::span<const uint8_t> rgb);

class ColorMatch {
public:
    ColorMatch(const ColorStats& from, const ColorStats& to);
    Rgb apply(const Rgb& colour) const;

private:
    float tone(float luma) const;
    std::array<float, 7> m_x{}, m_y{}, m_slope{};
    Rgb m_grey{};
    Rgb m_gain{};
    float m_saturation = 1;
};

}  // namespace e360
