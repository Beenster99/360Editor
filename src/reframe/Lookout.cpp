#include "reframe/Lookout.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180;
constexpr int kWindows = 6;
constexpr double kFov = 78, kTilt = -6;
constexpr double kGone = 2.1;      // seconds unseen before it counts as someone else
constexpr double kLeastSeen = 2.5; // seconds
constexpr double kSmallest = 2.5;  // degrees; anything smaller is only a dot in the picture

Rotation turned(double yaw, double pitch) {
    const auto m = poseMatrix({yaw, pitch});
    return {m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]};
}

}  // namespace

std::vector<Seen> Lookout::look(ThingFinder& finder, const ClipInfo& clip, const FrameSet& frames, const Rotation& level) {
    std::vector<Seen> all;
    std::vector<uint8_t> rgb;
    for (int w = 0; w < kWindows; ++w) {
        SphereWindow window;
        window.fov = kFov;
        window.bodyFromWindow = compose(level, turned(w * 360.0 / kWindows, kTilt));
        if (!drawWindow(clip, frames, window, ThingFinder::kPicture, rgb)) continue;
        for (const Thing& t : finder.find(rgb.data())) {
            const auto& b = t.box;
            const double x = (b[0] + b[2]) / 2, y = (b[1] + b[3]) / 2;
            Seen s;
            s.kind = t.kind;
            s.sure = t.sure;
            s.body = window.at(x, y);
            s.size = std::max(angleBetween(window.at(b[0], y), window.at(b[2], y)), angleBetween(window.at(x, b[1]), window.at(x, b[3]))) / kDeg;
            all.push_back(s);
        }
    }
    // The windows overlap, and someone on a motorbike is both a person and a bike. Keep one of each, the largest first.
    std::sort(all.begin(), all.end(), [](const Seen& a, const Seen& b) { return a.size > b.size; });
    std::vector<Seen> out;
    for (const Seen& s : all) {
        if (s.size < kSmallest) continue;
        const auto same = std::find_if(out.begin(), out.end(), [&](const Seen& o) {
            const double near = angleBetween(o.body, s.body) / kDeg;
            const bool riding = (o.kind == Kind::Rider && s.kind == Kind::Person) || (o.kind == Kind::Person && s.kind == Kind::Rider);
            return near < (o.kind == s.kind ? 0.5 : riding ? 0.6 : 0.0) * o.size;
        });
        if (same == out.end()) {
            out.push_back(s);
            continue;
        }
        if (same->kind != s.kind) same->kind = Kind::Rider;
        same->sure = std::max(same->sure, s.sure);
    }
    return out;
}

void Lookout::add(double time, std::vector<Seen> seen) {
    struct Pair { double off; size_t subject, seen; };
    std::vector<Pair> pairs;
    for (size_t i = 0; i < m_all.size(); ++i) {
        const Subject& s = m_all[i];
        if (time - s.end() > kGone) continue;
        // Where it should be by now, if it goes on the same way.
        const auto& last = s.points.back();
        Direction at = last.direction;
        if (s.points.size() > 1) {
            const auto& before = s.points[s.points.size() - 2];
            const double f = std::min(1.0, (time - last.time) / std::max(0.1, last.time - before.time));
            double n = 0;
            for (size_t c = 0; c < 3; ++c) at[c] += f * (last.direction[c] - before.direction[c]), n += at[c] * at[c];
            for (double& v : at) v /= std::sqrt(std::max(n, 1e-9));
        }
        for (size_t k = 0; k < seen.size(); ++k) {
            const bool alike = s.kind == seen[k].kind || (s.kind == Kind::Rider && seen[k].kind == Kind::Person) || (s.kind == Kind::Person && seen[k].kind == Kind::Rider);
            const double off = std::min(angleBetween(at, seen[k].body), angleBetween(last.direction, seen[k].body)) / kDeg;
            const double ratio = seen[k].size / std::max(last.size, 0.1);
            if (alike && off < 8 + 0.6 * last.size && ratio > 0.4 && ratio < 2.5) pairs.push_back({off, i, k});
        }
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.off < b.off; });
    std::vector<bool> used(m_all.size()), taken(seen.size());
    for (const Pair& p : pairs) {
        if (used[p.subject] || taken[p.seen]) continue;
        used[p.subject] = taken[p.seen] = true;
        Subject& s = m_all[p.subject];
        const Seen& n = seen[p.seen];
        if (n.kind == Kind::Rider) s.kind = Kind::Rider;
        s.points.push_back({time, n.body, n.size});
        s.sure.push_back(n.sure);
    }
    for (size_t k = 0; k < seen.size(); ++k)
        if (!taken[k]) m_all.push_back({seen[k].kind, {{time, seen[k].body, seen[k].size}}, {seen[k].sure}});
}

std::vector<Subject> Lookout::subjects() const {
    std::vector<Subject> out;
    for (const Subject& s : m_all) {
        if (s.end() - s.start() < kLeastSeen) continue;
        // Rocks and bushes now and then look a little like an animal.
        double sure = 0;
        for (double v : s.sure) sure += v / double(s.sure.size());
        if (s.kind != Kind::Animal || sure > 0.6) out.push_back(s);
    }
    return out;
}

int carrier(const std::vector<Subject>& subjects, double start, double end) {
    int best = -1;
    double most = 0.4 * (end - start);
    for (size_t i = 0; i < subjects.size(); ++i) {
        const Subject& s = subjects[i];
        if (s.kind != Kind::Person && s.kind != Kind::Rider) continue;
        Direction mean{0, 0, 0};
        double size = 0;
        for (const auto& p : s.points) {
            for (size_t c = 0; c < 3; ++c) mean[c] += p.direction[c];
            size += p.size / double(s.points.size());
        }
        const double n = std::sqrt(mean[0] * mean[0] + mean[1] * mean[1] + mean[2] * mean[2]);
        for (double& v : mean) v /= std::max(n, 1e-9);
        double spread = 0;
        for (const auto& p : s.points) spread += angleBetween(mean, p.direction) / kDeg / double(s.points.size());
        const double there = s.end() - s.start();
        if (size >= 20 && spread < 6 && there > most) {
            most = there;
            best = int(i);
        }
    }
    return best;
}

}  // namespace e360
