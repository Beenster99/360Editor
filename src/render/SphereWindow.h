// An ordinary flat picture cut out of the sphere, for the tracker and colour matching to look at. It is drawn from both lenses, so a
// subject crosses from one to the other without the tracker noticing.
#pragma once

#include "media/ClipReader.h"
#include "media/Stabilizer.h"

#include <array>
#include <optional>
#include <vector>

namespace e360 {

using Direction = std::array<double, 3>;  // unit length

Direction rotate(const Rotation& r, const Direction& d);
Direction unrotate(const Rotation& r, const Direction& d);  // the other way
Rotation compose(const Rotation& a, const Rotation& b);     // a after b
double angleBetween(const Direction& a, const Direction& b);  // radians

struct SphereWindow {
    Rotation bodyFromWindow = kNoRotation;  // columns: the window's right, forward and up
    double fov = 60;                        // degrees across; the window is square

    // Points run from 0 to 1, right and down.
    Direction at(double x, double y) const;
    std::optional<std::array<double, 2>> pointOf(const Direction& body) const;  // nullopt behind the window
};

// RGB bytes, size x size. False when the pixels could not be read.
bool drawWindow(const ClipInfo& clip, const FrameSet& frames, const SphereWindow& window, int size,
                std::vector<uint8_t>& rgb);

// What a view sees of a 360 clip, or the whole of an ordinary one squeezed into a square, as RGB rows from the top.
bool drawSmall(const ClipInfo& clip, const FrameSet& frames, const Rotation& bodyFromWindow, double fov, int size,
               std::vector<uint8_t>& rgb);

}  // namespace e360
