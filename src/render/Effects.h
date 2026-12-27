// What can be done to a section's finished picture. Plain numbers, shared by preview and export.
#pragma once

#include <algorithm>
#include <array>

namespace e360 {

enum class Effect { Blur, SoftEdges, Sharpen, Glow, Vignette, Grain, Fringe, Pixelate };
constexpr int kEffectCount = 8;
// Each one's name in a project file, after "effect.".
constexpr std::array<const char*, kEffectCount> kEffectNames{"blur", "softEdges", "sharpen", "glow", "vignette", "grain", "fringe", "pixelate"};

struct EffectSettings {
    std::array<double, kEffectCount> amount{};  // 0 is off, 1 the most
    double noise = 0;                           // how much picture noise to take out first, from 0 to 1
    double operator[](Effect e) const { return amount[size_t(e)]; }
    bool any() const { return noise > 0 || std::any_of(amount.begin(), amount.end(), [](double a) { return a > 0; }); }
    bool operator==(const EffectSettings&) const = default;
};

}  // namespace e360
