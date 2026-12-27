#include "gps/ClipClock.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QTimeZone>
#include <algorithm>
#include <cmath>

namespace e360 {

ClipClock readClock(const QString& fileName, std::optional<double> stamp, double seconds) {
    // DJI_20260930103404_0022_D, VID_20260930_103404 and the like.
    static const QRegularExpression pattern(R"((?<!\d)(20\d{6})[_-]?(\d{6})(?!\d))");
    std::optional<double> named;
    if (const auto m = pattern.match(fileName); m.hasMatch()) {
        const QDateTime t(QDate::fromString(m.captured(1), "yyyyMMdd"), QTime::fromString(m.captured(2), "HHmmss"), QTimeZone::UTC);
        if (t.isValid()) named = double(t.toSecsSinceEpoch());
    }
    if (!named) return {{}, stamp};
    if (!stamp) return {{}, named};
    // Zones differ by quarters of an hour. The file may have been stamped when the clip began or when it ended.
    for (const double late : {0.0, seconds}) {
        const double apart = *stamp - late - *named, zone = std::round(apart / 900) * 900;
        if (std::abs(apart - zone) < 60 && zone != 0 && std::abs(zone) <= 14 * 3600) return {*named + zone, {}};
    }
    return {{}, named};
}

std::optional<ClipStart> startOf(const ClipClock& clock, double seconds, std::span<const std::shared_ptr<const GpsTrack>> rides, double here) {
    if (clock.utc) return ClipStart{*clock.utc, {}};
    if (!clock.local) return {};
    double best = 1e9;
    ClipStart start{*clock.local - here * 3600, here};
    for (const auto& ride : rides) {
        const GpsPoint& p = ride->points().front();
        const int month = QDateTime::fromSecsSinceEpoch(qint64(p.time), QTimeZone::UTC).date().month();
        const bool summer = std::abs(p.lat) > 25 && (p.lat > 0) == (month >= 4 && month <= 10);
        const double sun = p.lon / 15;
        for (double zone = -12; zone <= 14; zone += 0.5) {
            const double utc = *clock.local - zone * 3600;
            if (!ride->covers(utc + seconds / 2)) continue;
            const bool likely = zone == here && std::abs(here - sun) < 3.1;
            const double cost = likely ? 0 : 1 + std::abs(zone - sun - summer) + (zone == std::floor(zone) ? 0 : 1);
            if (cost < best) {
                best = cost;
                start = {utc, zone};
            }
        }
    }
    return start;
}

}  // namespace e360
