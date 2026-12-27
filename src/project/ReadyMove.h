// Ready-made camera moves, written as ordinary keyframes on top of the camera there is. Plain maths, no Qt.
#pragma once

#include "project/CameraTrack.h"

namespace e360 {

enum class ReadyMove {
    BarrelRoll,  // the picture turns over once, clockwise
    FullTurn,    // the view goes all the way round, to the right
    FromPlanet,  // flies down from a tiny planet to the view at the end
    ToPlanet,    // and the other way
};
inline constexpr int kReadyMoveCount = 4;

// Puts the move between two times. `place` turns 0 to 1 into the time that far along it, which need not be even.
// A roll and a turn are added to what the camera does already; the planets take its place.
CameraTrack withMove(const CameraTrack& track, ReadyMove move, const std::function<double(double)>& place, bool otherWay, double aspect);

}  // namespace e360
