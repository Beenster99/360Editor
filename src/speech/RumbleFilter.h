#pragma once

#include "speech/Microphones.h"

#include <array>
#include <cmath>

namespace e360 {

// Takes out the rumble of wind and engine below a voice (Butterworth, 150 Hz, fourth order).
class RumbleFilter {
public:
    float operator()(float x) {
        double v = x;
        for (size_t i = 0; i < 2; ++i) {
            constexpr double q[] = {0.541196, 1.306563};
            const double w = 2 * 3.14159265358979 * 150 / kHearRate, a = std::sin(w) / (2 * q[i]), c = std::cos(w), n = 1 + a;
            const double b0 = (1 + c) / 2 / n, b1 = -(1 + c) / n, a1 = -2 * c / n, a2 = (1 - a) / n;
            auto& s = m_state[i];
            const double y = b0 * v + s[0];
            s[0] = b1 * v - a1 * y + s[1];
            s[1] = b0 * v - a2 * y;
            v = y;
        }
        return float(v);
    }

private:
    std::array<std::array<double, 2>, 2> m_state{};
};

}  // namespace e360
