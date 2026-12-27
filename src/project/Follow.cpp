#include "project/Follow.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

using Vector = std::array<double, 3>;
constexpr double kDeg = std::numbers::pi / 180;
constexpr double kBlend = 1.0;  // seconds to hand over between the subject and the keyframes

Vector unit(Vector v) {
    const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n < 1e-9) return {0, 1, 0};
    for (double& x : v) x /= n;
    return v;
}

double smoothstep(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// Along the great circle, at an even speed.
Vector between(const Vector& a, const Vector& b, double f) {
    const double c = std::clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0, 1.0), angle = std::acos(c);
    double wa = 1 - f, wb = f;
    if (angle > 1e-4 && angle < 3.1) {
        wa = std::sin((1 - f) * angle) / std::sin(angle);
        wb = std::sin(f * angle) / std::sin(angle);
    }
    return unit({a[0] * wa + b[0] * wb, a[1] * wa + b[1] * wb, a[2] * wa + b[2] * wb});
}

}  // namespace

std::shared_ptr<const SubjectTrail> makeTrail(const SubjectPath& path, const Stabilizer* stabilizer,
                                              const StabilizeSettings& settings) {
    // Into the view's axes first. Between two sightings the subject is taken to move steadily there, where the
    // camera's own shake is gone.
    std::vector<Vector> seen;
    for (const auto& p : path.points) {
        const Rotation r = stabilizer ? stabilizer->bodyFromView(p.time, settings) : kNoRotation;
        const Vector& d = p.direction;
        seen.push_back(unit({r[0] * d[0] + r[3] * d[1] + r[6] * d[2], r[1] * d[0] + r[4] * d[1] + r[7] * d[2],
                             r[2] * d[0] + r[5] * d[1] + r[8] * d[2]}));
    }
    auto trail = std::make_shared<SubjectTrail>();
    trail->start = path.points.front().time;
    const double length = path.points.back().time - trail->start;
    const size_t count = size_t(std::ceil(length / trail->step - 1e-6)) + 1;
    size_t i = 0;
    for (size_t k = 0; k < count; ++k) {
        const double t = std::min(trail->start + double(k) * trail->step, path.points.back().time);
        while (i + 2 < seen.size() && path.points[i + 1].time <= t) ++i;
        if (seen.size() == 1) trail->directions.push_back(seen[0]);
        else {
            const double t0 = path.points[i].time, t1 = path.points[i + 1].time;
            trail->directions.push_back(between(seen[i], seen[i + 1], std::clamp((t - t0) / (t1 - t0), 0.0, 1.0)));
        }
    }
    return trail;
}

FollowCamera::FollowCamera(CameraTrack track, const Follow& follow, std::shared_ptr<const SubjectTrail> trail, double end)
    : m_track(std::move(track)), m_pan(follow.pan), m_tilt(follow.tilt), m_start(trail->start), m_end(end),
      m_step(trail->step) {
    const auto& in = trail->directions;
    const int n = int(in.size());
    const double calm = std::clamp(follow.calm, 0.0, 1.0), sigma = 0.02 + 1.2 * calm * calm;  // seconds
    // Past either end the path is mirrored through its last point, so the view neither lags nor stops short there.
    const auto weights = [&](double s) {
        std::vector<double> w(size_t(std::ceil(3 * s / m_step)) + 1);
        for (size_t k = 0; k < w.size(); ++k) w[k] = std::exp(-0.5 * std::pow(double(k) * m_step / s, 2));
        return w;
    };
    const auto w = weights(sigma);
    std::vector<Vector> smooth(in.size());
    for (int i = 0; i < n; ++i) {
        Vector sum{0, 0, 0};
        for (int k = -int(w.size()) + 1; k < int(w.size()); ++k) {
            const int j = i + k;
            const Vector& end = in[size_t(j < 0 ? 0 : n - 1)];
            const Vector& p = in[size_t(std::clamp(j < 0 ? -j : j >= n ? 2 * (n - 1) - j : j, 0, n - 1))];
            for (size_t c = 0; c < 3; ++c) sum[c] += w[size_t(std::abs(k))] * (j < 0 || j >= n ? 2 * end[c] - p[c] : p[c]);
        }
        smooth[size_t(i)] = unit(sum);
    }
    double yaw = 0;
    std::vector<double> yaws, trust;
    for (const Vector& d : smooth) {
        const double level = std::hypot(d[0], d[1]);
        const double raw = level > 1e-6 ? std::atan2(d[0], d[1]) / kDeg : yaw;
        yaw = m_aims.empty() ? raw : yaw + std::remainder(raw - yaw, 360.0);
        m_aims.push_back({yaw, std::asin(std::clamp(d[2], -1.0, 1.0)) / kDeg});
        yaws.push_back(yaw);
        trust.push_back(level * level + 1e-4);
    }
    // A subject passing overhead spins the pan round in an instant. Up there the pan hardly matters to where the
    // view points, so let the moments before and after decide it, and turn slowly.
    const auto slow = weights(std::max(sigma, 0.7));
    for (int i = 0; i < n; ++i) {
        const double steep = smoothstep((std::abs(m_aims[size_t(i)].pitch) - 50) / 20);
        if (steep <= 0) continue;
        double sum = 0, total = 0;
        for (int j = std::max(0, i - int(slow.size()) + 1); j < std::min(n, i + int(slow.size())); ++j) {
            const double v = slow[size_t(std::abs(j - i))] * trust[size_t(j)];
            sum += v * yaws[size_t(j)];
            total += v;
        }
        m_aims[size_t(i)].yaw += steep * (sum / total - yaws[size_t(i)]);
    }
}

FollowCamera::Aim FollowCamera::subject(double time) const {
    const double at = std::clamp((time - m_start) / m_step, 0.0, double(m_aims.size() - 1));
    const size_t i = std::min(size_t(at), m_aims.size() - 1), j = std::min(i + 1, m_aims.size() - 1);
    const double f = at - double(i);
    return {m_aims[i].yaw + f * (m_aims[j].yaw - m_aims[i].yaw), m_aims[i].pitch + f * (m_aims[j].pitch - m_aims[i].pitch)};
}

double FollowCamera::hold(double time) const {
    if (m_track.keys.empty()) return 1;
    return smoothstep(1 - std::max(m_start - time, time - m_end) / kBlend);
}

CameraPose FollowCamera::at(double time) const {
    CameraPose pose = m_track.at(time);
    const double held = hold(time);
    if (held <= 0) return pose;
    const Aim aim = subject(time);
    // Point off the subject by the framing, measured in the picture. Adding it to the pan would swing the
    // view about when the subject is high up.
    const double p = m_pan * kDeg, t = m_tilt * kDeg;
    const auto m = poseMatrix({aim.yaw, aim.pitch});
    const double v[3] = {std::sin(p) * std::cos(t), std::cos(p) * std::cos(t), std::sin(t)};
    double d[3];
    for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2];
    const double yaw = std::hypot(d[0], d[1]) > 1e-6 ? std::atan2(d[0], d[1]) / kDeg : aim.yaw;
    const double pitch = std::asin(std::clamp(d[2], -1.0, 1.0)) / kDeg;
    pose.yaw = std::remainder(pose.yaw + held * std::remainder(yaw - pose.yaw, 360.0), 360.0);
    pose.pitch += held * (pitch - pose.pitch);
    return pose;
}

Sweep FollowCamera::sweep(double time, double from, double to) const {
    const CameraPose here = at(time), under = m_track.at(time);
    const double free = 1 - hold(time);
    Sweep s = m_track.sweep(time, from, to);
    for (CameraPose* p : {&s.open, &s.close}) {
        p->yaw = here.yaw + free * std::remainder(p->yaw - under.yaw, 360.0);
        p->pitch = std::clamp(here.pitch + free * (p->pitch - under.pitch), -90.0, 90.0);
    }
    return s;
}

void FollowCamera::frame(const CameraPose& pose, double time, double& pan, double& tilt) const {
    const Aim aim = subject(time);
    const auto m = poseMatrix({aim.yaw, aim.pitch}), to = poseMatrix({pose.yaw, pose.pitch});
    double v[3] = {};
    for (size_t i = 0; i < 3; ++i)
        for (size_t k = 0; k < 3; ++k) v[i] += m[k * 3 + i] * to[k * 3 + 1];
    pan = std::atan2(v[0], v[1]) / kDeg;
    tilt = std::asin(std::clamp(v[2], -1.0, 1.0)) / kDeg;
}

CameraTrack keyframesFor(const FollowCamera& camera, const CameraTrack& track, double start, double end, double last,
                         double frame, double tolerance) {
    // Take in the handover on either side, where there is one.
    if (!track.keys.empty()) {
        start = std::max(0.0, start - kBlend);
        end += kBlend;
    }
    end = std::clamp(end, start, last);
    CameraTrack out;
    out.still = track.still;
    for (const auto& k : track.keys)
        if (k.time < start || k.time > end) out.insert(k);
    const auto place = [&](double t) { out.insert({t, camera.at(t), Ease::Smooth}); };
    place(start);
    if (end - start < 2 * frame) return out;
    place(end);
    const int steps = int((end - start) / frame);
    // Add a keyframe wherever a move strays furthest, until none strays too far.
    for (int round = 0; round < 24; ++round) {
        std::vector<double> add;
        double worst = tolerance, where = -1;
        int in = out.before(start);
        for (int i = 1; i < steps; ++i) {
            const double t = start + i * frame;
            if (const int now = out.before(t); now != in) {
                if (where >= 0) add.push_back(where);
                worst = tolerance;
                where = -1;
                in = now;
            }
            if (out.find(t, 2.5 * frame) >= 0) continue;
            const CameraPose want = camera.at(t), got = out.at(t);
            const double level = std::cos(want.pitch * kDeg);
            const double off = std::max({std::abs(std::remainder(want.yaw - got.yaw, 360.0)) * level, std::abs(want.pitch - got.pitch),
                                         std::abs(std::remainder(want.roll - got.roll, 360.0)), std::abs(want.fov - got.fov),
                                         20 * std::abs(want.wide - got.wide)});
            if (off > worst) { worst = off; where = t; }
        }
        if (where >= 0) add.push_back(where);
        if (add.empty()) break;
        for (double t : add) place(t);
    }
    return out;
}

}  // namespace e360
