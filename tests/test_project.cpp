#include "project/Project.h"

#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}
static void near(double got, double want, double within, const QString& what) {
    check(std::abs(got - want) <= within, QString("%1: %2, not %3").arg(what).arg(got).arg(want));
}

static CameraPose yaw(double v) { CameraPose p; p.yaw = v; return p; }

static void testTrack() {
    CameraTrack t;
    t.still = yaw(12);
    near(t.at(5).yaw, 12, 0, "no keyframes");
    t.insert({3, yaw(30)});
    t.insert({1, yaw(10)});
    t.insert({7, yaw(40)});
    check(t.keys.size() == 3 && t.keys[0].time == 1 && t.keys[2].time == 7, "insert keeps time order");
    near(t.at(0).yaw, 10, 0, "before the first keyframe");
    near(t.at(9).yaw, 40, 0, "after the last keyframe");
    for (const auto& k : t.keys) near(t.at(k.time).yaw, k.pose.yaw, 1e-9, "on a keyframe");
    // Smooth: never backwards or past a keyframe, no jump in speed, still moving at the middle keyframe.
    double last = 10, lastStep = 0, worst = 0;
    for (double s = 1; s <= 7; s += 0.01) {
        const double y = t.at(s).yaw, step = y - last;
        check(step >= -1e-9 && y <= 40 + 1e-9, "smooth overshoots");
        worst = std::max(worst, std::abs(step - lastStep));
        last = y;
        lastStep = step;
    }
    check(worst < 0.01, QString("smooth changes speed suddenly: %1").arg(worst));
    check(t.at(3.01).yaw - t.at(2.99).yaw > 0.05, "smooth stops at a keyframe in the middle of a move");
    t.keys[2].pose.yaw = 10;
    check(std::abs(t.at(3.01).yaw - t.at(2.99).yaw) < 0.01, "smooth stops where the move turns back");

    CameraTrack e;
    e.insert({0, yaw(0), Ease::Linear});
    e.insert({2, yaw(100)});
    near(e.at(0.5).yaw, 25, 1e-9, "linear");
    e.keys[0].ease = Ease::EaseIn;
    near(e.at(0.5).yaw, 6.25, 1e-9, "gentle start");
    e.keys[0].ease = Ease::EaseOut;
    near(e.at(1.5).yaw, 93.75, 1e-9, "gentle stop");
    e.keys[0].ease = Ease::Hold;
    near(e.at(1.99).yaw, 0, 1e-9, "jump holds");
    near(e.at(2).yaw, 100, 1e-9, "jump lands");
    e.keys = {{0, yaw(170), Ease::Linear}, {2, yaw(-170)}};
    near(std::abs(e.at(1).yaw), 180, 1e-9, "goes the short way round");
    check(e.find(0.1, 0.2) == 0 && e.find(1, 0.2) == -1 && e.find(1.9, 0.2) == 1, "find");
}

// The field of view means the same angle whatever the lens look, up to the ball.
static void testZoom() {
    for (double wide : {0.0, 0.3, 0.7, 1.0})
        for (double fov : {40.0, 90.0, 140.0}) {
            const double r = halfHeight({0, 0, 0, fov, wide}) * 16 / 9;
            near(((1 - wide) * std::atan(r) + wide * 2 * std::atan(r / 2)) * 360 / M_PI, fov, 1e-6, "field of view");
        }
    // Every preset can be reached from every other with the view staying inside its limits.
    for (double aspect : {16.0 / 9, 1.0, 9.0 / 16})
        for (int a = 0; a < kPresetCount; ++a)
            for (int b = 0; b < kPresetCount; ++b) {
                CameraTrack t;
                t.insert({0, presetPose(ViewPreset(a), {}, aspect), Ease::Linear});
                t.insert({1, presetPose(ViewPreset(b), {}, aspect)});
                for (double s = 0; s <= 1; s += 0.05) check(t.at(s).fov <= maxFov(t.at(s).wide) + 1e-9, "preset moves stay in range");
            }
}

static void testFile() {
    QTemporaryDir dir;
    QFile clip(dir.filePath("clip.osv"));
    check(clip.open(QIODevice::WriteOnly), "temporary file");
    clip.close();
    ProjectState s;
    s.clip = clip.fileName();
    s.lensSwapped = true;
    s.trimStart = 1.25;
    s.trimEnd = 2.5;
    s.shape = "9:16";
    s.track.still = {1, 2, 3, 80, 0.25};
    for (int i = 0; i < kEaseCount; ++i) s.track.insert({i * 0.1, {i * 30.0 - 60, 5, -3, 200, 1.5}, Ease(i)});
    s.stabilize = {false, false, true, 0.25};
    s.settings["filter"] = true;
    s.settings["strength"] = 0.5;
    QString error;
    const QString file = dir.filePath("edit.360project");
    check(saveProject(file, s, error), "saves: " + error);
    auto back = loadProject(file, error);
    check(back && *back == s, "comes back the same");

    // Both files moved together.
    check(QDir(dir.path()).mkdir("new") && QFile::rename(s.clip, dir.filePath("new/clip.osv")) &&
              QFile::rename(file, dir.filePath("new/edit.360project")), "move");
    back = loadProject(dir.filePath("new/edit.360project"), error);
    check(back && back->clip == dir.filePath("new/clip.osv"), "finds a clip that moved with its project");

    const auto refuses = [&](const QByteArray& text, const char* what) {
        QFile f(dir.filePath("bad.360project"));
        check(f.open(QIODevice::WriteOnly) && f.write(text) == text.size(), "write");
        f.close();
        error.clear();
        check(!loadProject(f.fileName(), error) && !error.isEmpty(), what);
    };
    refuses("{ \"app\": \"360Ed", "refuses a damaged file");
    refuses("{\"app\":\"360Editor\",\"format\":99,\"clip\":{}}", "refuses a newer format");
    check(!saveProject(dir.filePath("nowhere/x.360project"), s, error), "reports a failed save");
}

// Checks a ready-made view against the scene in tools/make_test_osv.py, worked out independently.
static void checkPreset(QQuickWindow& w, const SphereView& v, const QString& name) {
    const QImage img = w.grabWindow().convertToFormat(QImage::Format_RGB32);
    const auto m = poseMatrix(v.pose());
    const double half = halfHeight(v.pose()), eye = v.wide();
    int compared = 0, worst = 0, black = 0;
    for (int py = 4; py < img.height(); py += 5)
        for (int px = 4; px < img.width(); px += 5) {
            const double x = (2.0 * (px + 0.5) / img.width() - 1) * half * img.width() / img.height();
            const double z = (1 - 2.0 * (py + 0.5) / img.height()) * half, r = std::hypot(x, z);
            const QColor got = img.pixelColor(px, py);
            // An eye `eye` radii behind the centre sees angle a at (eye + 1) sin a / (eye + cos a). Find a by search.
            const double edge = eye > 1 ? std::acos(-1 / eye) : eye > 0 ? M_PI : M_PI / 2;
            const auto radius = [&](double a) { return (eye + 1) * std::sin(a) / (eye + std::cos(a)); };
            if (eye > 1 && r > radius(edge)) {
                if (r > radius(edge) * 1.02) { ++black; check(got.lightness() == 0, name + " is black outside the ball"); }
                continue;
            }
            double low = 0, high = edge;
            for (int i = 0; i < 50; ++i) (radius((low + high) / 2) < r ? low : high) = (low + high) / 2;
            if (low > (eye > 1 ? 1.7 : 2.6)) continue;  // too squeezed there to compare single pixels
            const double c[3] = {std::sin(low) * x / r, std::cos(low), std::sin(low) * z / r};
            double d[3];
            for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * c[0] + m[i * 3 + 1] * c[1] + m[i * 3 + 2] * c[2];
            const double lon = std::atan2(d[0], d[1]) * 180 / M_PI, lat = std::asin(std::clamp(d[2], -1.0, 1.0)) * 180 / M_PI;
            // Keep clear of the grid lines.
            if (std::abs(std::remainder(lat, 30)) < 4 || std::abs(std::remainder(lon, 30)) * std::cos(lat * M_PI / 180) < 4) continue;
            const int rgb[3] = {got.red(), got.green(), got.blue()};
            for (int i = 0; i < 3; ++i) worst = std::max(worst, std::abs(rgb[i] - int(std::lround(255 * (0.5 + 0.35 * d[i])))));
            ++compared;
        }
    std::printf("%s: %d points, worst difference %d of 255, %d black\n", qPrintable(name), compared, worst, black);
    check(compared > 500 && worst <= 14, name + " does not match the scene");
    if (eye > 1) check(black > 100, name + " has a surround");
}

static bool settle(Player& p, double at) {
    return QTest::qWaitFor([&] { return std::abs(p.position() - at) < 0.02; }, 5000) && (QTest::qWait(250), true);
}

static void testEditing(const QString& clip) {
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Player player;
    player.setView(view);
    Project project(&player);
    QStringList problems;
    QString missing;
    QObject::connect(&project, &Project::failed, [&](const QString& m) { problems << m; });
    QObject::connect(&project, &Project::clipMissing, [&](const QString& p) { missing = p; });

    project.open(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return player.loaded() && view->shown(); }, 20000), "clip opens");
    if (!player.loaded()) return;
    QTest::qWait(300);
    check(!project.canUndo() && !project.dirty(), "a new project is clean");
    view->drag(50, 0);
    check(project.canUndo() && !project.dirty(), "looking around is undoable but not worth saving");
    project.undo();
    check(view->pose() == CameraPose{} && !project.canUndo(), "undo looking around");

    view->setPose({40, 10, 20, 150, 0.6});
    project.applyPreset(int(ViewPreset::Dewarp));
    check(view->pose() == CameraPose{40, 10, 0, 110, 0}, "dewarp straightens, levels, and keeps looking the same way");
    checkPreset(window, *view, "dewarp");
    project.applyPreset(int(ViewPreset::TinyPlanet));
    checkPreset(window, *view, "tiny planet");
    project.applyPreset(int(ViewPreset::Dewarp));
    check(view->pitch() == 0, "dewarp looks at the horizon after a planet");
    project.applyPreset(int(ViewPreset::CrystalBall));
    checkPreset(window, *view, "crystal ball");
    view->resetView();

    // Keyframes at 0.5 s and 1.5 s; the second is made by turning the view.
    player.seek(0.5);
    check(settle(player, 0.5), "seek");
    project.addKeyframe();
    check(project.keyCount() == 1 && project.currentKey() == 0 && project.dirty(), "add a keyframe");
    player.seek(1.5);
    check(settle(player, 1.5), "seek");
    view->setYaw(30);
    view->setYaw(60);
    check(project.keyCount() == 2 && project.currentKey() == 1, "turning the view makes a keyframe");
    player.seek(1.0);
    check(settle(player, 1.0), "seek");
    near(view->yaw(), 30, 0.01, "halfway");
    check(project.moveKey() == 0, "in the first move");
    project.setEase(int(Ease::EaseIn));
    near(view->yaw(), 15, 0.01, "easing shows at once");
    project.undo();
    near(view->yaw(), 30, 0.01, "undo easing");
    project.undo();
    check(project.keyCount() == 1, "one turn of the view is one undo");
    project.redo();
    check(project.keyCount() == 2 && project.canRedo(), "redo");

    // Export's copy does not change with later edits, and can be used from another thread.
    const CameraFunction camera = project.camera();
    project.moveKeyframe(1, 99);
    near(project.keyTimes()[1].toDouble(), player.duration() - 1 / player.fps(), 1e-6, "keyframes stay inside the clip");
    project.moveKeyframe(1, 0);
    near(project.keyTimes()[1].toDouble(), 0.5 + 1 / player.fps(), 0.001, "keyframes stay in order");
    project.undo();
    near(project.keyTimes()[1].toDouble(), 1.5, 0.001, "one drag of a keyframe is one undo");
    double fromThread = 0;
    std::thread([&] { fromThread = camera(1.0).yaw; }).join();
    near(fromThread, 30, 0.01, "camera for export");

    // The view follows the keyframes in playback, and playback stays inside the trim.
    project.setTrimStart(0.5);
    project.setTrimEnd(1.6);
    player.seek(2.5);
    check(settle(player, 2.5), "seek");
    double first = -1, last = -1, worst = 0;
    const auto watch = QObject::connect(&player, &Player::positionChanged, [&] {
        if (!player.playing()) return;
        if (first < 0) first = player.position();
        last = player.position();
        worst = std::max(worst, std::abs(view->yaw() - camera(last).yaw));
    });
    project.togglePlay();
    check(player.playing() && QTest::qWaitFor([&] { return !player.playing(); }, 8000), "plays to the end of the trim");
    QObject::disconnect(watch);
    near(first, 0.5, 0.05, "playback starts at the trim");
    near(last, 1.6 - 1 / player.fps(), 0.02, "stops at the trim");
    check(worst < 0.01, "view follows the keyframes");
    project.setTrimEnd(0.1);
    near(project.trimEnd(), 0.5 + 1 / player.fps(), 1e-6, "the trim is never empty");
    project.undo();
    QTest::qWait(300);

    project.setShape("9:16");
    project.setShape("4:5");
    check(project.shape() == "9:16", "shape");
    project.setSetting("filter", true);
    player.setLevel(false);
    check(!project.state().stabilize.level, "stabilisation belongs to the project");
    project.undo();
    check(player.level() && project.state().stabilize.level, "undo stabilisation");
    project.redo();
    check(!player.level(), "redo stabilisation");
    player.setLensSwapped(true);
    check(QTest::qWaitFor([&] { return !player.loading(); }, 10000), "swaps");
    check(project.state().lensSwapped, "lens order belongs to the project");

    QTemporaryDir dir;
    const QString file = dir.filePath("edit");
    check(project.saveAs(QUrl::fromLocalFile(file)) && !project.dirty() && project.name() == "edit", "save");
    check(QFile::exists(file + ".360project"), "adds the file ending");
    const ProjectState saved = project.state();
    player.setLevel(true);
    project.removeKeyframe(1);
    project.removeKeyframe(0);
    check(project.keyCount() == 0 && project.dirty(), "remove keyframes");
    project.open(QUrl::fromLocalFile(file + ".360project"));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 10000), "reopens");
    QTest::qWait(500);
    check(project.state() == saved && !project.dirty() && !project.canUndo(), "reopens as saved");
    check(player.lensSwapped() && !player.level(), "lens order and stabilisation come back");
    near(player.position(), 0.5, 0.02, "reopens at the trim");

    // The footage has gone.
    ProjectState lost = saved;
    lost.clip = "/nowhere/clip.osv";
    QString error;
    check(saveProject(dir.filePath("lost.360project"), lost, error), "save");
    project.open(QUrl::fromLocalFile(dir.filePath("lost.360project")));
    check(missing == lost.clip && project.state() == saved, "asks for a missing clip and leaves the project alone");
    project.locateClip(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 10000), "opens the found clip");
    check(project.keyCount() == 2 && project.dirty() && project.save() && !project.dirty(), "keeps the edit");
    project.open(QUrl::fromLocalFile(dir.filePath("none.360project")));
    check(problems.size() == 1, "a missing project explains itself");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    testTrack();
    testZoom();
    testFile();
    testEditing(argv[1]);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
