// The shadow of the camera, its stick or whoever holds them: where the person said it is, and finding its shape there.
// The sun stays put, so on the whole the shadow keeps its direction in the world however the camera turns and travels.
#pragma once

#include "media/Stabilizer.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace e360 {

// A box round the shadow, as seen from the camera. Its axes: x right, y at the box's middle, z up. Sizes are on the plane of a
// stereographic picture, where a direction is at 2 * (x, z) / (1 + y).
struct ShadowBox {
    Rotation axes = kNoRotation;         // from the box's axes to the world's, or to the body's
    double halfWidth = 0, halfHeight = 0;
    bool operator==(const ShadowBox&) const = default;
};

// The box at one moment of the clip. The world is Stabilizer's; without motion data it is the body.
struct ShadowMark {
    double time = 0;
    ShadowBox box;
    bool operator==(const ShadowMark&) const = default;
};

// What to do about it in one picture.
struct ShadowSettings {
    ShadowBox box;        // axes to the body's
    double strength = 0;  // 0 leaves the shadow alone, 1 takes all of it away
    bool any() const { return strength > 0 && box.halfWidth > 0 && box.halfHeight > 0; }
    bool operator==(const ShadowSettings&) const = default;
};

// Takes the world's axes to the body's at a moment.
Rotation bodyFromWorld(const Stabilizer* stabilizer, double time);
// The smallest box round these directions. `right` is the way the box's x should point, as near as it can. Nullopt when they are
// spread too far, or are all in one place. All in body axes.
std::optional<ShadowBox> boxRound(const std::vector<std::array<double, 3>>& directions, const std::array<double, 3>& right);
ShadowBox turned(const ShadowBox& box, const Rotation& by);
Rotation opposite(const Rotation& r);
// Between marks the box moves from one to the next. `marks` are in order of time.
ShadowSettings shadowAt(const std::vector<ShadowMark>& marks, double strength, const Stabilizer* stabilizer, double time);

// Finds the shadow in small pictures of the box and its surroundings.
class ShadowFinder {
public:
    static constexpr int kSize = 256;
    static constexpr double kReach = 1.5;  // the picture is this much larger than the box

    struct Shadow {
        std::vector<uint8_t> cover;    // kSize rows of kSize, the lowest first: how much of the sun is hidden
        float light[3] = {1, 1, 1};    // what is left of red, green and blue where all of it is
    };

    // `picture` holds kSize rows of kSize RGBA pixels. `time` is the picture's; what is found settles over pictures that
    // follow each other, and starts afresh after a jump.
    const Shadow& update(const uint8_t* picture, bool rowsDown, double time);

private:
    Shadow m_shadow;
    std::vector<float> m_mean;  // brightness over the last moments, in which the ground passing by has blurred
    std::array<double, 3> m_drop{};  // natural log of what the shadow takes away
    double m_sure = 0;
    double m_time = -1;
    bool m_any = false;
};

}  // namespace e360
