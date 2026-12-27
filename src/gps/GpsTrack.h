// A recorded ride: where someone was at each moment. Never changes once read, so threads can share it.
#pragma once

#include <QString>
#include <memory>
#include <optional>
#include <vector>

namespace e360 {

struct GpsPoint {
    double time = 0;            // seconds since 1970, UTC
    double lat = 0, lon = 0;    // degrees
    std::optional<double> elevation, speed;  // metres, and metres a second as the device measured it
    bool fresh = false;         // the first one after the recording was stopped
};

class GpsTrack {
public:
    struct Moment {
        double lat = 0, lon = 0, elevation = 0, speed = 0;  // metres a second
        double distance = 0;                                // metres since the start
        size_t index = 0;                                   // the last point at or before it
    };

    // Reads .gpx, .tcx and .fit. Returns nullptr and sets `error` to a sentence fit to show a person.
    static std::shared_ptr<const GpsTrack> read(const QString& file, QString& error);
    // Puts the points in order and leaves out impossible ones. Null when fewer than two are left.
    static std::shared_ptr<const GpsTrack> from(std::vector<GpsPoint> points);

    const std::vector<GpsPoint>& points() const { return m_points; }
    double start() const { return m_points.front().time; }
    double end() const { return m_points.back().time; }
    bool covers(double time) const { return time >= start() && time <= end(); }
    // Empty outside the ride, and where the recording was stopped for a while.
    std::optional<Moment> at(double time) const;

    bool hasElevation() const { return !m_elevation.empty(); }
    double length() const { return m_distance.back(); }
    double distanceOf(size_t point) const { return m_distance[point]; }
    double elevationAt(double distance) const;
    // The box round the whole ride, in degrees, and its longer side in metres. East may be more than 180.
    double south() const { return m_south; }
    double north() const { return m_north; }
    double west() const { return m_west; }
    double east() const { return m_east; }
    double reach() const { return m_reach; }
    double topSpeed() const { return m_top; }
    // When the rider set off after standing still.
    const std::vector<double>& departures() const { return m_departures; }

private:
    GpsTrack() = default;
    size_t before(double time) const;
    double distanceAt(double time) const;
    double speedAt(double time) const;
    std::vector<GpsPoint> m_points;
    std::vector<double> m_distance, m_elevation;  // for each point; the second is empty when the file has none
    std::vector<double> m_departures;
    double m_top = 0, m_south = 90, m_north = -90, m_west = 0, m_east = 0, m_reach = 0;
};

// Metres between two places.
double metresBetween(double lat1, double lon1, double lat2, double lon2);

}  // namespace e360
