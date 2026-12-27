// When a clip was filmed, from what the file says. Cameras disagree about time zones: the name has the camera's own time,
// and the time inside the file may be the same again or real UTC.
#pragma once

#include "gps/GpsTrack.h"

#include <optional>
#include <span>

namespace e360 {

struct ClipClock {
    std::optional<double> utc;    // the first moment of the clip, seconds since 1970...
    std::optional<double> local;  // ...or by a clock in a time zone nobody wrote down, counted as if that were UTC
    std::optional<double> raw() const { return utc ? utc : local; }
};

// `stamp` is the creation time in the file, `seconds` how long the clip is.
ClipClock readClock(const QString& fileName, std::optional<double> stamp, double seconds);

struct ClipStart {
    double utc = 0;
    std::optional<double> zone;  // hours ahead of UTC, when that had to be guessed
};
// The start in UTC. An unknown time zone is one that puts the clip inside one of the rides, near where that ride was;
// `here` is the zone of this computer at that time, in hours, which is the likeliest.
std::optional<ClipStart> startOf(const ClipClock& clock, double seconds, std::span<const std::shared_ptr<const GpsTrack>> rides, double here);

}  // namespace e360
