// Picture noise: made-up pictures with known noise, seen by a view that rests, turns, or watches things move by. What comes
// out is compared with the same view of the pictures without noise.
#include "export/FrameRenderer.h"
#include "render/Layer.h"

#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <cmath>
#include <cstdio>
#include <random>
#include <thread>

extern "C" {
#include <libavutil/frame.h>
}

using namespace e360;

static int failures = 0;
#define CHECK(ok, ...) do { if (!(ok)) { ++failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

// Hills, a sky and fine patterns, everything moved sideways by `shift` parts of the width.
static std::shared_ptr<const Picture> made(int w, int h, double shift, double noise, unsigned seed) {
    AVFrame* f = av_frame_alloc();
    f->format = AV_PIX_FMT_NV12;
    f->width = w;
    f->height = h;
    f->color_range = AVCOL_RANGE_MPEG;
    f->colorspace = AVCOL_SPC_BT709;
    if (av_frame_get_buffer(f, 0) < 0) std::abort();
    const auto scene = [&](double u, double v, double& red) {
        u -= shift;
        const double edge = 0.45 + 0.05 * std::sin(u * 25.13) + 0.03 * std::sin(u * 81.7);
        red = v < edge ? -0.05 : 0.04 + 0.05 * std::sin(u * 50.3);
        if (v < edge) return 0.7 - 0.3 * v;
        const double tiles = (std::fmod(u * 40 + 80 + 1.5 * std::sin(u * 17), 1) < 0.12 || std::fmod(v * 40, 1) < 0.12) ? -0.12 : 0;
        return 0.35 + tiles + 0.08 * std::sin(u * 460 + 3 * std::sin(u * 31)) * std::sin(v * 260) + 0.1 * std::sin(u * 163 + v * 90);
    };
    const auto rows = [&](int first, int step) {
        double red = 0;
        for (int y = first; y < h; y += step) {
            std::mt19937 dice(seed * 10007u + unsigned(y));
            std::normal_distribution<float> off(0, float(noise * 219));
            for (int x = 0; x < w; ++x) {
                // A lens never draws harder lines than its pixels can show.
                double light = 0;
                for (const double at : {0.0, 0.33, 0.67, 1.0}) light += scene((x + at) / w, (y + at * 0.5 + 0.25) / h, red) / 4;
                f->data[0][y * f->linesize[0] + x] = uint8_t(std::clamp(16.5 + 219 * light + double(off(dice)), 1.0, 254.0));
            }
            if (y % 2) continue;
            uint8_t* colours = f->data[1] + y / 2 * f->linesize[1];
            for (int x = 0; x < w / 2; ++x) {
                scene((x + 0.5) * 2 / w, (y + 1.0) / h, red);
                colours[x * 2] = uint8_t(std::clamp(128.5 - 60 * red + double(off(dice)), 1.0, 254.0));
                colours[x * 2 + 1] = uint8_t(std::clamp(128.5 + 224 * red + double(off(dice)), 1.0, 254.0));
            }
        }
    };
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back(rows, i, 4);
    for (auto& t : threads) t.join();
    return std::make_shared<Picture>(f);
}

struct Drawn {
    int w = 0, h = 0;
    std::vector<uint8_t> v;  // luma, then the two colour planes in turn
};

struct Drawer {
    std::unique_ptr<FrameRenderer> renderer;
    int w, h;
    Drawer(int width, int height, QOffscreenSurface* s) : w(width), h(height) {
        std::string error;
        renderer = FrameRenderer::create(w, h, PixelLayout::Nv12, s, error);
        if (!renderer) std::printf("%s\n", error.c_str()), std::exit(1);
    }
    Drawn operator()(const Layer& layer) {
        QByteArray pixels;
        std::string error;
        CHECK(renderer->draw(layer, nullptr, {}, {}, pixels, error), "%s", error.c_str());
        return {w, h, {pixels.begin(), pixels.end()}};
    }
};

// Decibels below full brightness.
static double likeness(const Drawn& a, const Drawn& b, bool colour = false) {
    double sum = 0;
    size_t n = 0;
    const size_t luma = size_t(a.w) * size_t(a.h);
    for (size_t i = colour ? luma : 0; i < (colour ? a.v.size() : luma); ++i, ++n) sum += std::pow(double(a.v[i]) - b.v[i], 2);
    return 10 * std::log10(219.0 * 219.0 * double(n) / std::max(sum, 1e-9));
}

static void save(const char* name, const Drawn& p) {
    const QString folder = qEnvironmentVariable("E360_NOISE_PICTURES");
    if (!folder.isEmpty()) QImage(p.v.data(), p.w, p.h, p.w, QImage::Format_Grayscale8).save(folder + "/" + name);
}

struct Scene {
    const char* name;
    Projection projection;
    int w, h;
    double noise;
    double turn;  // degrees a picture
    double move;  // pixels of the clip a picture
    double better, colour;  // decibels at least
    double wide = 0;
    Framing framing = {};
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    std::unique_ptr<QOffscreenSurface> surface;
#ifndef Q_OS_WIN
    surface = std::make_unique<QOffscreenSurface>();
    surface->create();
#endif
    Drawer draw(640, 360, surface.get()), clear(640, 360, surface.get()), dirty(640, 360, surface.get());
    for (const Scene& s : {Scene{"rest", Projection::Flat, 640, 360, 0.05, 0, 0, 7, 9},
                           Scene{"passing", Projection::Flat, 640, 360, 0.05, 0, 5.3, 4.5, 8},
                           Scene{"turning", Projection::Equirect, 2048, 1024, 0.05, 1.7, 0, 4.5, 8},
                           Scene{"turning, wide", Projection::Equirect, 2048, 1024, 0.05, 1.7, 0, 3.5, 7, 1},
                           Scene{"turning, framed", Projection::Equirect, 2048, 1024, 0.05, 1.7, 0, 4.5, 8, 0, {40, 25, 1.5}},
                           Scene{"light noise", Projection::Equirect, 2048, 1024, 0.02, 1.7, 0, 2, 5},
                           Scene{"heavy noise", Projection::Equirect, 2048, 1024, 0.1, 1.7, 0, 7, 9}}) {
        auto clip = std::make_shared<ClipInfo>();
        clip->projection = s.projection;
        clip->width = s.w, clip->height = s.h, clip->fps = 30, clip->duration = 10;
        const auto layerAt = [&](int i, double noise) {
            Layer l;
            l.clip = clip;
            l.frames.time = i / 30.0;
            l.frames.picture[0] = made(s.w, s.h, s.move * i / s.w, noise, unsigned(i + 1));
            l.pose = {i * s.turn, i * s.turn / 5, 0, s.wide > 0 ? 130.0 : 90.0, s.wide};
            l.framing = s.framing;
            return l;
        };
        Drawn wanted, noisy, cleaned;
        double first = 0;
        for (int i = 0; i < 12; ++i) {
            Layer l = layerAt(i, s.noise);
            // The setting that goes with this much noise.
            l.effects.noise = std::pow((s.noise - 0.004) / 0.076, 1 / 1.5);
            cleaned = draw(l);
            if (i == 5) {
                const Drawn again = draw(l);
                CHECK(again.v == cleaned.v, "%s: drawing a picture twice changes nothing", s.name);
            }
            if (i != 0 && i != 11) continue;
            l.effects.noise = 0;
            noisy = dirty(l);
            wanted = clear(layerAt(i, 0));
            if (i == 0) first = likeness(cleaned, wanted) - likeness(noisy, wanted);
        }
        save((QByteArray(s.name) + "-noisy.png").constData(), noisy);
        save((QByteArray(s.name) + "-clean.png").constData(), cleaned);
        save((QByteArray(s.name) + "-wanted.png").constData(), wanted);
        const double before = likeness(noisy, wanted), after = likeness(cleaned, wanted), tint = likeness(cleaned, wanted, true) - likeness(noisy, wanted, true);
        std::printf("%-14s noisy %.1f dB, better by %.1f, colour by %.1f, the first picture by %.1f\n", s.name, before, after - before, tint, first);
        CHECK(after - before > s.better && tint > s.colour, "%s is cleaner", s.name);
        // A picture without noise keeps its detail.
        Layer l = layerAt(0, 0);
        l.effects.noise = 0.3;
        CHECK(likeness(draw(l), clear(layerAt(0, 0))) > 33, "%s: detail stays: %f", s.name, likeness(draw(l), clear(layerAt(0, 0))));
    }
    {
        // Another place all at once: nothing of the old one may shine through.
        auto clip = std::make_shared<ClipInfo>();
        clip->projection = Projection::Flat;
        clip->width = 640, clip->height = 360, clip->fps = 30, clip->duration = 10;
        Layer l;
        l.clip = clip;
        l.effects.noise = 0.5;
        for (int i = 0; i < 6; ++i) l.frames.time = i / 30.0, l.frames.picture[0] = made(640, 360, 0, 0.03, unsigned(i)), draw(l);
        l.frames.time = 6 / 30.0;
        l.frames.picture[0] = made(640, 360, 0.43, 0.03, 77);
        const Drawn jumped = draw(l);
        Drawer fresh(640, 360, surface.get());
        const Drawn alone = fresh(l);
        CHECK(likeness(jumped, alone) > 32, "a cut inside a clip: %f", likeness(jumped, alone));
    }
    std::printf(failures ? "%d failures\n" : "noise: all passed\n", failures);
    return failures != 0;
}
