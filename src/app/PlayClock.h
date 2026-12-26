// The time a playing clip has reached. Runs on the computer's clock, which is smooth, and is steered by
// what the sound card has really played, which is what people hear. All times are seconds.
#pragma once

#include <cmath>

namespace e360 {

class PlayClock {
public:
    // Starts at `from` in the clip. With sound, time stands still until the sound card gets going.
    void start(double from, double wall, bool withSound) {
        m_base = from - wall;
        m_from = m_heard = from;
        m_heardAt = wall;
        m_waiting = withSound;
    }

    double at(double wall) const { return m_waiting && wall - m_heardAt < kPatience ? m_from : m_base + wall; }

    // True once the sound card has got going.
    bool hasSound() const { return m_heard > m_from; }

    // Call often while playing. `heard` is the moment of the clip that is coming out of the speakers.
    // False when the sound has fallen far behind, for instance because the device was slow to wake. The picture
    // doesn't go back for it: the sound should skip ahead to at(wall).
    bool follow(double heard, double wall) {
        // The sound card reports in steps, so only a fresh step says anything.
        if (heard <= m_heard) return true;
        const bool first = m_waiting && wall - m_heardAt < kPatience;
        m_waiting = false;
        m_heard = heard;
        m_heardAt = wall;
        const double off = heard - (m_base + wall);
        if (!first && off < -kJump) return false;
        m_base += first || std::abs(off) > kJump ? off : off * kGain;
        return true;
    }

private:
    static constexpr double kPatience = 0.5;  // a sound card silent for this long isn't coming
    static constexpr double kJump = 0.1;
    static constexpr double kGain = 0.1;
    double m_base = 0, m_from = 0, m_heard = 0, m_heardAt = 0;
    bool m_waiting = false;
};

}  // namespace e360
