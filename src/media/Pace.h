// How fast a section of a clip plays: at one speed, or changing evenly from one speed to another.
#pragma once

#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kSlowest = 0.1, kFastest = 16;

struct Speed {
    double start = 1, end = 1;  // 2 is twice as fast
    bool plain() const { return start == 1 && end == 1; }
    bool operator==(const Speed&) const = default;
};

// Turns the clip's own time into the time that passes for someone who watches, and back. Both are the same number at the
// start of the section, and everywhere at speed 1. Beyond its ends a section goes on at the speed it has there.
class Pace {
public:
    Pace() = default;
    // `to` must be a real time when the speed isn't 1.
    Pace(double from, double to, Speed speed) : m_from(from), m_speed(speed) {
        m_lasts = std::max(0.0, to - from) * 2 / (speed.start + speed.end);
    }
    bool plain() const { return m_speed.plain(); }
    double watched(double clip) const {
        if (plain()) return clip;
        const double x = clip - m_from, whole = m_lasts * (m_speed.start + m_speed.end) / 2;
        if (x <= 0 || m_lasts <= 0) return m_from + x / m_speed.start;
        if (x >= whole) return m_from + m_lasts + (x - whole) / m_speed.end;
        return m_from + 2 * x / (m_speed.start + std::sqrt(m_speed.start * m_speed.start + 2 * gain() * x));
    }
    double clip(double watched) const {
        if (plain()) return watched;
        const double t = watched - m_from;
        if (t <= 0 || m_lasts <= 0) return m_from + t * m_speed.start;
        if (t >= m_lasts) return m_from + m_lasts * (m_speed.start + m_speed.end) / 2 + (t - m_lasts) * m_speed.end;
        return m_from + m_speed.start * t + gain() * t * t / 2;
    }
    double speedAt(double clip) const {
        const double t = watched(clip) - m_from;
        return t <= 0 || m_lasts <= 0 ? m_speed.start : t >= m_lasts ? m_speed.end : m_speed.start + gain() * t;
    }
    bool operator==(const Pace&) const = default;

private:
    double gain() const { return (m_speed.end - m_speed.start) / m_lasts; }
    double m_from = 0, m_lasts = 0;
    Speed m_speed;
};

}  // namespace e360
