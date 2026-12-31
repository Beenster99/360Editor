// Makes one clip look like another: measures brightness, white balance and colourfulness of both, and moves
// the first towards the second. How far depends on how alike the scenes are: a beach is bright and sandy because it is
// a beach, not because of its camera, so a street matched to it only moves a little.
#pragma once

#include "color/Cube.h"

#include <cstdint>
#include <span>

namespace e360 {

struct ColorStats {
    std::array<float, 5> luma{};  // brightness that 5, 25, 50, 75 and 95 % of the picture stays under
    Rgb neutral{1, 1, 1};         // what grey things look like, as a share of their brightness
    float colourful = 0;          // how far colours are from grey, on average
    // What the picture shows, as shares of it: for its dark, middle and bright third, how much is grey and how much has
    // each of six hues. Another camera hardly changes these. All zero in projects saved before this was measured.
    std::array<float, 21> shows{};
    bool operator==(const ColorStats&) const = default;
};

// From RGB bytes. The pixels of several pictures can be put together.
ColorStats measureColor(std::span<const uint8_t> rgb);

// 1 for two cameras on one scene, 0 for scenes with little in common.
float alike(const ColorStats& a, const ColorStats& b);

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
