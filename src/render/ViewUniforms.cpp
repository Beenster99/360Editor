#include "render/ViewUniforms.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180.0;

// 3x3 row major to a column-major 4x4.
void put(float (&out)[16], const std::array<double, 9>& m) {
    std::memset(out, 0, sizeof out);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) out[c * 4 + r] = float(m[size_t(r * 3 + c)]);
    out[15] = 1.0f;
}

Rotation multiply(const Rotation& a, const Rotation& b) {
    Rotation m{};
    for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c)
            for (size_t k = 0; k < 3; ++k) m[r * 3 + c] += a[r * 3 + k] * b[k * 3 + c];
    return m;
}

void putYuv(float (&out)[3][4], const Picture& p) {
    double kr = 0.2126, kb = 0.0722;
    if (p.matrix() == Picture::Matrix::Bt601) { kr = 0.299; kb = 0.114; }
    if (p.matrix() == Picture::Matrix::Bt2020) { kr = 0.2627; kb = 0.0593; }
    const double kg = 1 - kr - kb;
    // Texture reads give code / 255, or for P010 code * 64 / 65535.
    const double max = p.tenBit() ? 1023.0 : 255.0;
    const double unit = p.tenBit() ? 65535.0 / 64.0 : 255.0;  // texture value to code
    const double step = p.tenBit() ? 4.0 : 1.0;
    const double yLow = p.fullRange() ? 0 : 16 * step, ySpan = p.fullRange() ? max : 219 * step;
    const double cMid = 128 * step, cSpan = p.fullRange() ? max : 224 * step;
    const double y = unit / ySpan, c = unit / cSpan;
    const double rows[3][2] = {{0, 2 * (1 - kr)},
                               {-2 * (1 - kb) * kb / kg, -2 * (1 - kr) * kr / kg},
                               {2 * (1 - kb), 0}};
    for (int i = 0; i < 3; ++i) {
        out[i][0] = float(y);
        out[i][1] = float(rows[i][0] * c);
        out[i][2] = float(rows[i][1] * c);
        out[i][3] = float(-yLow / ySpan - (rows[i][0] + rows[i][1]) * cMid / cSpan);
    }
}

}  // namespace

double maxFov(double wide) { return 150 + 180 * std::clamp(wide, 0.0, 1.0); }

CameraPose tidyPose(CameraPose p) {
    p.yaw = std::remainder(p.yaw, 360.0);
    p.pitch = std::clamp(p.pitch, -90.0, 90.0);
    p.roll = std::remainder(p.roll, 360.0);
    p.wide = std::clamp(p.wide, 0.0, 2.0);
    p.fov = std::clamp(p.fov, kNarrowestFov, maxFov(p.wide));
    return p;
}

CameraPose dragPose(CameraPose p, double dx, double dy) {
    const double degrees = 2 * halfHeight(p) / kDeg, r = p.roll * kDeg;
    const double x = dx * std::cos(r) - dy * std::sin(r), y = dx * std::sin(r) + dy * std::cos(r);
    p.yaw -= x * degrees / std::max(0.2, std::cos(p.pitch * kDeg));
    p.pitch += y * degrees;
    return tidyPose(p);
}

double halfHeight(const CameraPose& pose) {
    const double w = std::max(0.0, pose.wide), half = 0.5 * std::clamp(pose.fov, 1.0, maxFov(w)) * kDeg;
    double r = std::tan(std::min(half, 1.5));
    if (w >= 1) r = 2 * std::tan(half / 2);
    else if (w > 0) {
        // Invert the blend in view.frag, so that the angle means the same however soft the edges are.
        double low = 0, high = 1e3;
        for (int i = 0; i < 60; ++i) {
            r = (low + high) / 2;
            ((1 - w) * std::atan(r) + w * 2 * std::atan(r / 2) < half ? low : high) = r;
        }
    }
    return r * 9.0 / 16.0;
}

CameraPose framed(const CameraPose& pose, const Framing& f) {
    if (f == Framing{} || pose.wide < 0) return pose;
    const auto m = multiply(poseMatrix(pose), poseMatrix({f.pan, f.tilt}));
    CameraPose out = pose;
    // Straight up or down, any pan will do; the roll makes up for it.
    if (std::hypot(m[1], m[4]) > 1e-9) out.yaw = std::atan2(m[1], m[4]) / kDeg;
    out.pitch = std::asin(std::clamp(m[7], -1.0, 1.0)) / kDeg;
    const auto level = poseMatrix({out.yaw, out.pitch});
    double cosine = 0, sine = 0;
    for (size_t i = 0; i < 3; ++i) {
        cosine += m[i * 3] * level[i * 3];
        sine -= m[i * 3] * level[i * 3 + 2];
    }
    out.roll = std::atan2(sine, cosine) / kDeg;
    if (f.zoom != 1) {
        const double r = halfHeight(pose) * 16 / 9 / std::max(0.01, f.zoom), w = std::min(1.0, pose.wide);
        out.fov = std::clamp(2 * ((1 - w) * std::atan(r) + w * 2 * std::atan(r / 2)) / kDeg, 1.0, maxFov(w));
    }
    return out;
}

std::optional<std::array<double, 3>> viewRay(const CameraPose& pose, double aspect, double x, double y) {
    const double half = halfHeight(pose), px = x * aspect * half, py = y * half, wide = pose.wide;
    if (wide > 1) {
        const double n = std::sqrt(px * px + (wide + 1) * (wide + 1) + py * py);
        const double ray[3] = {px / n, (wide + 1) / n, py / n};
        const double along = wide * ray[1], inside = along * along - (wide * wide - 1);
        if (inside < 0) return {};
        const double far = along + std::sqrt(inside);
        return std::array{far * ray[0], far * ray[1] - wide, far * ray[2]};
    }
    const double r = std::hypot(px, py), theta = (1 - wide) * std::atan(r) + wide * 2 * std::atan(r / 2);
    if (r < 1e-9) return std::array{0.0, 1.0, 0.0};
    return std::array{px / r * std::sin(theta), std::cos(theta), py / r * std::sin(theta)};
}

std::array<double, 9> poseMatrix(const CameraPose& p) {
    const double cy = std::cos(p.yaw * kDeg), sy = std::sin(p.yaw * kDeg);
    const double cp = std::cos(p.pitch * kDeg), sp = std::sin(p.pitch * kDeg);
    const double cr = std::cos(p.roll * kDeg), sr = std::sin(p.roll * kDeg);
    // Columns are the camera's right, forward and up in body axes: turn, then tilt, then roll.
    const double right0[3] = {cy, -sy, 0}, forward[3] = {sy * cp, cy * cp, sp}, up0[3] = {-sy * sp, -cy * sp, cp};
    std::array<double, 9> m{};
    for (size_t i = 0; i < 3; ++i) {
        m[i * 3 + 0] = right0[i] * cr - up0[i] * sr;
        m[i * 3 + 1] = forward[i];
        m[i * 3 + 2] = right0[i] * sr + up0[i] * cr;
    }
    return m;
}

ViewUniforms makeUniforms(const ClipInfo& clip, const Picture& picture, const CameraPose& camera, int outWidth,
                          int outHeight, const Rotation& bodyFromView, const JoinFix* join, int lookSize, const Framing& framing) {
    ViewUniforms u{};
    const CameraPose pose = clip.projection == Projection::Flat ? camera : framed(camera, framing);
    putYuv(u.yuv, picture);
    put(u.viewToBody, multiply(bodyFromView, poseMatrix(pose)));
    const bool screen = pose.wide < 0 && clip.projection == Projection::Flat;  // see kWholeSphere
    const double aspect = screen ? 16.0 / 9 : double(outWidth) / std::max(1, outHeight);
    // The angle is defined across a 16:9 frame, so changing the window shape keeps the zoom.
    u.frame[0] = float(halfHeight(screen ? CameraPose{0, 0, 0, kScreenFov, 0} : pose));
    u.frame[1] = float(aspect);
    u.frame[2] = float(pose.wide);
    u.frame[3] = float(2.0 * kDeg);
    u.flatMap[3] = float(lookSize);

    if (clip.projection == Projection::Flat) {
        u.mode[0] = 0;
        double shown = double(picture.width()) * clip.pixelAspect / picture.height();
        if (clip.rotation % 180) shown = 1 / shown;
        // How much of the clip the picture spans: more than 1 leaves bars, less cuts something off.
        double span[2] = {aspect > shown ? aspect / shown : 1.0, aspect > shown ? 1.0 : shown / aspect};
        const double closer = std::max(0.01, framing.zoom) * (framing.fill ? std::max(span[0], span[1]) : 1.0), move[2] = {framing.x, framing.y};
        for (int i = 0; i < 2; ++i) {
            span[i] /= closer;
            u.flatMap[i] = float(span[i]);
            u.lensFocalCentre[0][2 + i] = float(std::max(0.0, 1 - span[i]) * std::clamp(move[i], -1.0, 1.0));
        }
        u.flatMap[2] = float(clip.rotation / 90);
        return u;
    }
    if (clip.projection == Projection::Equirect || !clip.sphere) {
        u.mode[0] = 2;
        return u;
    }
    const SphereModel& s = *clip.sphere;
    u.mode[0] = 1;
    u.mode[1] = s.sideBySide ? 0 : 1;
    u.mode[3] = s.lens[0].bodyToLens[7] > 0 ? 0 : 1;
    if (join) {
        u.mode[2] = 1;
        std::memcpy(u.join, join->step, sizeof u.join);
    }
    for (int i = 0; i < 2; ++i) {
        const Lens& l = s.lens[size_t(i)];
        put(u.bodyToLens[i], l.bodyToLens);
        u.lensFocalCentre[i][0] = float(l.focal[0] / s.lensWidth);
        u.lensFocalCentre[i][1] = float(l.focal[1] / s.lensHeight);
        u.lensFocalCentre[i][2] = float(l.centre[0] / s.lensWidth);
        u.lensFocalCentre[i][3] = float(l.centre[1] / s.lensHeight);
        for (int k = 0; k < 4; ++k) u.lensK[i][k] = float(l.k[size_t(k)]);
        u.lensK4Theta[i][0] = float(l.k[4]);
        u.lensK4Theta[i][1] = float(l.maxTheta);
        u.lensK4Theta[i][2] = s.sideBySide && i == 1 ? 0.5f : 0.0f;
        u.lensK4Theta[i][3] = s.sideBySide ? 0.5f : 1.0f;
    }
    return u;
}

void addSweep(ViewUniforms& u, const Sweep& camera, int outWidth, int outHeight, const Rotation& bodyFromView, const Framing& framing) {
    const Sweep sweep{framed(camera.open, framing), framed(camera.close, framing)};
    if (u.mode[0] == 0 || sweep.open == sweep.close || outWidth < 1 || outHeight < 1) return;
    const Rotation open = multiply(bodyFromView, poseMatrix(sweep.open)), close = multiply(bodyFromView, poseMatrix(sweep.close));
    const auto turned = [](const Rotation& m, const std::array<double, 3>& v) {
        std::array<double, 3> d{};
        for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2];
        return d;
    };
    const auto angle = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
        const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
        return 2 * std::asin(std::min(1.0, std::sqrt(x * x + y * y + z * z) / 2));
    };
    // How far things move across the picture, in pixels, at a few places.
    const double aspect = double(outWidth) / outHeight;
    double pixels = 0, widest = 0;
    for (const double y : {-1.0, 0.0, 1.0})
        for (const double x : {-1.0, 0.0, 1.0}) {
            const auto a = viewRay(sweep.open, aspect, x, y), b = viewRay(sweep.close, aspect, x, y);
            const auto next = viewRay(sweep.open, aspect, x + (x > 0 ? -2.0 : 2.0) / outWidth, y);
            if (!a || !b || !next) continue;
            const double moved = angle(turned(open, *a), turned(close, *b));
            widest = std::max(widest, moved);
            pixels = std::max(pixels, moved / std::max(angle(*a, *next), 1e-6));
        }
    // Half round in one picture has no direction any more.
    if (pixels < 1 || widest > 2.5) return;
    put(u.viewToBody, open);
    put(u.endToBody, close);
    u.frame[0] = float(halfHeight(sweep.open));
    u.frame[2] = float(sweep.open.wide);
    u.end[0] = float(halfHeight(sweep.close));
    u.end[1] = float(sweep.close.wide);
    u.end[2] = float(std::clamp(std::ceil(pixels / 2) + 1, 2.0, 64.0));
}

ViewUniforms makeBoxUniforms(const ClipInfo& clip, const Picture& picture, const ShadowBox& box, const JoinFix* join) {
    ViewUniforms u = makeUniforms(clip, picture, {.wide = 1}, 1, 1, box.axes, join);
    u.frame[0] = float(box.halfHeight * ShadowFinder::kReach);
    u.frame[1] = float(box.halfWidth / box.halfHeight);
    u.end[3] = 4;  // the clip has far more pixels there than are drawn
    return u;
}

void addShadow(ViewUniforms& u, const ShadowSettings& settings, const ShadowFinder::Shadow& found) {
    if (u.mode[0] == 0) return;
    put(u.boxFromBody, opposite(settings.box.axes));
    for (int c = 0; c < 3; ++c) u.shadow[c] = float(1 - std::pow(double(found.light[c]), settings.strength));
    u.shadowReach[0] = float(1 / (settings.box.halfWidth * ShadowFinder::kReach));
    u.shadowReach[1] = float(1 / (settings.box.halfHeight * ShadowFinder::kReach));
    u.shadow[3] = 1;
}

double joinReach(const ClipInfo& clip) {
    if (clip.projection != Projection::DualFisheye || !clip.sphere) return 0;
    const double edge = std::min(clip.sphere->lens[0].maxTheta, clip.sphere->lens[1].maxTheta) - 90.5 * kDeg;
    return edge < 4 * kDeg ? 0 : std::min(edge, 7 * kDeg);
}

ViewUniforms makeJoinUniforms(const ClipInfo& clip, const Picture& picture) {
    ViewUniforms u = makeUniforms(clip, picture, {}, 16, 9);
    u.mode[0] = 3;
    u.frame[3] = float(joinReach(clip));
    return u;
}

}  // namespace e360
