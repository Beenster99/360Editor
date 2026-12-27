#include "app/Player.h"
#include "render/SphereView.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTest>
#include <cmath>
#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

// The synthetic scene's colour in a direction, or an invalid colour close to a grid line.
static QColor expected(double x, double y, double z, double margin) {
    const double lon = std::atan2(x, y) * 180 / M_PI, lat = std::asin(std::clamp(z, -1.0, 1.0)) * 180 / M_PI;
    const auto near30 = [](double v) { return std::abs(std::remainder(v, 30.0)); };
    if (near30(lat) < margin || near30(lon) * std::cos(lat * M_PI / 180) < margin) return {};
    return QColor::fromRgbF(float(0.5 + 0.35 * x), float(0.5 + 0.35 * y), float(0.5 + 0.35 * z));
}

static void checkPicture(QQuickWindow& w, const SphereView& v, const QString& name, double margin = 2.5) {
    const QImage img = w.grabWindow().convertToFormat(QImage::Format_RGB32);
    const auto m = poseMatrix(v.pose());
    const double half = std::tan(v.fov() * M_PI / 360) * 9 / 16;
    int compared = 0, worst = 0;
    QPoint where;
    for (int py = 4; py < img.height(); py += 9)
        for (int px = 4; px < img.width(); px += 9) {
            const double x = (2.0 * (px + 0.5) / img.width() - 1) * half * img.width() / img.height();
            const double z = (1 - 2.0 * (py + 0.5) / img.height()) * half, n = std::sqrt(x * x + 1 + z * z);
            const double c[3] = {x / n, 1 / n, z / n};
            double d[3];
            for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * c[0] + m[i * 3 + 1] * c[1] + m[i * 3 + 2] * c[2];
            const QColor want = expected(d[0], d[1], d[2], margin);
            if (!want.isValid()) continue;
            const QColor got = img.pixelColor(px, py);
            const int off = std::max({std::abs(got.red() - want.red()), std::abs(got.green() - want.green()),
                                      std::abs(got.blue() - want.blue())});
            if (off > worst) { worst = off; where = {px, py}; }
            ++compared;
        }
    std::printf("%s: %d points, worst difference %d of 255 at %d,%d\n", qPrintable(name), compared, worst, where.x(), where.y());
    check(compared > 500 && worst <= 12, name + " does not match the scene");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;

    Player player;
    player.setView(view);
    player.open(QUrl::fromLocalFile(argv[1]));
    check(QTest::qWaitFor([&] { return player.loaded() && view->shown(); }, 20000), "clip opens: " + player.error());
    if (!player.loaded()) return 1;

    struct { const char* name; double yaw, pitch, roll, fov; } views[] = {
        {"front", 0, 0, 0, 90}, {"back", 180, 0, 0, 90}, {"right seam", 90, 0, 0, 90}, {"left seam", -90, 10, 0, 60},
        {"up", 20, 90, 0, 90},  {"down", 0, -90, 0, 90}, {"tilted", 60, 35, 25, 100}};
    for (const auto& s : views) {
        view->setYaw(s.yaw); view->setPitch(s.pitch); view->setRoll(s.roll); view->setFov(s.fov);
        checkPicture(window, *view, s.name);
    }
    // Dragging right turns the camera left, and up/down follows the hand too.
    view->resetView();
    view->drag(100, 50);
    check(view->yaw() < 0 && view->pitch() > 0, "drag direction");

    // Plays to the end in real time, never backwards.
    QElapsedTimer t;
    double last = -1, began = -1;
    bool ordered = true;
    QObject::connect(&player, &Player::positionChanged, [&] {
        ordered &= player.position() >= last;
        last = player.position();
        if (began < 0 && last > 0) began = double(t.elapsed()) / 1000;
    });
    t.start();
    player.play();
    check(QTest::qWaitFor([&] { return !player.playing(); }, 15000), "playback ends");
    const double took = double(t.elapsed()) / 1000;
    std::printf("played 3.0 s in %.2f s, moving after %.2f s, %d stalls, %d shown, %d skipped\n", took, began,
                player.health().stalls, player.health().shown, player.health().skipped);
    check(ordered, "frames in order");
    check(std::abs(player.position() - 89 / 30.0) < 0.01, QString("ends on the last frame, not %1").arg(player.position()));
    // Getting going takes over a second on a busy build server, which says nothing about the speed of playing.
    check(began >= 0 && began < 3, "playing starts");
    check(took > 2.8 && took - began < 3.4, "speed");

    last = -1;
    player.seek(1.0);
    QTest::qWait(500);
    player.step(1);
    QTest::qWait(500);
    check(std::abs(player.position() - 31 / 30.0) < 0.01, QString("one frame on from 1 s is not %1").arg(player.position()));
    for (int i = 0; i < 40; ++i) player.seek(i * 0.07, true);  // a hard drag along the timeline
    player.seek(0.5);
    QTest::qWait(700);
    check(std::abs(player.position() - 0.5) < 0.02, QString("after dragging: %1").arg(player.position()));

    player.setLensSwapped(true);
    check(QTest::qWaitFor([&] { return !player.loading(); }, 10000), "reopens swapped");
    QTest::qWait(400);
    check(std::abs(player.position() - 0.5) < 0.02, "keeps its place after swapping lenses");
    check(player.motion() == "none", "a clip without motion data says so");

    // The motion clip's camera turns and shakes. Held level and facing its first heading, the view must stay put.
    player.open(QUrl::fromLocalFile(argv[2]));
    check(QTest::qWaitFor([&] { return player.motion() == "ready" && !player.loading(); }, 10000), "motion data is read");
    player.setLockDirection(true);
    for (double at : {0.0, 0.5, 1.1, 1.9}) {
        player.seek(at);
        check(QTest::qWaitFor([&] { return view->shown() && std::abs(view->shown()->frames.time - at) < 0.02; }, 10000),
              QString("the picture at %1 s arrives").arg(at));
        checkPicture(window, *view, QString("stabilised at %1 s").arg(at), 5);  // its small pictures blur the lines more
    }
    player.open(QUrl::fromLocalFile("/nonexistent.mp4"));
    t.restart();
    const bool answered = QTest::qWaitFor([&] { return !player.loading(); }, 10000);
    check(answered && !player.loaded() && !player.error().isEmpty(),
          QString("a missing file explains itself: after %1 ms, loaded %2, \"%3\"").arg(t.elapsed()).arg(player.loaded()).arg(player.error()));
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
