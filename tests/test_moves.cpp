// What moving the view does to the picture: motion blur, on its own, on screen and in an export.
#include "app/Session.h"
#include "export/FrameRenderer.h"
#include "render/Layer.h"

#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>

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

constexpr int kWidth = 640, kHeight = 360;
using Luma = std::vector<double>;  // 0 to 219, rows from the top

static double apart(const Luma& a, const Luma& b) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += std::abs(a[i] - b[i]);
    return sum / double(a.size());
}
// How much neighbours differ, across or down: fine detail.
static double detail(const Luma& a, int step) {
    double sum = 0;
    for (size_t i = 0; i + size_t(step) < a.size(); ++i) sum += std::abs(a[i + size_t(step)] - a[i]);
    return sum / double(a.size());
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;

    // ---- which part of a move counts ----
    {
        CameraTrack track;
        track.insert({0, {0, 0, 0, 90, 0}, Ease::Linear});
        track.insert({1, {90, 0, 0, 90, 0}, Ease::Hold});
        track.insert({2, {-90, 10, 0, 60, 0}, Ease::Linear});
        track.insert({3, {-60, 10, 0, 60, 0}, Ease::Linear});
        const Sweep moving = track.sweep(0.5, 0.49, 0.51), before = track.sweep(1.99, 1.97, 2.01), after = track.sweep(2, 1.98, 2.02);
        CHECK(std::abs(moving.open.yaw - 44.1) < 1e-6 && std::abs(moving.close.yaw - 45.9) < 1e-6, "%f to %f", moving.open.yaw, moving.close.yaw);
        CHECK(before.open == before.close && before.open.yaw == 90, "a jump is a cut, just before it: %f to %f", before.open.yaw, before.close.yaw);
        CHECK(after.open.yaw == -90 && std::abs(after.close.yaw + 89.4) < 1e-6, "and just after it: %f to %f", after.open.yaw, after.close.yaw);

        // The subject goes round quickly, and the keyframes only roll.
        auto path = std::make_shared<SubjectPath>();
        for (int i = 0; i <= 40; ++i) path->points.push_back({i * 0.1, {std::sin(i * 0.1), std::cos(i * 0.1), 0}, 10});
        path->end = 4;
        Follow follow;
        follow.path = path;
        CameraTrack roll;
        roll.insert({0, {}, Ease::Linear});
        roll.insert({4, {0, 0, 80, 90, 0}, Ease::Linear});
        const FollowCamera camera(roll, follow, makeTrail(*path, nullptr, {}), 4);
        const Sweep s = camera.sweep(2, 1.95, 2.05);
        CHECK(std::abs(s.open.yaw - camera.at(2).yaw) < 1e-6 && std::abs(s.close.yaw - s.open.yaw) < 1e-6 && std::abs(s.close.roll - s.open.roll - 2) < 1e-6,
              "a followed subject stays sharp: pan %f, roll %f", s.close.yaw - s.open.yaw, s.close.roll - s.open.roll);
    }

    // ---- the picture ----
    std::string error;
    QOffscreenSurface surface;  // only used with OpenGL
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    surface.setFormat(format);
    surface.create();
    auto renderer = FrameRenderer::create(kWidth, kHeight, PixelLayout::Nv12, &surface, error);
    auto reader = ClipReader::open(argv[1], {}, error);
    if (!renderer || !reader) return std::printf("%s\n", error.c_str()), 1;
    Layer layer;
    layer.clip = std::make_shared<ClipInfo>(reader->info());
    layer.frames = *reader->next();
    layer.join = {false, false};
    const auto draw = [&](const CameraPose& pose, std::optional<Sweep> sweep) {
        layer.pose = pose;
        layer.sweep = sweep;
        QByteArray pixels;
        CHECK(renderer->draw(layer, nullptr, {}, {}, pixels, error), "%s", error.c_str());
        Luma l;
        for (int i = 0; i < kWidth * kHeight; ++i) l.push_back(uint8_t(pixels[i]) - 16.0);
        return l;
    };
    const CameraPose front{10, 5, 0, 90, 0};
    const Luma sharp = draw(front, {});
    CHECK(apart(draw(front, Sweep{front, front}), sharp) == 0, "a view that stands still stays as it was");
    struct { const char* name; Sweep sweep; } moves[] = {
        {"pan", {{4, 5, 0, 90, 0}, {16, 5, 0, 90, 0}}},
        {"roll", {{10, 5, -8, 90, 0}, {10, 5, 8, 90, 0}}},
        {"zoom", {{10, 5, 0, 100, 0}, {10, 5, 0, 80, 0}}},
        {"past half round", {{176, 0, 0, 90, 0.5}, {-176, 0, 0, 90, 0.5}}},
        {"ball", {{10, 5, 0, 240, 2}, {18, 5, 0, 240, 2}}}};
    for (const auto& m : moves) {
        // The same thing done the slow way: many sharp pictures on top of one another.
        Luma sum(size_t(kWidth * kHeight));
        constexpr int kMany = 80;
        for (int i = 0; i < kMany; ++i) {
            const double f = (i + 0.5) / kMany;
            const CameraPose &a = m.sweep.open, &b = m.sweep.close;
            const Luma one = draw({a.yaw + f * std::remainder(b.yaw - a.yaw, 360.0), a.pitch, a.roll + f * (b.roll - a.roll), a.fov + f * (b.fov - a.fov), a.wide}, {});
            for (size_t k = 0; k < sum.size(); ++k) sum[k] += one[k] * std::abs(one[k]) / kMany;
        }
        for (double& v : sum) v = std::copysign(std::sqrt(std::abs(v)), v);
        const Luma blurred = draw(m.sweep.open, m.sweep);
        std::printf("%s: %.2f from many pictures added up\n", m.name, apart(blurred, sum));
        CHECK(apart(blurred, sum) < 1.5, "%s looks wrong", m.name);
    }
    const Luma pan = draw(front, moves[0].sweep);
    std::printf("pan: detail across %.2f, was %.2f; down %.2f, was %.2f\n", detail(pan, 1), detail(sharp, 1), detail(pan, kWidth), detail(sharp, kWidth));
    CHECK(detail(pan, 1) < 0.6 * detail(sharp, 1) && detail(pan, kWidth) > 0.8 * detail(sharp, kWidth), "only along the move");

    // ---- in a project, on screen and in an export ----
    QQuickWindow window;
    window.resize(kWidth, kHeight);
    auto* view = new SphereView(window.contentItem());
    view->setSize({kWidth, kHeight});
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;
    Session session;
    Project& project = session.project;
    session.player.setView(view);
    project.open(QUrl::fromLocalFile(argv[1]));
    CHECK(QTest::qWaitFor([&] { return session.player.loaded() && session.player.settled() && view->shown(); }, 20000), "clip opens");
    CameraTrack track;
    track.insert({0, {0, 0, 0, 90, 0}, Ease::Linear});
    track.insert({1, {120, 0, 0, 90, 0}, Ease::Linear});
    track.insert({2, {120, 0, 0, 90, 0}, Ease::Linear});
    project.setTrack(track);
    const auto go = [&](double t) {
        project.goTo(t);
        CHECK(QTest::qWaitFor([&] { return session.player.settled() && std::abs(session.player.position() - t) < 0.02; }, 5000), "goes to %f", t);
    };
    go(0.5);
    CHECK(!view->sweep(), "no blur unless it is asked for");
    project.setSetting("motionBlur", 0.5);
    const double per = 120 * 0.5 / session.player.fps();
    CHECK(view->sweep() && std::abs(view->sweep()->close.yaw - view->sweep()->open.yaw - per) < 1e-6, "half a frame of the move: %f of %f",
          view->sweep() ? view->sweep()->close.yaw - view->sweep()->open.yaw : 0, per);
    project.setSpeed(0.5, 0.5);
    CHECK(view->sweep() && std::abs(view->sweep()->close.yaw - view->sweep()->open.yaw - per / 2) < 1e-6, "half of that at half speed");
    project.setSpeed(1, 1);
    go(1.5);
    CHECK(view->sweep() && view->sweep()->open == view->sweep()->close, "nothing to blur where the view stands still");
    go(0.5);
    view->setYaw(view->yaw() + 5);  // the person turns it, which makes a keyframe
    CHECK(project.keyCount() == 4 && view->sweep(), "the blur goes along with a changed view");
    project.undo();
    CHECK(project.keyCount() == 3, "undone");
    CHECK(view->sweep() && std::abs(view->sweep()->close.yaw - view->sweep()->open.yaw - per) < 1e-6, "and back");

    QTemporaryDir dir;
    Exporter& exporter = session.exporter;
    bool real = false;
    for (VideoCodec codec : {VideoCodec::H265, VideoCodec::H264}) {
        WriterOptions o;
        o.codec = codec;
        if (!real && VideoWriter::open(std::filesystem::path(dir.path().toStdU16String()) / "probe.mp4", o, error)) real = true, exporter.setCodec(codec);
    }
    if (!real) exporter.setEncoder("mpeg4");
    exporter.setSize(2);
    // Detail across the picture at 0.5 s, where the view moves, and at 1.5 s, where it doesn't.
    const auto measure = [&](const QString& name) {
        bool ended = false, ok = false;
        const auto c = QObject::connect(&exporter, &Exporter::finished, [&](bool success) { ok = success; ended = true; });
        exporter.run(QUrl::fromLocalFile(dir.filePath(name)));
        CHECK(QTest::qWaitFor([&] { return ended; }, 120000) && ok, "%s", qPrintable(exporter.error()));
        QObject::disconnect(c);
        std::pair<double, double> out{};
        auto back = ClipReader::open(std::filesystem::path(dir.filePath(name).toStdU16String()), {}, error);
        while (back) {
            const auto f = back->next();
            if (!f) break;
            const bool first = std::abs(f->time - 0.5) < 0.01, second = std::abs(f->time - 1.5) < 0.01;
            if (!first && !second) continue;
            const Picture& p = *f->picture[0];
            double sum = 0;
            for (int y = 0; y < p.height(); y += 4)
                for (int x = 0; x + 1 < p.width(); ++x) {
                    const uint8_t* row = p.plane(0) + ptrdiff_t(y) * p.stride(0);
                    const auto at = [&](int i) { return p.tenBit() ? (reinterpret_cast<const uint16_t*>(row)[i] >> 6) / 4.0 : double(row[i]); };
                    sum += std::abs(at(x + 1) - at(x));
                }
            (first ? out.first : out.second) = sum / p.width() / p.height() * 4;
        }
        return out;
    };
    const auto blurred = measure("blurred.mp4");
    project.clearSettings("motionBlur");
    CHECK(!view->sweep(), "it can be taken off");
    const auto plain = measure("plain.mp4");
    std::printf("export: detail %.2f while moving, %.2f without blur; %.2f and %.2f standing still\n", blurred.first, plain.first, blurred.second, plain.second);
    CHECK(blurred.first < 0.8 * plain.first && blurred.second > 0.9 * plain.second && plain.second > 0, "the export has it too, and only where the view moves");

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
