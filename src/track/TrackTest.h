#pragma once

#include "track/Tracker.h"

namespace e360 {

// Follows whatever is at `pan`, `tilt` (degrees, in the view) from the start of the open clip, writes how it
// went to `report` and quits: 0 when something was followed.
void runTrackTest(Player& player, Tracker& tracker, double pan, double tilt, const QString& report);

}  // namespace e360
