#include "reframe/Travel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180;
constexpr int kWindows = 8, kSize = 160, kLevels = 3, kReach = 4, kCell = 16;
constexpr double kFov = 60, kTilt = -4;
constexpr double kStill = 0.25 * kDeg;  // anything that moved less says nothing about where to
constexpr double kLoose = 0.12 * kDeg;  // how exactly a point's movement is known

SphereWindow windowAt(int i, const Rotation& bodyFromWorld) {
    SphereWindow w;
    w.fov = kFov;
    w.bodyFromWindow = compose(bodyFromWorld, poseMatrix({i * 360.0 / kWindows, kTilt}));
    return w;
}

struct Image {
    int size = 0;
    std::vector<float> v;
    float at(int x, int y) const { return v[size_t(y) * size_t(size) + size_t(x)]; }
    float smooth(double x, double y) const {
        x = std::clamp(x, 0.0, size - 1.001);
        y = std::clamp(y, 0.0, size - 1.001);
        const int i = int(x), j = int(y);
        const float a = float(x - i), b = float(y - j);
        return (at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b;
    }
};
using Pyramid = std::array<Image, kLevels>;

Pyramid pyramidOf(const std::vector<float>& picture) {
    Pyramid p;
    p[0] = {kSize, picture};
    for (size_t l = 1; l < kLevels; ++l) {
        const Image& big = p[l - 1];
        p[l].size = big.size / 2;
        for (int y = 0; y < p[l].size; ++y)
            for (int x = 0; x < p[l].size; ++x)
                p[l].v.push_back((big.at(2 * x, 2 * y) + big.at(2 * x + 1, 2 * y) + big.at(2 * x, 2 * y + 1) + big.at(2 * x + 1, 2 * y + 1)) / 4);
    }
    return p;
}

struct Slope { float xx = 0, xy = 0, yy = 0; };

// Where a small patch of `a` went in `b` (Lucas and Kanade), coarse to fine. False when it can't be told.
bool trace(const Pyramid& a, const Pyramid& b, double x, double y, double& toX, double& toY) {
    double dx = toX - x, dy = toY - y;
    constexpr int side = 2 * kReach + 1;
    std::array<float, side * side> patch, gx, gy;
    for (int l = kLevels - 1; l >= 0; --l) {
        const Image &from = a[size_t(l)], &to = b[size_t(l)];
        const double scale = 1.0 / (1 << l), cx = (x + 0.5) * scale - 0.5, cy = (y + 0.5) * scale - 0.5;
        Slope s;
        for (int j = 0, k = 0; j < side; ++j)
            for (int i = 0; i < side; ++i, ++k) {
                const double px = cx + i - kReach, py = cy + j - kReach;
                patch[size_t(k)] = from.smooth(px, py);
                const float u = gx[size_t(k)] = (from.smooth(px + 1, py) - from.smooth(px - 1, py)) / 2;
                const float v = gy[size_t(k)] = (from.smooth(px, py + 1) - from.smooth(px, py - 1)) / 2;
                s.xx += u * u, s.xy += u * v, s.yy += v * v;
            }
        const double det = double(s.xx) * s.yy - double(s.xy) * s.xy;
        if (det < 1e-9) return false;
        for (int step = 0; step < 10; ++step) {
            double ex = 0, ey = 0;
            for (int j = 0, k = 0; j < side; ++j)
                for (int i = 0; i < side; ++i, ++k) {
                    const double off = patch[size_t(k)] - to.smooth(cx + dx * scale + i - kReach, cy + dy * scale + j - kReach);
                    ex += off * gx[size_t(k)], ey += off * gy[size_t(k)];
                }
            const double mx = (s.yy * ex - s.xy * ey) / det, my = (s.xx * ey - s.xy * ex) / det;
            dx += mx / scale, dy += my / scale;
            if (std::hypot(mx, my) < 0.01) break;
        }
        if (std::hypot(dx, dy) > kSize / 2.0) return false;
    }
    toX = x + dx, toY = y + dy;
    const double edge = kReach;
    return toX > edge && toY > edge && toX < kSize - 1 - edge && toY < kSize - 1 - edge;
}

struct Moved {
    Direction middle, by;  // `by` is a small step along the sphere
    double far = 0;
};

double dot(const Direction& a, const Direction& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// How well going towards `to` explains what moved.
double agreement(const std::vector<Moved>& all, const Direction& to) {
    double sum = 0;
    for (const Moved& m : all) {
        const double along = dot(to, m.middle), level = std::sqrt(std::max(1e-6, 1 - along * along));
        // Away from where the camera goes, along the great circle through it.
        double way = 0;
        for (size_t i = 0; i < 3; ++i) way -= (to[i] - along * m.middle[i]) / level * m.by[i];
        if (way <= 0) continue;
        const double off = std::sqrt(std::max(0.0, m.far * m.far - way * way)), loose = kLoose + 0.06 * m.far;
        sum += std::exp(-off * off / (loose * loose));
    }
    return sum;
}

Direction towards(double yaw, double pitch) { return {std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)}; }

}  // namespace

Rotation Travel::world(const Stabilizer& motion, double time) { return motion.bodyFromView(time, {false, true, true, 0}); }

Travel::Round Travel::look(const ClipInfo& clip, const FrameSet& frames, const Rotation& bodyFromWorld) {
    Round out;
    std::vector<uint8_t> rgb;
    for (int w = 0; w < kWindows; ++w) {
        if (!drawWindow(clip, frames, windowAt(w, bodyFromWorld), kSize, rgb)) return {};
        std::vector<float> grey(size_t(kSize * kSize));
        for (size_t i = 0; i < grey.size(); ++i) grey[i] = (0.3f * rgb[i * 3] + 0.59f * rgb[i * 3 + 1] + 0.11f * rgb[i * 3 + 2]) / 255;
        out.window.push_back(std::move(grey));
    }
    return out;
}

std::optional<Travel::Heading> Travel::between(const Round& before, const Round& after) {
    if (before.window.size() != kWindows || after.window.size() != kWindows) return {};
    std::vector<Moved> moved;
    int seen = 0;
    for (int w = 0; w < kWindows; ++w) {
        const Pyramid a = pyramidOf(before.window[size_t(w)]), b = pyramidOf(after.window[size_t(w)]);
        const SphereWindow window = windowAt(w, kNoRotation);
        const Image& picture = a[0];
        constexpr int margin = kReach + 2;
        for (int cy = 0; cy + kCell <= kSize; cy += kCell)
            for (int cx = 0; cx + kCell <= kSize; cx += kCell) {
                // The best corner in each cell, so that the points are spread out.
                double best = 2e-3;
                int bx = -1, by = -1;
                for (int y = std::max(cy, margin); y < std::min(cy + kCell, kSize - margin); y += 2)
                    for (int x = std::max(cx, margin); x < std::min(cx + kCell, kSize - margin); x += 2) {
                        Slope s;
                        for (int j = -2; j <= 2; ++j)
                            for (int i = -2; i <= 2; ++i) {
                                const float u = (picture.at(x + i + 1, y + j) - picture.at(x + i - 1, y + j)) / 2, v = (picture.at(x + i, y + j + 1) - picture.at(x + i, y + j - 1)) / 2;
                                s.xx += u * u, s.xy += u * v, s.yy += v * v;
                            }
                        const double half = (s.xx + s.yy) / 2, least = half - std::sqrt((s.xx - s.yy) * (s.xx - s.yy) / 4 + s.xy * s.xy);
                        if (least > best) best = least, bx = x, by = y;
                    }
                if (bx < 0) continue;
                double tx = bx, ty = by;
                if (!trace(a, b, bx, by, tx, ty)) continue;
                double backX = bx, backY = by;
                if (!trace(b, a, tx, ty, backX, backY) || std::hypot(backX - bx, backY - by) > 0.5) continue;
                ++seen;
                const Direction from = window.at((bx + 0.5) / kSize, (by + 0.5) / kSize), to = window.at((tx + 0.5) / kSize, (ty + 0.5) / kSize);
                Moved m;
                double n = 0;
                for (size_t i = 0; i < 3; ++i) m.by[i] = to[i] - from[i], m.middle[i] = to[i] + from[i], n += m.middle[i] * m.middle[i];
                for (double& v : m.middle) v /= std::sqrt(n);
                m.far = std::sqrt(dot(m.by, m.by));
                if (m.far > kStill) moved.push_back(m);
            }
    }
    // When travelling, nearly everything but the sky and the person moves.
    if (moved.size() < 24 || double(moved.size()) < 0.15 * seen) return {};
    double best = 0, yaw = 0, pitch = 0;
    const auto attempt = [&](double y, double p) {
        if (const double s = agreement(moved, towards(y * kDeg, p * kDeg)); s > best) best = s, yaw = y, pitch = p;
    };
    // Roads go up and down a little.
    for (double y = 0; y < 360; y += 4)
        for (double p = -16; p <= 16; p += 4) attempt(y, p);
    for (double step = 2; step > 0.2; step /= 2) {
        const double y = yaw, p = pitch;
        for (int i = -1; i <= 1; ++i)
            for (int j = -1; j <= 1; ++j) attempt(y + i * step, std::clamp(p + j * step, -20.0, 20.0));
    }
    const double sure = best / double(moved.size());
    if (sure < 0.35) return {};
    return Heading{0, std::remainder(yaw, 360.0), std::min(1.0, sure)};
}

std::shared_ptr<const SubjectPath> Travel::path(std::vector<Heading> all, double start, double end, const Stabilizer& motion) {
    constexpr double kNear = 2, kCalm = 0.5, kStep = 0.2;  // seconds
    // The direction of a stretch of them, and how much they agree on it.
    const auto mean = [&](double time, double sigma, int without, double& agree) {
        double x = 0, y = 0, total = 0;
        for (int i = 0; i < int(all.size()); ++i) {
            const Heading& h = all[size_t(i)];
            const double w = i == without ? 0 : h.sure * std::exp(-0.5 * std::pow((h.time - time) / sigma, 2));
            x += w * std::sin(h.yaw * kDeg), y += w * std::cos(h.yaw * kDeg), total += w;
        }
        agree = total > 1e-9 ? std::hypot(x, y) / total : 0;
        return std::atan2(x, y) / kDeg;
    };
    // One that points quite another way than those around it is a mistake: a lorry filling half the picture, say.
    std::vector<Heading> good;
    for (int i = 0; i < int(all.size()); ++i) {
        double agree = 0;
        const double around = mean(all[size_t(i)].time, kNear / 2, i, agree);
        if (agree < 0.8 || std::abs(std::remainder(all[size_t(i)].yaw - around, 360.0)) < 50) good.push_back(all[size_t(i)]);
    }
    all = std::move(good);
    if (all.size() < 2 && !(all.size() == 1 && end - start < 1.5)) return nullptr;

    auto out = std::make_shared<SubjectPath>();
    const auto place = [&](double t) {
        const auto next = std::lower_bound(all.begin(), all.end(), t, [](const Heading& h, double v) { return h.time < v; });
        double yaw = 0, agree = 0;
        if (next == all.begin()) yaw = mean(all.front().time, kCalm, -1, agree);
        else if (next == all.end()) yaw = mean(all.back().time, kCalm, -1, agree);
        else if (const Heading& last = *(next - 1); next->time - last.time > kNear) {
            const double from = mean(last.time, kCalm, -1, agree), to = mean(next->time, kCalm, -1, agree);
            yaw = from + std::remainder(to - from, 360.0) * (t - last.time) / (next->time - last.time);
        } else yaw = mean(t, kCalm, -1, agree);
        out->points.push_back({t, rotate(world(motion, t), towards(yaw * kDeg, 0)), 30});
    };
    for (double t = start; t < end - kStep / 2; t += kStep) place(t);
    place(end);
    out->end = end;
    return out;
}

}  // namespace e360
