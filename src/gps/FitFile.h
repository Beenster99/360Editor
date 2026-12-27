// The .fit files of Garmin and other bike computers.
#pragma once

#include "gps/GpsTrack.h"

#include <QByteArray>

namespace e360 {

// Every recorded position. Empty when it isn't such a file, or has none. A file that was cut short gives what is there.
std::vector<GpsPoint> readFit(const QByteArray& file);

}  // namespace e360
