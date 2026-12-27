#include "beat/BeatFit.h"

#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr double kTiny = 1e-6;

size_t nearest(const std::vector<double>& beats, double t) {
    const auto i = size_t(std::lower_bound(beats.begin(), beats.end(), t) - beats.begin());
    return i == beats.size() || (i > 0 && t - beats[i - 1] <= beats[i] - t) ? i - 1 : i;
}

// From this beat to the next, or from the one before at the end.
double gapAt(const std::vector<double>& beats, size_t i) { return i + 1 < beats.size() ? beats[i + 1] - beats[i] : beats[i] - beats[i - 1]; }

bool reaches(const Room& r, double length) { return length >= std::min(kShortestFit, r.length) - kTiny && length <= r.length + r.before + r.after + kTiny; }

}  // namespace

std::vector<Nudge> cutsToBeat(const std::vector<double>& beats, const std::vector<Room>& sections) {
    std::vector<Nudge> out(sections.size());
    if (beats.size() < 2) return out;
    double was = 0, now = 0;
    for (size_t i = 0; i < sections.size(); ++i) {
        const Room& r = sections[i];
        was += r.length;
        const size_t mid = nearest(beats, was);
        const double reach = 1.5 * gapAt(beats, mid);
        double best = -1;
        for (size_t k = mid > 2 ? mid - 2 : 0; k < std::min(beats.size(), mid + 3); ++k) {
            const double off = std::abs(beats[k] - was);
            if (off <= reach && reaches(r, beats[k] - now) && (best < 0 || off < std::abs(best - was))) best = beats[k];
        }
        if (best >= 0) {
            const double more = best - now - r.length;
            out[i].after = std::min(more, r.after);
            out[i].before = more - out[i].after;
        }
        now += r.length + out[i].before + out[i].after;
    }
    return out;
}

std::vector<Nudge> evenSections(const std::vector<double>& beats, const std::vector<Room>& sections, int each) {
    std::vector<Nudge> out(sections.size());
    if (beats.size() < 2 || each < 1) return out;
    double now = 0;
    for (size_t i = 0; i < sections.size(); ++i) {
        const Room& r = sections[i];
        const size_t from = nearest(beats, now);
        // Before the music starts there is nothing to count, so the first cut waits for it.
        const double early = beats[from] - now;
        const size_t skip = early > gapAt(beats, from) * 0.5 ? size_t(std::max(0.0, each - std::ceil(early / gapAt(beats, from) - kTiny))) : size_t(each);
        const bool heard = std::abs(early) <= gapAt(beats, from) * (from == 0 ? each : 1.0);
        for (size_t to = std::min(beats.size() - 1, from + skip); heard; --to) {
            const double length = beats[to] - now;
            if (length < kShortestFit) break;
            if (reaches(r, length)) {
                const double more = length - r.length;
                // Half at each end, and the rest where there is room.
                out[i].after = std::clamp(more / 2, more - r.before, r.after);
                out[i].before = more - out[i].after;
                break;
            }
            if (to == 0) break;
        }
        now += r.length + out[i].before + out[i].after;
    }
    return out;
}

std::vector<double> movesToBeat(const std::vector<double>& beats, const std::vector<double>& keys, double start, double end) {
    std::vector<double> out = keys;
    if (beats.size() < 2) return out;
    constexpr double kEdge = 0.1;
    for (size_t i = 0; i < keys.size(); ++i) {
        const double t = keys[i];
        const size_t b = nearest(beats, t);
        const double gap = gapAt(beats, b), to = beats[b];
        const bool dense = (i > 0 && t - keys[i - 1] < 0.95 * gap) || (i + 1 < keys.size() && keys[i + 1] - t < 0.95 * gap);
        if (dense || t < start + kEdge || t > end - kEdge || std::abs(to - t) > gap || to < start + kEdge || to > end - kEdge) continue;
        out[i] = to;
    }
    // None may meet or pass another.
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 1; i < out.size(); ++i) {
            if (out[i] - out[i - 1] > 0.05 || (out[i] == keys[i] && out[i - 1] == keys[i - 1])) continue;
            out[i] = keys[i], out[i - 1] = keys[i - 1];
            again = true;
        }
    }
    return out;
}

}  // namespace e360
