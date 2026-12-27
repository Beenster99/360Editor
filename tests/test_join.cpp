// The join between the lenses: finds known differences in made-up strips, then renders a clip whose lenses
// disagree the way real ones do (tools/make_test_osv.py --room) and checks that the picture comes together.
// Takes the clip as its last argument.
#include "export/FrameRenderer.h"
#include "render/Layer.h"

#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace e360;

static int failures = 0;
#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            ++failures;                                               \
            std::printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                 \
            std::printf("\n");                                        \
        }                                                             \
    } while (0)

constexpr double kDeg = M_PI / 180, kReach = 7 * kDeg;
constexpr int kW = JoinFinder::kWidth, kH = JoinFinder::kHeight;

// A strip of a scene whose lenses disagree by shift(angle round the join), the rear one 0.8 times as bright.
template <class Shift> static std::vector<uint8_t> strip(Shift shift, bool rowsDown, bool blank = false) {
    std::vector<uint8_t> out(size_t(kW) * 2 * kH * 4, 255);
    for (int lens = 0; lens < 2; ++lens)
        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x) {
                const double round = 2 * M_PI * x / kW, away = ((y + 0.5) / kH * 2 - 1) * kReach;
                const double s = away + (lens == 0 ? 0.5 : -0.5) * shift(round);
                double v = 0.5;
                if (!blank) v += 0.12 * std::sin(s * 60 + 3 * std::sin(round * 5)) + 0.1 * std::sin(s * 131 + round * 9 + 1);
                if (lens == 1) v *= 0.8;
                const size_t row = size_t(rowsDown ? kH - 1 - y : y);
                for (size_t c = 0; c < 3; ++c) out[(row * 2 * kW + size_t(lens * kW + x)) * 4 + c] = uint8_t(v * 255 + 0.5);
            }
    return out;
}

static void checkFinder() {
    const auto real = [](double round) { return (1.6 + 1.2 * std::sin(round)) * kDeg; };
    for (bool rowsDown : {false, true}) {
        JoinFinder finder;
        const auto s = strip(real, rowsDown);
        const auto begin = std::chrono::steady_clock::now();
        const JoinFix fix = finder.update(s.data(), rowsDown, kReach, 0, {});
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        double worst = 0, worstGain = 0;
        for (int i = 0; i < JoinFix::kSteps; ++i) {
            worst = std::max(worst, std::abs(2 * double(fix.step[i][3]) - real(2 * M_PI * i / JoinFix::kSteps)));
            for (int c = 0; c < 3; ++c) worstGain = std::max(worstGain, std::abs(std::exp(2 * double(fix.step[i][c])) * 0.8 - 1));
        }
        std::printf("finder: %.1f ms, off by %.3f degrees and %.1f%% at worst\n", ms, worst / kDeg, worstGain * 100);
        CHECK(worst < 0.12 * kDeg, "shift");
        CHECK(worstGain < 0.02, "brightness");
    }
    // Nothing to see means nothing to move, and small changes in the next picture settle without a jump.
    JoinFinder finder;
    const auto none = [](double) { return 0.0; };
    const JoinFix flat = finder.update(strip(none, false, true).data(), false, kReach, 0, {});
    for (const auto& s : flat.step) CHECK(std::abs(s[3]) < 0.02 * kDeg, "a plain wall moved by %f", double(s[3]) / kDeg);
    finder.update(strip(real, false).data(), false, kReach, 5, {});
    const JoinFix next = finder.update(strip([&](double r) { return real(r) + 0.5 * kDeg; }, false).data(), false, kReach, 5.033, {});
    const double moved = 2 * double(next.step[0][3]) - real(0);
    CHECK(moved > 0.1 * kDeg && moved < 0.4 * kDeg, "moved %f degrees", moved / kDeg);
    const JoinFix off = finder.update(strip(real, false).data(), false, kReach, 5.066, {false, false});
    for (const auto& s : off.step) CHECK(s[0] == 0 && s[3] == 0, "both off must do nothing");
}

struct Error { double shape = 0, light = 0; };

// How far a rendered view is from the scene as seen from between the lenses, within 3 degrees of the join.
// `shape` is the spread once the average brightness is right; `light` is the step from one side to the other.
static Error compare(const QByteArray& nv12, int w, int h, const CameraPose& pose) {
    const auto m = poseMatrix(pose);
    const double half = std::tan(pose.fov * M_PI / 360) * 9 / 16;
    double sum = 0, squares = 0, sumLeft = 0, sumRight = 0;
    int n = 0, left = 0, right = 0;
    for (int py = 0; py < h; py += 3)
        for (int px = 0; px < w; px += 3) {
            const double x = (2 * (px + 0.5) / w - 1) * half * w / h, z = (1 - 2 * (py + 0.5) / h) * half;
            const double r = std::sqrt(x * x + 1 + z * z), c[3] = {x / r, 1 / r, z / r};
            double d[3];
            for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * c[0] + m[i * 3 + 1] * c[1] + m[i * 3 + 2] * c[2];
            const double away = std::asin(d[1]) / kDeg;
            if (std::abs(away) > 3) continue;
            const double wave = std::sin(20 * d[0] + 3) * std::sin(15 * d[1] + 2) * std::sin(17 * d[2] + 1);
            const double v = 0.45 + 0.2 * (0.2126 * d[0] + 0.7152 * d[1] + 0.0722 * d[2]) + 0.2 * wave;
            const double got = double(uint8_t(nv12[qsizetype(py) * w + px])) - 16, ratio = got / (v * 219);
            sum += ratio;
            squares += ratio * ratio;
            ++n;
            if (away > 1.5) { sumLeft += ratio; ++left; }
            if (away < -1.5) { sumRight += ratio; ++right; }
        }
    CHECK(n > 1000 && left > 100 && right > 100, "the join is not in view");
    return {std::sqrt(std::max(0.0, squares * n / (sum * sum) - 1)), std::abs(sumLeft / left - sumRight / right)};
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    checkFinder();

    std::unique_ptr<QOffscreenSurface> surface;
#ifndef Q_OS_WIN
    surface = std::make_unique<QOffscreenSurface>();
    surface->create();
#endif
    std::string error;
    auto reader = ClipReader::open(argv[argc > 5 ? 5 : 1], {}, error);
    CHECK(reader, "%s", error.c_str());
    auto renderer = FrameRenderer::create(1280, 720, PixelLayout::Nv12, surface.get(), error);
    CHECK(renderer, "%s", error.c_str());
    if (!reader || !renderer) return 1;
    const auto frames = reader->next();
    if (!frames) return 1;
    const auto info = std::make_shared<const ClipInfo>(reader->info());
    struct { const char* name; CameraPose pose; } views[] = {
        {"right, close", {90, 0, 0, 60, 0}}, {"up", {0, 90, 0, 60, 0}}, {"left, far", {-90, 0, 0, 60, 0}}, {"down", {0, -90, 0, 60, 0}}};
    for (const auto& v : views) {
        QByteArray before, after;
        CHECK(renderer->draw({info, *frames, v.pose, kNoRotation, {false, false}, {}}, nullptr, {}, {}, before, error), "%s", error.c_str());
        CHECK(renderer->draw({info, *frames, v.pose, kNoRotation, {}, {}}, nullptr, {}, {}, after, error), "%s", error.c_str());
        const Error a = compare(before, 1280, 720, v.pose), b = compare(after, 1280, 720, v.pose);
        std::printf("%-12s error %.1f%% -> %.1f%%, brightness step %.1f%% -> %.1f%%\n", v.name, a.shape * 100, b.shape * 100,
                    a.light * 100, b.light * 100);
        CHECK(b.light < 0.03, "a step in brightness is left");
        CHECK(b.shape < 0.55 * a.shape, "the picture did not come together");
        if (qEnvironmentVariableIsSet("E360_KEEP")) {
            const QString base = qEnvironmentVariable("E360_KEEP") + "/" + QString(v.name).left(4).trimmed();
            for (int i = 0; i < 2; ++i) {
                const QByteArray& data = i ? after : before;
                QImage(reinterpret_cast<const uchar*>(data.constData()), 1280, 720, 1280, QImage::Format_Grayscale8).save(base + (i ? "-after.png" : "-before.png"));
            }
        }
    }
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
