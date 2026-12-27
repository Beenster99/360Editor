#include "reframe/Chooser.h"

#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr double kStep = 0.5;

}  // namespace

std::vector<Choice> chooseShots(const std::vector<Subject>& subjects, int carrier, double start, double end, const Taste& taste) {
    const double lively = std::clamp(taste.lively, 0.0, 1.0), shortest = std::max(1.0, taste.shortest), longest = std::max(taste.longest, shortest);
    std::vector<Choice> out{{Choice::kAhead, start}};
    const int steps = int(std::floor((end - start) / kStep));
    if (steps < 1) return out;
    // How much each subject is worth a look at every step; nothing where it isn't there.
    std::vector<std::vector<double>> worth;
    for (size_t i = 0; i < subjects.size(); ++i) {
        const Subject& s = subjects[i];
        worth.emplace_back(size_t(steps), 0.0);
        const bool me = int(i) == carrier;
        if (me ? !taste.carrier : !taste.kinds[size_t(s.kind)]) continue;
        const double weight = me ? 0.5 : s.kind == Kind::Vehicle ? 0.6 : 1.0;
        size_t at = 0;
        for (int k = 0; k < steps; ++k) {
            const double t = start + k * kStep;
            if (t < s.start() - 0.01 || t > s.end() + 0.01) continue;
            while (at + 1 < s.points.size() && std::abs(s.points[at + 1].time - t) <= std::abs(s.points[at].time - t)) ++at;
            worth.back()[size_t(k)] = weight * s.sure[at] * std::pow(std::min(1.0, s.points[at].size / 15), 0.9);
        }
    }
    const int least = std::max(1, int(std::ceil(shortest / kStep)));
    // The coming moments count: a shot is only started on what stays for long enough.
    const auto coming = [&](int subject, int k) {
        double sum = 0;
        for (int j = k; j < k + least; ++j) {
            const double w = j < steps ? worth[size_t(subject)][size_t(j)] : 0;
            if (w <= 0) return 0.0;
            sum += w;
        }
        return sum / least;
    };
    std::vector<double> shown(subjects.size(), -1e9);
    const double ahead = 0.75 - 0.55 * lively;
    int now = Choice::kAhead, since = 0;
    for (int k = 0; k + least <= steps; ++k) {
        const double held = (k - since) * kStep;
        const bool gone = now != Choice::kAhead && worth[size_t(now)][size_t(std::min(k + 1, steps - 1))] <= 0;
        if (held < shortest && k > 0 && !gone) continue;
        // Everything grows stale: the longer it has been in the picture, the sooner something else takes over.
        const double stay = now == Choice::kAhead ? ahead * std::max(0.65, std::exp(-held / 25)) : worth[size_t(now)][size_t(k)] * std::exp(-held / longest);
        int best = now;
        double most = gone || (now != Choice::kAhead && held >= longest) ? 0 : stay * (k == 0 ? 1 : 1.2);
        if (now != Choice::kAhead && ahead > most) best = Choice::kAhead, most = ahead;
        for (int i = 0; i < int(subjects.size()); ++i) {
            if (i == now) continue;
            // Not the same one again straight away.
            const double rested = 1 - 0.8 * std::exp(-(k * kStep - shown[size_t(i)]) / (i == carrier ? 60 : 25));
            if (const double w = coming(i, k) * rested; w > most) best = i, most = w;
        }
        if (best == now) continue;
        if (now != Choice::kAhead) shown[size_t(now)] = k * kStep;
        now = best;
        since = k;
        if (k == 0) out.back().subject = now;
        else out.push_back({now, start + k * kStep});
    }
    // Something that leaves just before the end is not followed out of sight.
    if (now != Choice::kAhead)
        for (int k = since; k < steps; ++k)
            if (worth[size_t(now)][size_t(k)] <= 0) {
                out.push_back({Choice::kAhead, start + k * kStep});
                break;
            }
    return out;
}

}  // namespace e360
