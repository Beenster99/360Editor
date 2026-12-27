// The sound of one section of a clip: which of it belongs, and how loud. For playing and for export.
#pragma once

#include "media/ClipReader.h"
#include "render/Blend.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace e360 {

inline int16_t louder(int16_t sample, double by) { return int16_t(std::clamp(std::lround(sample * by), -32768L, 32767L)); }

struct SectionSound {
    double from = 0, to = std::numeric_limits<double>::infinity();  // seconds of the clip
    Joint in, out;
    double volume = 1;

    // The sound also runs on while the section shows beside another.
    double first() const { return from - (in.both() ? in.half : 0); }
    double last() const { return to + (out.both() ? out.half : 0); }

    // Cuts off what doesn't belong and sets the level of the rest. `time` is the clip time of the first sample, before and after.
    void shape(std::vector<int16_t>& samples, double& time) const {
        constexpr double kRate = ClipReader::kAudioRate;
        if (const double end = last(); std::isfinite(end))
            if (const auto keep = int64_t(std::llround((end - time) * kRate)); keep < int64_t(samples.size() / 2))
                samples.resize(size_t(std::max<int64_t>(0, keep)) * 2);
        if (in.both() && time < first()) {
            const auto skip = std::min(int64_t(std::llround((first() - time) * kRate)), int64_t(samples.size() / 2));
            samples.erase(samples.begin(), samples.begin() + ptrdiff_t(skip * 2));
            time += double(skip) / kRate;
        }
        if (in.half <= 0 && out.half <= 0 && volume == 1) return;
        // In steps of a millisecond or so, straight in between.
        constexpr size_t kStep = 64;
        const auto level = [&](size_t i) { const double t = time + double(i) / kRate; return volume * soundAt(in, out, t - from, to - t); };
        double a = level(0);
        for (size_t i = 0, n = samples.size() / 2; i < n; i += kStep) {
            const double b = level(i + kStep);
            if (a != 1 || b != 1)
                for (size_t k = i; k < std::min(n, i + kStep); ++k) {
                    const double g = a + (b - a) * double(k - i) / double(kStep);
                    samples[k * 2] = louder(samples[k * 2], g);
                    samples[k * 2 + 1] = louder(samples[k * 2 + 1], g);
                }
            a = b;
        }
    }
};

}  // namespace e360
