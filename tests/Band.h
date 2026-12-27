// Music with a beat for the tests, made as it is needed.
#pragma once

#include <cmath>

// A small band: bass drum, snare and cymbal, and a bass that changes its note with every bar of four.
// `lead` seconds of silence come first, and `beat` is how long one beat lasts. Between -1 and 1 or a little over.
inline double band(double t, double lead, double beat) {
    const double at = (t - lead) / beat;
    if (at < 0) return 0;
    const int n = int(at);
    const double since = (at - n) * beat, half = std::fmod(at * 2, 1.0) * beat / 2;
    unsigned h = unsigned(t * 48000) * 2654435761u;
    h ^= h >> 15, h *= 2246822519u, h ^= h >> 13;
    const double noise = double(h) / 2147483648.0 - 1;
    constexpr double notes[] = {55, 43.65, 65.41, 49};
    const double note = notes[(n / 4) % 4] * 2;
    double v = 0.18 * std::sin(2 * M_PI * note * t) + 0.08 * std::sin(2 * M_PI * note * 3 * t);
    if (n % 2 == 0) v += (n % 4 == 0 ? 0.6 : 0.45) * std::exp(-since * 16) * std::sin(2 * M_PI * (50 * since + 4 * (1 - std::exp(-since * 30))));
    else v += 0.3 * std::exp(-since * 22) * (noise + std::sin(2 * M_PI * 190 * since));
    v += 0.09 * std::exp(-half * 70) * noise;
    if (n % 16 == 0) v += 0.2 * std::exp(-since * 5) * noise;
    return v;
}
