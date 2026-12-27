#include "render/SphereWindow.h"

#include "render/ViewUniforms.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <numbers>
#include <thread>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180;

struct Plane {
    const uint8_t* data;
    int stride, width, height, channels;
    bool wide;  // 16 bits a value

    float read(int x, int y, int c) const {
        const uint8_t* row = data + ptrdiff_t(y) * stride;
        const int i = x * channels + c;
        return wide ? float(reinterpret_cast<const uint16_t*>(row)[i]) / 65535.0f : float(row[i]) / 255.0f;
    }
    float smooth(double x, double y, int c) const {
        x = std::clamp(x - 0.5, 0.0, width - 1.0);
        y = std::clamp(y - 0.5, 0.0, height - 1.0);
        const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
        const float fx = float(x - x0), fy = float(y - y0);
        return (read(x0, y0, c) * (1 - fx) + read(x1, y0, c) * fx) * (1 - fy) +
               (read(x0, y1, c) * (1 - fx) + read(x1, y1, c) * fx) * fy;
    }
};

struct Source {
    Plane luma, chroma;
};

}  // namespace

Direction rotate(const Rotation& r, const Direction& d) {
    return {r[0] * d[0] + r[1] * d[1] + r[2] * d[2], r[3] * d[0] + r[4] * d[1] + r[5] * d[2],
            r[6] * d[0] + r[7] * d[1] + r[8] * d[2]};
}

Direction unrotate(const Rotation& r, const Direction& d) {
    return {r[0] * d[0] + r[3] * d[1] + r[6] * d[2], r[1] * d[0] + r[4] * d[1] + r[7] * d[2],
            r[2] * d[0] + r[5] * d[1] + r[8] * d[2]};
}

Rotation compose(const Rotation& a, const Rotation& b) {
    Rotation m{};
    for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c)
            for (size_t k = 0; k < 3; ++k) m[r * 3 + c] += a[r * 3 + k] * b[k * 3 + c];
    return m;
}

double angleBetween(const Direction& a, const Direction& b) {
    const double x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    return std::atan2(std::sqrt(x * x + y * y + z * z), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
}

Direction SphereWindow::at(double x, double y) const {
    const double half = std::tan(fov * kDeg / 2);
    const double px = (2 * x - 1) * half, pz = (1 - 2 * y) * half, n = std::sqrt(1 + px * px + pz * pz);
    return rotate(bodyFromWindow, {px / n, 1 / n, pz / n});
}

std::optional<std::array<double, 2>> SphereWindow::pointOf(const Direction& body) const {
    const Direction d = unrotate(bodyFromWindow, body);
    if (d[1] < 0.05) return {};
    const double half = std::tan(fov * kDeg / 2);
    return std::array{(d[0] / d[1] / half + 1) / 2, (1 - d[2] / d[1] / half) / 2};
}

bool drawWindow(const ClipInfo& clip, const FrameSet& frames, const SphereWindow& window, int size,
                std::vector<uint8_t>& rgb) {
    const bool lenses = clip.projection == Projection::DualFisheye && clip.sphere;
    const bool pair = lenses && !clip.sphere->sideBySide;
    Source source[2];
    for (int i = 0; i < (pair ? 2 : 1); ++i) {
        const Picture* p = frames.picture[i].get();
        if (!p || !p->plane(0) || !p->plane(1)) return false;
        source[i] = {{p->plane(0), p->stride(0), p->width(), p->height(), 1, p->tenBit()},
                     {p->plane(1), p->stride(1), p->width() / 2, p->height() / 2, 2, p->tenBit()}};
    }
    // The preview's own colour conversion, which is written for values read from a texture.
    const ViewUniforms colour = makeUniforms(clip, *frames.picture[0], {}, size, size);
    const auto& yuv = colour.yuv;

    // Average enough points for each pixel that fine detail doesn't sparkle.
    const double windowDensity = size / (2 * std::tan(window.fov * kDeg / 2));
    const double sourceDensity = lenses ? clip.sphere->lens[0].focal[0] : source[0].luma.width / (2 * std::numbers::pi);
    const int samples = std::clamp(int(std::lround(sourceDensity / windowDensity)), 1, 4);

    rgb.resize(size_t(size) * size_t(size) * 3);
    const auto rows = [&](int from, int to) {
        for (int py = from; py < to; ++py)
            for (int px = 0; px < size; ++px) {
                float y = 0, u = 0, v = 0;
                for (int s = 0; s < samples * samples; ++s) {
                    const Direction d = window.at((px + (s % samples + 0.5) / samples) / size,
                                                  (py + (s / samples + 0.5) / samples) / size);
                    double x = 0, z = 0;
                    const Source* from_ = &source[0];
                    if (lenses) {
                        // The lens that sees this direction nearer its middle.
                        const auto& l = clip.sphere->lens;
                        const auto facing = [&](int i) {
                            const auto& m = l[size_t(i)].bodyToLens;
                            return m[6] * d[0] + m[7] * d[1] + m[8] * d[2];
                        };
                        const int i = facing(1) > facing(0) ? 1 : 0;
                        std::array<double, 2> at{};
                        double theta = 0;
                        if (!projectToLens(l[size_t(i)], d, at, theta)) continue;
                        x = at[0] + (pair || i == 0 ? 0 : clip.sphere->lensWidth);
                        z = at[1];
                        if (pair) from_ = &source[i];
                    } else {
                        x = (std::atan2(d[0], d[1]) / (2 * std::numbers::pi) + 0.5) * source[0].luma.width;
                        z = std::acos(std::clamp(d[2], -1.0, 1.0)) / std::numbers::pi * source[0].luma.height;
                    }
                    y += from_->luma.smooth(x, z, 0);
                    u += from_->chroma.smooth(x / 2, z / 2, 0);
                    v += from_->chroma.smooth(x / 2, z / 2, 1);
                }
                const float n = 1.0f / float(samples * samples);
                uint8_t* out = &rgb[(size_t(py) * size_t(size) + size_t(px)) * 3];
                for (int c = 0; c < 3; ++c) {
                    const float value = (yuv[c][0] * y + yuv[c][1] * u + yuv[c][2] * v) * n + yuv[c][3];
                    out[c] = uint8_t(std::clamp(value, 0.0f, 1.0f) * 255 + 0.5f);
                }
            }
    };
    const int parts = std::clamp(int(std::thread::hardware_concurrency()), 1, 16);
    std::vector<std::future<void>> work;
    for (int i = 1; i < parts; ++i)
        work.push_back(std::async(std::launch::async, rows, size * i / parts, size * (i + 1) / parts));
    rows(0, size / parts);
    for (auto& w : work) w.get();
    return true;
}

bool drawSmall(const ClipInfo& clip, const FrameSet& frames, const Rotation& bodyFromWindow, double fov, int size,
               std::vector<uint8_t>& rgb) {
    if (clip.projection != Projection::Flat) return drawWindow(clip, frames, {bodyFromWindow, std::clamp(fov, 20.0, 120.0)}, size, rgb);
    const Picture* p = frames.picture[0].get();
    if (!p || !p->plane(0) || !p->plane(1)) return false;
    const ViewUniforms u = makeUniforms(clip, *p, {}, 16, 9);
    const auto read = [&](int plane, int x, int y) {
        const uint8_t* row = p->plane(plane) + ptrdiff_t(y) * p->stride(plane);
        return p->tenBit() ? float(reinterpret_cast<const uint16_t*>(row)[x]) / 65535.0f : float(row[x]) / 255.0f;
    };
    rgb.clear();
    rgb.reserve(size_t(size) * size_t(size) * 3);
    for (int py = 0; py < size; ++py)
        for (int px = 0; px < size; ++px) {
            const int cx = (2 * px + 1) * (p->width() / 2) / (2 * size), cy = (2 * py + 1) * (p->height() / 2) / (2 * size);
            const float luma = (read(0, 2 * cx, 2 * cy) + read(0, 2 * cx + 1, 2 * cy) + read(0, 2 * cx, 2 * cy + 1) +
                                read(0, 2 * cx + 1, 2 * cy + 1)) / 4;
            const float cb = read(1, 2 * cx, cy), cr = read(1, 2 * cx + 1, cy);
            for (const auto& row : u.yuv)
                rgb.push_back(uint8_t(std::clamp(row[0] * luma + row[1] * cb + row[2] * cr + row[3], 0.0f, 1.0f) * 255 + 0.5f));
        }
    return true;
}

}  // namespace e360
