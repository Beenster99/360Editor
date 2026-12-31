#include "speech/Speakers.h"

#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr double kVerySame = 0.75;

using Point = std::array<double, VoiceLook::kSize + 1>;

double apart(const Point& a, const Point& b) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += (a[i] - b[i]) * (a[i] - b[i]);
    return sum;
}

double likeness(const Point& a, const Point& b) {
    double ab = 0, aa = 1e-9, bb = 1e-9;
    for (size_t i = 0; i < VoiceLook::kSize; ++i) ab += a[i] * b[i], aa += a[i] * a[i], bb += b[i] * b[i];
    return ab / std::sqrt(aa * bb);
}

struct Groups {
    std::vector<int> of;
    std::array<Point, 2> middle{};
    std::array<int, 2> size{};
};

// Shares the points out between two middles, over and over until nothing changes. Marked ones (0 or 1) stay where they are.
Groups settle(const std::vector<Point>& points, const std::vector<int>& marked, std::array<Point, 2> middle) {
    Groups g;
    g.of.assign(points.size(), -1);
    g.middle = middle;
    for (int round = 0; round < 30; ++round) {
        bool changed = false;
        std::array<Point, 2> sum{};
        g.size = {};
        for (size_t i = 0; i < points.size(); ++i) {
            const int to = marked[i] >= 0 ? marked[i] : apart(points[i], g.middle[1]) < apart(points[i], g.middle[0]);
            changed = changed || to != g.of[i];
            g.of[i] = to;
            ++g.size[size_t(to)];
            for (size_t c = 0; c < sum[0].size(); ++c) sum[size_t(to)][c] += points[i][c];
        }
        for (size_t w = 0; w < 2; ++w)
            if (g.size[w] > 0)
                for (size_t c = 0; c < sum[w].size(); ++c) g.middle[w][c] = sum[w][c] / g.size[w];
        if (!changed) break;
    }
    return g;
}

}  // namespace

Conversation tellApart(const std::vector<Speech>& speech, const Heard& heard, const VoiceLooks& looks, const std::vector<Speech>& marked) {
    Conversation out;
    const auto markAt = [&](double t) {
        for (const Speech& m : marked)
            if (t >= m.start && t < m.end) return m.who;
        return -1;
    };
    std::vector<Point> points;
    std::vector<double> times;
    std::vector<int> known;
    size_t in = 0;
    for (const VoiceLook& l : looks) {
        while (in < speech.size() && speech[in].end < l.time - 0.5) ++in;
        if (in == speech.size()) break;
        if (l.time < speech[in].start - 0.5) continue;
        Point p;
        for (size_t c = 0; c < VoiceLook::kSize; ++c) p[c] = l.like[c] / 127.0;
        p.back() = std::clamp(l.side / 12.0, -1.0, 1.0) / 2;  // a microphone each settles it, a camera's own two hardly count
        points.push_back(p);
        times.push_back(l.time);
        known.push_back(markAt(l.time));
    }

    std::vector<int> who(points.size(), 0);
    if (points.size() >= 2) {
        Groups best;
        std::array<Point, 2> examples{};
        std::array<int, 2> counts{};
        for (size_t i = 0; i < points.size(); ++i) {
            if (known[i] < 0) continue;
            ++counts[size_t(known[i])];
            for (size_t c = 0; c < examples[0].size(); ++c) examples[size_t(known[i])][c] += points[i][c];
        }
        for (size_t w = 0; w < 2; ++w)
            for (double& v : examples[w]) v /= std::max(1, counts[w]);
        if (counts[0] && counts[1]) {
            best = settle(points, known, examples);
        } else {
            // From many starts, the split with the voices furthest apart that isn't only a few odd moments.
            double most = -1;
            const std::vector<int> open(points.size(), -1);
            for (size_t i = 0; i < points.size(); i += std::max<size_t>(1, points.size() / 16)) {
                const auto far = std::max_element(points.begin(), points.end(), [&](const Point& a, const Point& b) { return apart(a, points[i]) < apart(b, points[i]); });
                Groups g = settle(points, open, {points[i], *far});
                if (std::min(g.size[0], g.size[1]) < std::min<int>(2, int(points.size()) / 2)) continue;
                const double part = double(g.size[0]) / double(points.size()), value = apart(g.middle[0], g.middle[1]) * std::sqrt(part * (1 - part));
                if (value > most) most = value, best = std::move(g);
            }
            if (!best.of.empty()) {
                bool swap = best.size[1] > best.size[0];
                if (counts[0] || counts[1]) {  // one example says which is which
                    const size_t w = counts[1] > 0;
                    swap = (apart(examples[w], best.middle[1]) < apart(examples[w], best.middle[0])) != (w == 1);
                }
                if (swap) std::swap(best.middle[0], best.middle[1]);
            }
        }
        if (!best.of.empty()) out.alike = likeness(best.middle[0], best.middle[1]) - (std::abs(best.middle[0].back() - best.middle[1].back()) > 0.5);
        // They said there are two, so only the very same voice stays one person until somebody says otherwise.
        if (!best.of.empty() && (out.alike <= kVerySame || !marked.empty())) {
            // The likeliest order of speakers: changing costs something, more so in the middle of talking.
            const double scale = std::max(apart(best.middle[0], best.middle[1]), 1e-6);
            std::array<double, 2> sum{};
            std::vector<std::array<int, 2>> back(points.size());
            for (size_t i = 0; i < points.size(); ++i) {
                double score = std::clamp((apart(points[i], best.middle[1]) - apart(points[i], best.middle[0])) / scale, -1.0, 1.0);  // for person 0
                if (known[i] >= 0) score = known[i] ? -1e3 : 1e3;
                const double change = i > 0 && times[i] - times[i - 1] < kVoiceStep * 1.2 ? 1 : 0.3;
                std::array<double, 2> next;
                for (size_t w = 0; w < 2; ++w) {
                    const bool stay = sum[w] >= sum[1 - w] - change;
                    back[i][w] = int(stay ? w : 1 - w);
                    next[w] = (stay ? sum[w] : sum[1 - w] - change) + (w ? -score : score);
                }
                sum = next;
            }
            size_t w = sum[1] > sum[0];
            for (size_t i = points.size(); i-- > 0;) {
                who[i] = int(w);
                w = size_t(back[i][w]);
            }
        }
    }

    // Cuts the speech up where the speaker changes, at the quietest moment nearby.
    const auto sureAt = [&](double t) { const auto i = size_t(std::max(0.0, t / kHeardStep)); return i < heard.size() ? int(heard[i]) : 0; };
    size_t near = 0;
    for (const Speech& s : speech) {
        while (near + 1 < times.size() && times[near] < s.start) ++near;
        size_t i = near;
        if (times.empty()) {
            out.speech.push_back({s.start, s.end, 0});
            continue;
        }
        // Too short to have been listened to by itself: as the nearest moment.
        if (times[i] >= s.end && i > 0 && s.start - times[i - 1] < times[i] - s.end) --i;
        Speech part{s.start, s.end, who[i]};
        for (++i; i < times.size() && times[i] < s.end; ++i) {
            if (who[i] == part.who) continue;
            double cut = (times[i - 1] + times[i]) / 2;
            int least = 256;
            for (double t = std::max(part.start + 0.2, times[i - 1] - 0.1); t < std::min(s.end - 0.2, times[i] + 0.1); t += kHeardStep)
                if (sureAt(t) < least) least = sureAt(t), cut = t;
            out.speech.push_back({part.start, cut, part.who});
            part = {cut, s.end, who[i]};
        }
        out.speech.push_back(part);
    }
    // What the person said counts to the letter.
    for (const Speech& m : marked) {
        std::vector<Speech> next;
        for (const Speech& s : out.speech) {
            const double from = std::max(s.start, m.start), to = std::min(s.end, m.end);
            if (to <= from || s.who == m.who) {
                next.push_back(s);
                continue;
            }
            if (from > s.start + 0.05) next.push_back({s.start, from, s.who});
            next.push_back({from > s.start + 0.05 ? from : s.start, to < s.end - 0.05 ? to : s.end, m.who});
            if (to < s.end - 0.05) next.push_back({to, s.end, s.who});
        }
        out.speech = std::move(next);
    }
    // Pieces of one person that touch are one piece.
    std::vector<Speech> joined;
    for (const Speech& s : out.speech) {
        if (!joined.empty() && joined.back().who == s.who && s.start - joined.back().end < 1e-6) joined.back().end = s.end;
        else joined.push_back(s);
    }
    out.speech = std::move(joined);
    return out;
}

}  // namespace e360
