// Taking out a shadow: a made-up ride over sunny ground, with and without the rider's shadow on it. What comes out is compared
// with the ride that has none.
#include "export/FrameRenderer.h"
#include "render/Layer.h"

#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <thread>

extern "C" {
#include <libavutil/frame.h>
}

using namespace e360;
using Vector = std::array<double, 3>;

static int failures = 0;
#define CHECK(ok, ...) do { if (!(ok)) { ++failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

constexpr double kDeg = std::numbers::pi / 180;

struct Moment {
    double travelled = 0;   // metres
    double shadow = 1;      // 0 for none, as under a cloud
    bool dark = false;      // the whole road lies in the shade of trees
    Rotation bodyFromWorld = kNoRotation;
};

static Vector times(const Rotation& m, const Vector& v) {
    Vector d{};
    for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2];
    return d;
}

static double random(int x, int y) {
    unsigned h = unsigned(x) * 374761393u + unsigned(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return double((h ^ (h >> 16)) & 0xffff) / 65535;
}
static double lumps(double x, double y) {
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const double u = x - i, v = y - j, a = u * u * (3 - 2 * u), b = v * v * (3 - 2 * v);
    return (random(i, j) * (1 - a) + random(i + 1, j) * a) * (1 - b) + (random(i, j + 1) * (1 - a) + random(i + 1, j + 1) * a) * b;
}

// A road with a white line along it, 1.5 m under a camera that travels along y. The sun is ahead, so the shadow lies behind.
static std::shared_ptr<const Picture> made(const Moment& m) {
    constexpr int w = 2048, h = 1024;
    AVFrame* f = av_frame_alloc();
    f->format = AV_PIX_FMT_NV12;
    f->width = w, f->height = h;
    f->color_range = AVCOL_RANGE_MPEG;
    f->colorspace = AVCOL_SPC_BT709;
    if (av_frame_get_buffer(f, 0) < 0) std::abort();
    const Rotation worldFromBody = opposite(m.bodyFromWorld);
    const auto colour = [&](double px, double py) -> Vector {
        const double yaw = (px / w - 0.5) * 2 * std::numbers::pi, down = py / h * std::numbers::pi;
        const Vector d = times(worldFromBody, {std::sin(down) * std::sin(yaw), std::sin(down) * std::cos(yaw), std::cos(down)});
        if (d[2] > -0.08) return {0.45, 0.6, 0.85};
        const double x = d[0] * 1.5 / -d[2], y = d[1] * 1.5 / -d[2], along = y + m.travelled;
        const double fine = std::min(1.0, 3 / std::hypot(x, y, 1.5));  // further off it blurs
        double light = 0.3 + 0.22 * (lumps(x * 60, along * 60) - 0.5) * fine + 0.12 * (lumps(x * 9, along * 9) - 0.5) * fine;
        if (std::abs(x - 0.75) < 0.06 && std::fmod(along + 1000, 3.0) < 1.5) light = 0.75;
        // The body of the rider, their head, and the stick; the edge gets softer with distance.
        const double t = std::clamp((-y - 0.7) / 0.8, 0.0, 1.0);
        double off = std::hypot(x, y + 0.7 + 0.8 * t) - 0.24;
        off = std::min(off, std::hypot(x, y + 1.95) - 0.14);
        const double s = std::clamp((x - 0.2) / 0.5, 0.0, 1.0);
        off = std::min(off, std::hypot(x - 0.2 - 0.5 * s, y + 1.4 + 0.5 * s) - 0.02);
        const double hidden = m.shadow * std::clamp(0.5 - off / 0.025, 0.0, 1.0);
        Vector c{light, light * 0.95, light * 0.88};
        const double left[3] = {0.22, 0.25, 0.33};
        for (size_t i = 0; i < 3; ++i) c[i] = std::pow(c[i] * (m.dark ? 0.35 : 1) * (1 - hidden * (1 - left[i])), 1 / 2.2);
        return c;
    };
    std::vector<std::thread> threads;
    for (int part = 0; part < 4; ++part)
        threads.emplace_back([&, part] {
            for (int y = part; y < h; y += 4)
                for (int x = 0; x < w; ++x) {
                    Vector c{};
                    for (const double at : {0.25, 0.75}) {
                        const Vector one = colour(x + at, y + (at < 0.5 ? 0.7 : 0.3));
                        for (size_t i = 0; i < 3; ++i) c[i] += one[i] / 2;
                    }
                    const double luma = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
                    f->data[0][y * f->linesize[0] + x] = uint8_t(16.5 + 219 * luma);
                    if (x % 2 || y % 2) continue;
                    uint8_t* uv = f->data[1] + y / 2 * f->linesize[1] + x;
                    uv[0] = uint8_t(128.5 + 224 * (c[2] - luma) / 1.8556);
                    uv[1] = uint8_t(128.5 + 224 * (c[0] - luma) / 1.5748);
                }
        });
    for (auto& t : threads) t.join();
    return std::make_shared<Picture>(f);
}

struct Drawer {
    std::unique_ptr<FrameRenderer> renderer;
    explicit Drawer(QOffscreenSurface* s) {
        std::string error;
        renderer = FrameRenderer::create(640, 360, PixelLayout::Nv12, s, error);
        if (!renderer) std::printf("%s\n", error.c_str()), std::exit(1);
    }
    std::vector<uint8_t> operator()(const Layer& layer) {
        QByteArray pixels;
        std::string error;
        CHECK(renderer->draw(layer, nullptr, {}, {}, pixels, error), "%s", error.c_str());
        return {pixels.begin(), pixels.end()};
    }
};

// How much two pictures differ, as the mean over the view.
static double apart(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    double sum = 0;
    for (size_t i = 0; i < 640 * 360; ++i) sum += std::abs(double(a[i]) - b[i]);
    return sum / (640 * 360);
}

static void save(const QString& name, const std::vector<uint8_t>& p) {
    const QString folder = qEnvironmentVariable("E360_SHADOW_PICTURES");
    if (!folder.isEmpty()) QImage(p.data(), 640, 360, 640, QImage::Format_Grayscale8).save(folder + "/" + name + ".png");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    std::unique_ptr<QOffscreenSurface> surface;
#ifndef Q_OS_WIN
    surface = std::make_unique<QOffscreenSurface>();
    surface->create();
#endif
    // A camera that turns to the right by 60 degrees a second.
    std::vector<double> when;
    std::vector<Stabilizer::Attitude> attitudes;
    for (int i = 0; i <= 60; ++i) {
        when.push_back(i / 30.0);
        attitudes.push_back({std::cos(-i * kDeg), 0, 0, std::sin(-i * kDeg)});
    }
    const auto turning = Stabilizer::fromAttitudes(when, attitudes);

    // Somebody's box, dragged a little too large.
    std::vector<Vector> outline;
    for (const double x : {-0.4, 0.0, 0.85})
        for (const double y : {-0.35, -1.0, -2.3}) outline.push_back({x, y, -1.5});
    const auto box = boxRound(outline, {-1, 0, 0});
    CHECK(box && box->halfWidth > 0.1 && box->halfHeight > 0.1, "a box round the shadow");
    if (!box) return 1;
    for (const Vector& d : outline) {
        const Vector at = times(opposite(box->axes), d);
        const double n = std::hypot(at[0], at[1], at[2]), px = 2 * at[0] / (n + at[1]), pz = 2 * at[2] / (n + at[1]);
        CHECK(std::abs(px) < box->halfWidth * 1.03 && std::abs(pz) < box->halfHeight * 1.03, "holds all it was drawn round");
    }
    CHECK(!boxRound({{0, 1, 0}, {0, 1, 0}}, {1, 0, 0}) && !boxRound({{0, 1, 0}, {0, -1, 0.1}, {0, 0, 1}}, {1, 0, 0}), "no box round one point, or round everything");
    {
        // Marks a second apart, turned by 40 degrees.
        const ShadowBox later = turned(*box, poseMatrix({40, 0, 0}));
        const std::vector<ShadowMark> marks{{1, *box}, {2, later}};
        CHECK(shadowAt(marks, 1, nullptr, 0).box == *box && shadowAt(marks, 1, nullptr, 5).box == later, "outside the marks the nearest counts");
        const ShadowBox half = shadowAt(marks, 1, nullptr, 1.5).box, want = turned(*box, poseMatrix({20, 0, 0}));
        for (size_t i = 0; i < 9; ++i) CHECK(std::abs(half.axes[i] - want.axes[i]) < 0.05, "half way between them");
        CHECK(!shadowAt({}, 1, nullptr, 1).any() && !shadowAt(marks, 0, nullptr, 1).any(), "nothing to do");
    }

    Drawer draw(surface.get()), plain(surface.get());
    auto clip = std::make_shared<ClipInfo>();
    clip->projection = Projection::Equirect;
    clip->width = 2048, clip->height = 1024, clip->fps = 30, clip->duration = 10;
    struct Ride {
        const char* name;
        double speed;  // metres a second
        const Stabilizer* motion;
        double left;   // of the shadow's difference, at most
    };
    for (const Ride& r : {Ride{"standing", 0, nullptr, 0.12}, Ride{"riding", 12, nullptr, 0.12}, Ride{"turning", 12, turning.get(), 0.12}}) {
        const std::vector<ShadowMark> marks{{0, *box}};
        double with = 0, without = 0;
        int pictures = 0;
        for (int i = 0; i < 12; ++i) {
            const double t = i / 30.0;
            Moment m{r.speed * t, 1, false, bodyFromWorld(r.motion, t)};
            Layer l;
            l.clip = clip;
            l.frames.time = t;
            l.frames.picture[0] = made(m);
            l.pose = {180, -48, 0, 100, 0};
            l.bodyFromView = m.bodyFromWorld;
            const bool look = i == 0 || i == 5 || i == 11;
            std::vector<uint8_t> before;
            if (look) before = plain(l);
            l.shadow = shadowAt(marks, 1, r.motion, t);
            const auto after = draw(l);
            if (!look) continue;
            CHECK(draw(l) == after, "%s: drawing a picture twice changes nothing", r.name);
            m.shadow = 0;
            l.frames.picture[0] = made(m);
            l.shadow = {};
            const auto wanted = plain(l);
            with += apart(before, wanted), without += apart(after, wanted), ++pictures;
            save(QString("%1-%2-before").arg(r.name).arg(i), before);
            save(QString("%1-%2-after").arg(r.name).arg(i), after);
            save(QString("%1-%2-wanted").arg(r.name).arg(i), wanted);
        }
        std::printf("%-9s the shadow changes the picture by %.2f, and by %.2f once it is taken out\n", r.name, with / pictures, without / pictures);
        CHECK(with / pictures > 2 && without < r.left * with, "%s: the shadow goes", r.name);
    }
    {
        // Where there is no shadow in the box, nothing may change; and half a strength leaves about half of it.
        Layer l;
        l.clip = clip;
        l.pose = {180, -48, 0, 100, 0};
        double time = 100;
        const auto change = [&](const Moment& m, double strength) {
            l.frames.time = time += 10;
            l.frames.picture[0] = made(m);
            l.shadow = {};
            const auto before = plain(l);
            l.shadow = {*box, strength};
            return apart(draw(l), before);
        };
        CHECK(change({0, 0}, 1) < 0.1, "sunny ground without a shadow stays");
        CHECK(change({0, 0, true}, 1) < 0.1, "and ground in the shade");
        const double all = change({0, 1}, 1), half = change({0, 1}, 0.5);
        CHECK(half > 0.25 * all && half < 0.65 * all, "half the strength: %.2f of %.2f", half, all);
        // A cloud comes: the correction fades instead of stopping at once.
        double last = change({0, 1}, 1);
        for (int i = 0; i < 40; ++i) {
            time += 1 / 30.0 - 10;
            const double now = change({0, i < 30 ? 1 - i / 30.0 : 0}, 1);
            CHECK(std::abs(now - last) < 0.25 * all, "a sudden change at %d: %.2f after %.2f", i, now, last);
            last = now;
        }
        CHECK(last < 0.3, "under the cloud nothing is left of it: %.2f", last);
    }
    std::printf(failures ? "%d failures\n" : "shadow: all passed\n", failures);
    return failures != 0;
}
