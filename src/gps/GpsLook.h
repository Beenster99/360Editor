// What a project remembers about GPS: the files, and how the gauges look.
#pragma once

#include <QColor>
#include <QString>
#include <array>
#include <vector>

namespace e360 {

enum class GaugeKind { Speed, Route, Elevation };
constexpr int kGaugeCount = 3;
constexpr double kSmallestGauge = 6, kLargestGauge = 60;

struct Gauge {
    bool on = true;
    double x = 0.5, y = 0.5;  // its middle, 0 to 1 from the top left of the picture
    double size = 20;         // its height, in hundredths of the picture's shorter side
    bool operator==(const Gauge&) const = default;
};

struct GpsLook {
    std::array<Gauge, kGaugeCount> gauges{Gauge{true, 0.12, 0.85, 18}, Gauge{true, 0.89, 0.2, 30}, Gauge{true, 0.8, 0.88, 14}};
    bool miles = false;   // and feet
    bool dial = false;    // speed as a dial, not only a number
    bool nearby = false;  // the route and elevation close to the rider, not of the whole ride
    bool box = false;     // a dark box behind each
    QColor color = QColor(0xff, 0xb0, 0x2e);  // what has been ridden
    bool operator==(const GpsLook&) const = default;
};

struct Gps {
    std::vector<QString> files;  // full paths
    GpsLook look;
    bool operator==(const Gps&) const = default;
};

}  // namespace e360
