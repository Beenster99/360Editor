#include "project/Project.h"
#include "project/Recovery.h"

#include <QJsonDocument>
#include <QJsonObject>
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

    // A drawn curve starts out as exactly what the move was.
    for (Ease was : {Ease::Smooth, Ease::Linear, Ease::EaseIn, Ease::EaseOut})
        for (double s = 0; s <= 2; s += 0.1) {
            e.keys[0].ease = was;
            const double before = e.at(s).yaw;
            e.keys[0].ease = Ease::Curve;
            e.keys[0].curve = curveOf(was);
            near(e.at(s).yaw, before, 1e-6, QString("the curve of ease %1 at %2").arg(int(was)).arg(s));
        }
    // Steep in the middle, level at both ends, the same either way round.
    e.keys[0].curve = {0.6, 0, 0.4, 1};
    check(e.at(0.4).yaw < 6 && e.at(1.6).yaw > 94, "gentle at both ends");
    near(e.at(1).yaw, 50, 1e-6, "halfway at half time");
    e.keys[0].curve = {0.35, 1.4, 0.65, 1};
    double furthest = 0;
    for (double s = 0; s <= 2; s += 0.01) furthest = std::max(furthest, e.at(s).yaw);
    check(furthest > 103 && furthest < 125, QString("overshoots a little: %1").arg(furthest));
    near(e.at(2).yaw, 100, 1e-9, "and lands");
    for (MoveCurve c : {MoveCurve{0, 0, 0, 0}, {1, 0, 0, 1}, {1, 1, 1, 1}, {0, 1.5, 1, -0.5}, {1, -0.5, 0, 1.5}})
        for (double s = 0; s <= 1; s += 0.01) check(progress(c, s) >= -0.5 && progress(c, s) <= 1.5, "extreme handles stay finite");
    check(tidy({-1, 9, 2, -9}) == MoveCurve{0, 1.5, 1, -0.5}, "handles stay within limits");
    // Overshooting never leaves what a view can be.
    CameraTrack edge;
    edge.insert({0, {0, 0, 0, 60, 0}, Ease::Curve, {0.3, 1.5, 0.6, 1.5}});
    edge.insert({1, {0, 88, 0, 150, 0}});
    for (double s = 0; s <= 1; s += 0.02) check(edge.at(s).pitch <= 90 && edge.at(s).fov <= maxFov(0), "overshoot stays in range");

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

static std::array<double, 3> direction(double yaw, double pitch) {
    const double y = yaw * M_PI / 180, p = pitch * M_PI / 180;
    return {std::sin(y) * std::cos(p), std::cos(y) * std::cos(p), std::sin(p)};
}
static double apart(const CameraPose& a, const std::array<double, 3>& d) {
    const auto v = direction(a.yaw, a.pitch);
    return std::acos(std::clamp(v[0] * d[0] + v[1] * d[1] + v[2] * d[2], -1.0, 1.0)) * 180 / M_PI;
}

static void testFollow() {
    // A subject that goes from 150 round past 180, unseen from 3 s to 4 s, with a little shake in its outline.
    const auto where = [](double t) { return direction(150 + 10 * t, 5 * t - 10); };
    auto path = std::make_shared<SubjectPath>();
    for (int i = 30; i <= 180; ++i) {
        const double t = i / 30.0;
        if (t > 3 && t < 4) continue;
        path->points.push_back({t, direction(150 + 10 * t + (i % 2 ? 0.5 : -0.5), 5 * t - 10), 8});
    }
    path->end = 6;
    Follow f;
    f.path = path;
    CameraTrack still;
    still.still = {0, 0, 5, 70, 0.2};
    auto trail = makeTrail(*path, nullptr, {});
    const FollowCamera camera(still, f, trail, path->end);
    double worst = 0, jump = 0;
    for (double t = 1; t <= 6; t += 0.01) {
        worst = std::max(worst, apart(camera.at(t), where(t)));
        const auto next = camera.at(t + 0.01);
        jump = std::max(jump, apart(camera.at(t), direction(next.yaw, next.pitch)));
    }
    check(worst < 0.8, QString("follows the subject: %1").arg(worst));
    check(jump < 0.15, QString("follows without shaking: %1").arg(jump));
    near(camera.at(3).fov, 70, 0, "zoom stays the person's");
    near(camera.at(3).roll, 5, 0, "roll stays the person's");
    check(apart(camera.at(0), where(1)) < 0.8 && apart(camera.at(9), where(6)) < 0.8, "waits before and stays after");

    // Framing: what the person sees when they turn the view is what they get back.
    CameraPose turned = camera.at(2);
    turned.yaw += 12;
    turned.pitch -= 9;
    camera.frame(turned, 2, f.pan, f.tilt);
    const FollowCamera framed(still, f, trail, path->end);
    check(apart(framed.at(2), direction(turned.yaw, turned.pitch)) < 1e-6, "framing");
    near(apart(framed.at(5), where(5)), 15, 1, "framing holds as the subject moves");
    f.pan = f.tilt = 0;

    // With keyframes, they rule before and after, and nothing jumps.
    CameraTrack keys;
    keys.insert({0, {-170, 0, 0, 90, 0}, Ease::Smooth});
    keys.insert({9, {20, 30, 0, 50, 0}, Ease::Smooth});
    const FollowCamera mixed(keys, f, trail, path->end);
    check(mixed.at(0) == keys.at(0) && mixed.at(7.5) == keys.at(7.5), "keyframes rule elsewhere");
    check(apart(mixed.at(3), where(3)) < 0.8, "the subject rules in between");
    near(mixed.at(5).fov, keys.at(5).fov, 1e-9, "zoom keyframes work while following");
    jump = 0;
    for (double t = 0; t < 9; t += 0.01) {
        const auto next = mixed.at(t + 0.01);
        jump = std::max(jump, apart(mixed.at(t), direction(next.yaw, next.pitch)));
    }
    check(jump < 2.5, QString("hands over gently: %1").arg(jump));

    // As keyframes: the same moves, few of them, and the person's own kept.
    for (const auto* c : {&camera, &mixed}) {
        const CameraTrack& from = c == &camera ? still : keys;
        const CameraTrack made = keyframesFor(*c, from, 1, 6, 10, 1 / 30.0);
        worst = 0;
        for (double t = 0; t < 9; t += 0.01) {
            const auto a = c->at(t);
            worst = std::max(worst, apart(made.at(t), direction(a.yaw, a.pitch)));
        }
        std::printf("follow as %d keyframes, %.2f degrees off at worst\n", int(made.keys.size()), worst);
        check(worst < 2 && made.keys.size() < 40, "keyframes move the same way");
        if (c == &mixed) check(made.keys.front() == keys.keys.front() && made.keys.back() == keys.keys.back(), "keeps the person's keyframes");
    }

    // Straight overhead, pan turns half round in no time. The view must turn at a speed one can watch,
    // and still have the subject in it.
    auto over = std::make_shared<SubjectPath>();
    for (int i = 0; i <= 180; ++i) {
        const double a = (i - 90) * 1.0;  // from the front horizon, over the top, to the back
        const double c = std::cos(a * M_PI / 180);
        over->points.push_back({i / 30.0, {0.02 * c, -std::sin(a * M_PI / 180), c}, 8});
        auto& d = over->points.back().direction;
        const double n = std::hypot(d[0], d[1], d[2]);
        for (double& v : d) v /= n;
    }
    over->end = 6;
    Follow g;
    g.path = over;
    g.calm = 0;
    const FollowCamera above({}, g, makeTrail(*over, nullptr, {}), 6);
    double spin = 0;
    worst = 0;
    for (int i = 0; i < 600; ++i) {
        const double t = i * 0.01;
        spin = std::max(spin, std::abs(std::remainder(above.at(t + 0.01).yaw - above.at(t).yaw, 360.0)) / 0.01);
        worst = std::max(worst, apart(above.at(t), over->points[size_t(std::min(180.0, std::round(t * 30)))].direction));
    }
    std::printf("overhead: pans at most %.0f degrees a second, subject at most %.1f degrees off\n", spin, worst);
    check(spin < 260 && worst < 25, "a subject passing overhead");

    auto one = std::make_shared<SubjectPath>();
    one->points.push_back({2, direction(40, 10), 5});
    one->end = 2;
    f.path = one;
    check(apart(FollowCamera(still, f, makeTrail(*one, nullptr, {}), 2).at(2), direction(40, 10)) < 1e-6, "a single sighting");
}

static void testFile() {
    QTemporaryDir dir;
    QFile clip(dir.filePath("clip.osv"));
    check(clip.open(QIODevice::WriteOnly), "temporary file");
    clip.close();
    Section s;
    s.clip = clip.fileName();
    s.lensSwapped = true;
    s.trimStart = 1.25;
    s.trimEnd = 2.5;
    s.track.still = {1, 2, 3, 80, 0.25};
    for (int i = 0; i < int(Ease::Curve); ++i) s.track.insert({i * 0.1, {i * 30.0 - 60, 5, -3, 200, 1.5}, Ease(i)});
    s.stabilize = {false, false, true, 0.25};
    s.settings["filter"] = true;
    s.settings["strength"] = 0.5;
    Section untouched;
    untouched.clip = s.clip;
    const auto alone = [&](const Section& x) { return ProjectState{{"9:16", 1440, 25}, {untouched}, {x}}; };
    QString error;
    const QString file = dir.filePath("edit.360project");
    check(saveProject(file, alone(s), error), "saves: " + error);
    auto back = loadProject(file, error);
    check(back && *back == alone(s), "comes back the same");
    QFile written(file);
    check(written.open(QIODevice::ReadOnly) && written.readAll().contains("\"format\": 1"), "older versions can open it");
    written.close();
    // Older versions would lose a drawn curve without a word, so they must not open it.
    Section drawn = s;
    drawn.track.insert({0.9, {}, Ease::Curve, {0.1, 1.25, 0.7, -0.25}});
    check(saveProject(file, alone(drawn), error), "saves a curve: " + error);
    back = loadProject(file, error);
    check(back && *back == alone(drawn), "a curve comes back the same");
    check(written.open(QIODevice::ReadOnly) && written.readAll().contains("\"format\":3"), "marked for this version");
    written.close();
    Section tracked = s;
    auto path = std::make_shared<SubjectPath>();
    path->points = {{0.5, {0, 1, 0}, 8}, {0.533333, {0.6, 0.8, 0}, 9.5}};
    path->end = 0.7;
    tracked.follow = Follow{path, 3, -4.5, 0.75};
    const QString other = dir.filePath("tracked.360project");
    check(saveProject(other, alone(tracked), error), "saves a tracked subject");
    back = loadProject(other, error);
    check(back && *back == alone(tracked) && !(*back == alone(s)), "a tracked subject comes back the same");
    written.setFileName(other);
    check(written.open(QIODevice::ReadOnly) && written.readAll().contains("\"format\":2"), "older versions know they can't open it");
    written.close();

    // Both files moved together.
    check(QDir(dir.path()).mkdir("new") && QFile::rename(s.clip, dir.filePath("new/clip.osv")) &&
              QFile::rename(file, dir.filePath("new/edit.360project")), "move");
    back = loadProject(dir.filePath("new/edit.360project"), error);
    check(back && back->sections[0].clip == dir.filePath("new/clip.osv"), "finds a clip that moved with its project");

    // Settings and the place in it, and a project that has no clips yet.
    ProjectState placed = alone(s);
    placed.place = {false, 0, 1.75};
    check(saveProject(file, placed, error), "saves the place");
    back = loadProject(file, error);
    check(back && back->output == Output{"9:16", 1440, 25} && back->place.time == 1.75, "the settings and the place come back");
    ProjectState empty;
    empty.output = {"1:1", 1080, 50};
    check(saveProject(file, empty, error), "saves an empty project");
    back = loadProject(file, error);
    check(back && *back == empty && back->media.empty(), "an empty project comes back");
    check(QFile::remove(file), "tidy up");

    // Exactly what version 0.2.0 writes.
    QFile old(dir.filePath("old.360project"));
    check(old.open(QIODevice::WriteOnly) && old.write(R"({"app": "360Editor", "format": 1,
        "camera": {"keyframes": [{"ease": "easeIn", "fov": 90, "pitch": 0, "roll": 0, "time": 0.5, "wide": 0, "yaw": 30}],
                   "still": {"fov": 90, "pitch": 0, "roll": 0, "wide": 0, "yaw": 0}},
        "clip": {"path": "D:/elsewhere/clip.osv", "relative": "new/clip.osv"}, "lensSwapped": false, "settings": {},
        "shape": "1:1", "stabilise": {"level": true, "lockDirection": false, "smoothness": 0.75, "steady": true},
        "trim": {"end": 2, "start": 1}})") > 0, "write");
    old.close();
    back = loadProject(old.fileName(), error);
    check(back && back->output == Output{"1:1"} && back->place.time < 0 && back->media.size() == 1 && back->sections.size() == 1, "opens a project from 0.2.0");
    if (back) {
        const Section& x = back->sections[0];
        check(x.clip == dir.filePath("new/clip.osv") && x.trimStart == 1 && x.trimEnd == 2 && x.stabilize.smoothness == 0.75 &&
                  x.track.keys.size() == 1 && x.track.keys[0].pose.yaw == 30 && x.track.keys[0].ease == Ease::EaseIn, "with everything in it");
    }

    // Several clips, with a section of the first used twice.
    {
        const QString second = dir.filePath("new/second.mp4"), third = dir.filePath("new/third.mp4");
        for (const QString& name : {second, third}) {
            QFile f(name);
            check(f.open(QIODevice::WriteOnly), "temporary file");
        }
        ProjectState many;
        many.media = {untouched, untouched, untouched};
        many.media[0].clip = s.clip = tracked.clip = dir.filePath("new/clip.osv");
        many.media[1].clip = second;
        many.media[1].trimStart = 3;
        many.media[2].clip = third;
        many.sections = {tracked, many.media[1], s};
        many.sections[1].entrance = Blend::Wipe;
        many.sections[1].entranceSeconds = 0.6;
        many.sections[1].speed = {0.5, 4};
        many.sections[2].entrance = Blend::Dissolve;
        many.fadeOut = 1.5;
        Title words;
        words.text = QString::fromUtf8("Zo\u00eb \"at\" the lake\n\u6e56");
        words.start = 1.25;
        words.color = QColor("#ffd24a");
        words.align = 1;
        words.back = TitleBack::Box;
        words.y = 0.8;
        many.titles = {words, Title{}};
        Music tune;
        tune.file = dir.filePath("new/tune.mp3");
        tune.start = 0.5;
        tune.from = 2;
        tune.volume = 0.4;
        tune.fadeIn = 1.5;
        many.music = {tune, tune};
        many.music[1].seconds = 3;
        many.sounds = {tune.file, dir.filePath("new/not used.m4a")};
        const QString several = dir.filePath("new/several.360project");
        check(saveProject(several, many, error), "saves several clips");
        back = loadProject(several, error);
        check(back && *back == many, "several clips come back the same");
        {
            // Projects from before there was a list of sound files.
            QFile f(several);
            check(f.open(QIODevice::ReadOnly), "reads it");
            QJsonObject old = QJsonDocument::fromJson(f.readAll()).object();
            old.remove("sounds");
            QFile g(dir.filePath("new/older.360project"));
            check(g.open(QIODevice::WriteOnly) && g.write(QJsonDocument(old).toJson()) > 0, "writes an older one");
            g.close();
            back = loadProject(g.fileName(), error);
            check(back && back->sounds == QStringList{tune.file}, "music of an older project is in the media base, once");
        }
        check(missingClip(many).isEmpty(), "nothing is missing");
        // A single clip needs the newer format only when it uses something of it.
        const QString lone = dir.filePath("new/lone.360project");
        const auto formatOf = [&](const ProjectState& state) {
            check(saveProject(lone, state, error), "saves one clip");
            back = loadProject(lone, error);
            check(back && *back == state, "one clip comes back the same");
            QFile f(lone);
            return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll())["format"].toInt() : 0;
        };
        ProjectState one = alone(s);
        one.media[0].clip = s.clip;
        check(formatOf(one) < 3, "older versions can open a plain clip");
        one.fadeOut = 0.5;
        check(formatOf(one) == 3, "but not one that fades out");
        one.fadeOut = 0;
        one.titles = {words};
        check(formatOf(one) == 3, "or has a title");
        // Two of them moved to another folder: showing where one is finds the other.
        check(QDir(dir.path()).mkdir("moved") && QFile::rename(second, dir.filePath("moved/second.mp4")) &&
                  QFile::rename(third, dir.filePath("moved/third.mp4")), "move");
        back = loadProject(several, error);
        check(back && missingClip(*back) == second, "knows which clip is missing");
        if (back) {
            moveClip(*back, second, dir.filePath("moved/second.mp4"));
            check(missingClip(*back).isEmpty() && back->sections[1].clip == dir.filePath("moved/second.mp4") &&
                      back->media[2].clip == dir.filePath("moved/third.mp4"), "finds clips that moved together");
        }
    }

    const auto refuses = [&](const QByteArray& text, const char* what) {
        QFile f(dir.filePath("bad.360project"));
        check(f.open(QIODevice::WriteOnly) && f.write(text) == text.size(), "write");
        f.close();
        error.clear();
        check(!loadProject(f.fileName(), error) && !error.isEmpty(), what);
    };
    refuses("{ \"app\": \"360Ed", "refuses a damaged file");
    refuses("{\"app\":\"360Editor\",\"format\":99,\"clip\":{}}", "refuses a newer format");
    check(!saveProject(dir.filePath("nowhere/x.360project"), alone(s), error), "reports a failed save");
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

    project.openAsVideo(QUrl::fromLocalFile(clip));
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

    // Following a subject: the same edit seen from the preview, from export and after undo.
    {
        const int steps = project.keyCount();
        const CameraPose before = view->pose();
        auto path = std::make_shared<SubjectPath>();
        for (int i = 0; i <= 60; ++i) path->points.push_back({0.5 + i / 30.0, direction(i, i / 6.0), 10});
        path->end = 2.5;
        project.setPath(path);
        check(project.following() && project.keyCount() == steps, "follows without touching keyframes");
        check(apart(view->pose(), direction(15, 2.5)) < 1, "the view goes to the subject");
        check(view->pose() == project.camera()(player.position()), "export sees what the preview shows");
        view->drag(40, 20);
        check(project.keyCount() == steps && !project.subjectCentred(), "turning the view frames the subject");
        const CameraPose framed = view->pose();
        player.seek(1.2);
        check(settle(player, 1.2), "seek");
        check(view->pose() == project.camera()(player.position()) && view->yaw() > framed.yaw, "the framing follows");
        const double under = project.here().track.at(player.position()).yaw;
        view->setFov(50);
        check(project.keyCount() == steps + 1 && project.currentKey() >= 0, "zooming makes a keyframe");
        near(project.here().track.keys[size_t(project.currentKey())].pose.yaw, under, 1e-6, "which keeps its own direction");
        near(view->fov(), 50, 1e-9, "and zooms");
        check(view->pose() == project.camera()(project.keyTimes()[project.currentKey()].toDouble()), "still following");
        project.applyPreset(int(ViewPreset::TinyPlanet));
        check(view->wide() > 0.5 && view->pitch() > -40, "a ready-made view keeps the subject");
        project.undo();
        project.undo();
        project.resetView();
        check(project.subjectCentred() && project.following(), "reset centres the subject");
        project.followToKeyframes();
        check(!project.following() && project.keyCount() > steps, "into keyframes");
        check(apart(view->pose(), direction(21, 3.5)) < 2, "keyframes show the same view");
        project.undo();
        check(project.following() && project.keyCount() == steps, "in one undo");
        while (project.following() && project.canUndo()) project.undo();
        player.seek(1.0);
        check(settle(player, 1.0), "seek");
        check(project.keyCount() == steps && view->pose() == before, "undo following");
    }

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
    check(!project.here().stabilize.level, "stabilisation belongs to the project");
    project.undo();
    check(player.level() && project.here().stabilize.level, "undo stabilisation");
    project.redo();
    check(!player.level(), "redo stabilisation");
    player.setLensSwapped(true);
    check(QTest::qWaitFor([&] { return !player.loading(); }, 10000), "swaps");
    check(project.here().lensSwapped, "lens order belongs to the project");

    player.seek(1.2);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "goes on");
    QTemporaryDir dir;
    const QString file = dir.filePath("edit");
    check(project.saveAs(QUrl::fromLocalFile(file)) && !project.dirty() && project.name() == "edit", "save");
    check(QFile::exists(file + ".360project"), "adds the file ending");
    const ProjectState saved = project.state();
    const double left = player.position();
    check(left > 1, "saved away from the start");
    player.setLevel(true);
    project.removeKeyframe(1);
    project.removeKeyframe(0);
    check(project.keyCount() == 0 && project.dirty(), "remove keyframes");
    project.open(QUrl::fromLocalFile(file + ".360project"));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 10000), "reopens");
    QTest::qWait(500);
    check(project.state() == saved && !project.dirty() && !project.canUndo(), "reopens as saved");
    check(player.lensSwapped() && !player.level(), "lens order and stabilisation come back");
    near(player.position(), left, 0.02, "reopens where the person was");

    // The footage has gone.
    ProjectState lost = saved;
    lost.media[0].clip = lost.sections[0].clip = "/nowhere/clip.osv";
    QString error;
    check(saveProject(dir.filePath("lost.360project"), lost, error), "save");
    project.open(QUrl::fromLocalFile(dir.filePath("lost.360project")));
    check(missing == lost.sections[0].clip && project.state() == saved, "asks for a missing clip and leaves the project alone");
    project.locateClip(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 10000), "opens the found clip");
    check(project.keyCount() == 2 && project.dirty() && project.save() && !project.dirty(), "keeps the edit");
    project.open(QUrl::fromLocalFile(dir.filePath("none.360project")));
    check(problems.size() == 1, "a missing project explains itself");

    // A new project: empty, with settings that stay when the first clip comes.
    QStringList used;
    QObject::connect(&project, &Project::fileUsed, [&](const QString& f) { used << f; });
    project.create("1:1", 1080, 25);
    check(!player.loaded() && !view->shown() && project.mediaCount() == 0 && project.begun() && !project.hasFile(), "a new project is empty");
    check(project.shape() == "1:1" && project.lines() == 1080 && project.fps() == 25, "with the chosen settings");
    check(project.canSave() && !project.dirty() && !project.canUndo(), "it can be saved, but nothing would be lost");
    project.setOutput("9:16", 1440, 50);
    check(project.lines() == 1440 && project.canUndo(), "settings change together");
    project.undo();
    check(project.shape() == "1:1" && project.lines() == 1080 && project.fps() == 25 && !player.loading() && player.error().isEmpty(), "and undo together");
    project.setOutput("9:16", 7, 50);
    check(project.lines() == 1080, "impossible settings are refused");
    const QString made = dir.filePath("made.360project");
    check(project.saveAs(QUrl::fromLocalFile(made)) && used == QStringList{made}, "an empty project can be saved");
    project.importClips({QUrl::fromLocalFile(clip)});
    check(QTest::qWaitFor([&] { return player.loaded() && view->shown(); }, 20000), "its first clip opens");
    check(project.sectionCount() == 0 && project.previewing() && project.shape() == "1:1" && project.lines() == 1080 && project.fps() == 25, "in the media base only, and the settings stay");
    project.addToTimeline(0);
    check(QTest::qWaitFor([&] { return !player.loading() && !project.previewing(); }, 20000) && project.sectionCount() == 1, "and from there on the timeline");
    check(project.name() == "made" && project.dirty() && project.save() && !project.dirty(), "and it is still the same project");
    project.open(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 20000), "opens a clip by itself");
    check(!project.begun() && !project.hasFile() && project.sectionCount() == 0 && project.shape() == "16:9" && project.lines() == 2160, "which starts afresh");
    // Work that isn't saved, after a run that ended badly. That run is played by copying its files while it goes on.
    {
        const QString kept = dir.filePath("kept"), crashed = dir.filePath("crashed");
        const auto filesIn = [](const QString& folder, const QString& kind) { return QDir(folder).entryList({"*" + kind}, QDir::Files); };
        const auto isKept = [&](bool there) { return QTest::qWaitFor([&] { return filesIn(kept, ".360project").isEmpty() != there; }, 5000); };
        const auto bytes = [](const QString& file) {
            QFile f(file);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto crash = [&] {
            QDir(crashed).removeRecursively();
            check(QDir().mkpath(crashed), "folder");
            for (const char* kind : {".360project", ".from"})
                for (const QString& f : filesIn(kept, kind)) check(QFile::copy(kept + '/' + f, crashed + '/' + f), "copy");
        };
        project.open(QUrl::fromLocalFile(made));
        check(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && player.settled(); }, 20000), "opens");
        const QByteArray own = bytes(made);
        ProjectState work;
        {
            Recovery recovery(&project);
            recovery.start(kept, 50);
            check(recovery.found().isEmpty(), "nothing was left behind");
            QTest::qWait(300);
            check(filesIn(kept, ".360project").isEmpty(), "saved work needs no copy");
            project.setOutput("9:16", 1440, 50);
            check(isKept(true) && project.dirty(), "unsaved work is copied, and still counts as unsaved");
            check(bytes(made) == own, "the person's own file is left alone");
            work = project.state();
            crash();
            Recovery second(&project);
            second.start(kept, 50);
            check(second.found().isEmpty(), "a window that is still open keeps its copy to itself");
            check(project.save() && isKept(false), "saving removes the copy");
            project.setOutput("1:1", 1080, 25);
            check(project.save(), "back as it was");
            project.setShape("16:9");
            check(isKept(true), "copied again");
        }
        check(filesIn(kept, "").isEmpty(), "leaving in the ordinary way removes everything");
        project.create("16:9", 2160, 0);
        {
            Recovery recovery(&project);
            recovery.start(crashed, 50);
            check(recovery.found() == "made" && !recovery.foundWhen().isEmpty(), "finds what was left behind");
        }
        check(filesIn(crashed, ".360project").size() == 1, "it stays until the person decides");
        const QByteArray before = bytes(made);
        {
            Recovery recovery(&project);
            recovery.start(crashed, 50);
            const QString old = filesIn(crashed, ".360project").value(0);
            recovery.open();
            check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 20000), "its clip opens");
            check(project.state() == work && project.file() == made && project.dirty(), "the work is back, unsaved, and belongs to its file");
            check(QTest::qWaitFor([&] { return recovery.found().isEmpty(); }, 5000), "it is no longer offered");
            const QStringList now = filesIn(crashed, ".360project");
            check(now.size() == 1 && now[0] != old, "there is a new copy instead");
            check(bytes(made) == before, "the person's file is still untouched");
            crash();
        }
        // Its clip has gone too, and the person gives up looking for it: other work must not push it out.
        {
            QDir(crashed).removeRecursively();
            check(QDir().mkpath(crashed), "folder");
            ProjectState gone = work;
            gone.media[0].clip = gone.sections[0].clip = "/nowhere/clip.osv";
            check(saveProject(crashed + "/gone.360project", gone, error), "save");
            project.create("16:9", 2160, 0);
            Recovery recovery(&project);
            recovery.start(crashed, 50);
            missing.clear();
            recovery.open();
            check(missing == "/nowhere/clip.osv", "asks for its clip");
            project.setShape("1:1");
            QTest::qWait(300);
            check(QFile::exists(crashed + "/gone.360project") && !recovery.found().isEmpty(), "still there after other work");
            recovery.open();
            project.locateClip(QUrl::fromLocalFile(clip));
            check(!QFile::exists(crashed + "/gone.360project") && recovery.found().isEmpty() && project.dirty(), "opened once its clip is found");
            check(QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 20000), "the found clip opens");
        }
        project.create("16:9", 2160, 0);
        QFile::copy(made, dir.filePath("crashed/lone.360project"));  // never had a file of its own
        Recovery recovery(&project);
        recovery.start(crashed, 50);
        check(recovery.found() == "New project", "work that was never saved is found too");
        recovery.forget();
        check(recovery.found().isEmpty() && filesIn(crashed, ".360project").isEmpty(), "and can be deleted");
    }
    // Leaving while a clip is still being opened.
    project.open(QUrl::fromLocalFile(made));
    project.create("16:9", 2160, 0);
    QTest::qWait(1000);
    check(!player.loaded() && !player.loading() && !view->shown(), "a clip that was on its way stays away");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    testTrack();
    testZoom();
    testFollow();
    testFile();
    testEditing(argv[1]);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
