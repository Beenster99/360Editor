// Light copies: that they show the same as the clip at the same moments, that the player uses them, and that exports don't.
#include "app/Session.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <cmath>
#include <cstdio>
#include <numbers>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}
static std::filesystem::path path(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

// Like the program, which never does this on the window's thread: see VideoWriter::open.
template <class F> static void elsewhere(F work) {
    const std::unique_ptr<QThread> thread(QThread::create(work));
    thread->start();
    thread->wait();
}

// How far apart two pictures are, on average, of 255.
static double apart(const QImage& a, const QImage& b) {
    if (a.size() != b.size() || a.isNull()) return 999;
    double sum = 0;
    int n = 0;
    for (int y = 2; y < a.height(); y += 5)
        for (int x = 2; x < a.width(); x += 5, ++n) {
            const QColor p = a.pixelColor(x, y), q = b.pixelColor(x, y);
            sum += (std::abs(p.red() - q.red()) + std::abs(p.green() - q.green()) + std::abs(p.blue() - q.blue())) / 3.0;
        }
    return sum / n;
}

// What the preview draws, here for one moment of a clip or its copy.
static double lumaIn(const ClipInfo& info, const FrameSet& f, int lens, const std::array<double, 3>& d, bool& seen) {
    std::array<double, 2> px;
    double theta;
    seen = projectToLens(info.sphere->lens[size_t(lens)], d, px, theta) && theta < 1.65;
    if (!seen) return 0;
    const bool side = info.sphere->sideBySide;
    const Picture& p = *f.picture[side ? 0 : lens];
    const uint8_t* row = p.plane(0) + ptrdiff_t(px[1]) * p.stride(0);
    const auto x = size_t(px[0]) + size_t(side ? lens * info.sphere->lensWidth : 0);
    return p.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[x] >> 6) : row[x] * 4.0;
}

static void compareFiles(const QString& clip, const QString& copy, bool still) {
    std::string error;
    ReaderOptions light;
    light.lightOf = path(clip);
    const auto a = ClipReader::open(path(clip), {}, error), b = ClipReader::open(path(copy), light, error);
    check(a && b, "both open: " + QString::fromStdString(error));
    if (!a || !b) return;
    const ClipInfo &whole = a->info(), &small = b->info();
    check(small.light && !whole.light && small.width == whole.width && small.height == whole.height / 2, "half the size, side by side");
    check(small.duration == whole.duration && small.fps == whole.fps && small.projection == whole.projection && small.hasAudio == whole.hasAudio, "says the same about itself");
    int n = 0, compared = 0, averaged = 0;
    double latest = 0, worst = 0, sum = 0, at[2];
    std::vector<int16_t> sound[2];
    double began[2] = {-1, -1};
    for (;; ++n) {
        const auto f = a->next(), g = b->next();
        int i = 0;
        for (auto* r : {a.get(), b.get()}) {
            const auto s = r->takeAudio(at[i]);
            if (!s.empty() && began[i] < 0) began[i] = at[i];
            sound[i].insert(sound[i].end(), s.begin(), s.end());
            ++i;
        }
        check(f.has_value() == g.has_value(), QString("as many pictures, up to %1").arg(n));
        if (!f || !g) break;
        latest = std::max(latest, std::abs(f->time - g->time));
        if (n % 30) continue;
        // Each of its pixels is the average of four.
        for (int lens = 0; lens < 2; ++lens) {
            const Picture &p = *f->picture[lens], &q = *g->picture[0];
            const auto value = [](const Picture& of, int x, int y) {
                const uint8_t* row = of.plane(0) + ptrdiff_t(y) * of.stride(0);
                return of.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[x] >> 6) : row[x] * 4.0;
            };
            for (int y = 3; y < q.height(); y += 11)
                for (int x = 3; x < q.width() / 2; x += 11, ++averaged)
                    sum += std::abs(value(q, x + lens * q.width() / 2, y) - (value(p, 2 * x, 2 * y) + value(p, 2 * x + 1, 2 * y) + value(p, 2 * x, 2 * y + 1) + value(p, 2 * x + 1, 2 * y + 1)) / 4);
        }
        for (int lon = -165; lon <= 165; lon += 30)
            for (int lat = -75; lat <= 75; lat += 30)
                for (int lens = 0; lens < 2; ++lens) {
                    const double x = lon * std::numbers::pi / 180, y = lat * std::numbers::pi / 180;
                    const std::array<double, 3> d{std::sin(x) * std::cos(y), std::cos(x) * std::cos(y), std::sin(y)};
                    bool here, there;
                    const double want = lumaIn(whole, *f, lens, d, here), got = lumaIn(small, *g, lens, d, there);
                    check(here == there, "the same directions are in the picture");
                    if (!here) continue;
                    worst = std::max(worst, std::abs(want - got));
                    ++compared;
                }
    }
    std::printf("%d pictures, times within %.6f s, %d points within %.0f of 1023, pixels within %.1f on average\n", n, latest, compared, worst, sum / std::max(1, averaged));
    check(n > 50 && latest < 2e-5 && compared > 150, "every picture, at its own time");
    // Where the camera moves, some points lie on a thin line, which half the size blurs.
    check((!still || worst < 24) && sum / averaged < 10, "with the same brightness in the same place");
    // The same samples in the same place: the copy doesn't compress them. A shift of one would show.
    const auto shift = int64_t(std::llround((began[0] - began[1]) * ClipReader::kAudioRate));
    int64_t off = 0, count = 0;
    for (int64_t i = 4800; i < int64_t(sound[0].size() / 2) - 4800; ++i, ++count) {
        const int64_t j = i + shift;
        if (j < 0 || j >= int64_t(sound[1].size() / 2)) { ++off; continue; }
        off += std::abs(sound[0][size_t(i * 2)] - sound[1][size_t(j * 2)]) > 2;
    }
    check(!whole.hasAudio || (count > 40000 && off == 0), QString("the same sound: %1 of %2 samples differ").arg(off).arg(count));
    for (double t : {1.5, 0.2, 1.93, 0.0, 2.5, 99.0}) {
        check(a->seek(t, true) && b->seek(t, true), QString("goes to %1 s").arg(t));
        const auto f = a->next(), g = b->next();
        check(f && g && std::abs(f->time - g->time) < 2e-5, QString("the same picture for %1 s").arg(t));
    }
    b->seek(1.3, false);
    const auto near = b->next();
    check(near && near->time <= 1.3 && near->time > 0.7, QString("a keyframe close by while dragging: %1").arg(near ? near->time : -1));
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("light-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    QTemporaryDir dir;
    // Copies of the clips, because their times change below.
    const QString still = dir.filePath("still é 日本.osv"), moving = dir.filePath("moving.osv");
    check(QFile::copy(argv[1], still) && QFile::copy(argv[2], moving), "copies the clips");
    QOffscreenSurface surface;
    surface.create();

    // Whichever real encoder this machine has, or the one in every FFmpeg.
    std::string encoder = "mpeg4";
    elsewhere([&] {
        for (VideoCodec codec : {VideoCodec::H265Ten, VideoCodec::H265, VideoCodec::H264}) {
            WriterOptions o;
            std::string error;
            o.codec = codec;
            o.ownTimes = true;
            if (const auto w = VideoWriter::open(path(dir.filePath("probe.mov")), o, error)) {
                encoder.clear();
                break;
            }
        }
    });
    const auto make = [&](const QString& clip, const QString& copy, WorkGate& gate, const std::function<void(double)>& progress) {
        LightCopyResult r;
        elsewhere([&] { r = makeLightCopy(path(clip), path(copy), &surface, gate, progress, encoder); });
        return r;
    };

    // ---- the copies themselves ----
    for (const QString& clip : {still, moving}) {
        WorkGate gate;
        double last = 0;
        const QString copy = dir.filePath(QFileInfo(clip).completeBaseName() + ".mov");
        const auto r = make(clip, copy, gate, [&](double p) { check(p >= last, "progress"); last = p; });
        std::printf("made by %s, %d of its pictures on the card\n", r.encoder.c_str(), int(r.direct));
        check(r.ok && last > 0.9, "makes a light copy: " + QString::fromStdString(r.error));
        if (r.ok) compareFiles(clip, copy, clip == still);
    }
    {
        WorkGate gate;
        gate.stop();
        const auto r = make(still, dir.filePath("stopped.mov"), gate, [](double) {});
        check(!r.ok && r.stopped && QDir(dir.path()).entryList({"stopped*"}).isEmpty(), "stopping leaves nothing behind");
        WorkGate other;
        const auto bad = make(dir.filePath("none.osv"), dir.filePath("bad.mov"), other, [](double) {});
        check(!bad.ok && !bad.error.empty(), "a missing clip explains itself");
        const auto nowhere = make(still, dir.filePath("no folder/copy.mov"), other, [](double) {});
        check(!nowhere.ok && !nowhere.error.empty(), "so does a folder that isn't there");
    }

    // ---- in the program ----
    QQuickWindow window;
    window.resize(640, 360);
    auto* view = new SphereView(window.contentItem());
    view->setSize({640, 360});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    const QString folder = dir.filePath("copies");
    QDir().mkpath(folder);
    QSettings().setValue("lightCopies/folders", QStringList{folder});
    QFile foreign(folder + "/my own.light.mov");
    check(foreign.open(QIODevice::WriteOnly) && foreign.write("mine") == 4, "write");
    foreign.close();
    const auto copies = [&] { return QDir(folder).entryList({"*.light.mov"}, QDir::Files).filter(QRegularExpression("[0-9a-f]{16}")); };

    Session session;
    Player& player = session.player;
    Project& project = session.project;
    LightCopies& light = session.light;
    light.setEncoder(encoder);
    player.setView(view);
    const auto settled = [&](bool small, double at) {
        const bool ok = QTest::qWaitFor([&] {
            return player.settled() && player.usingLight() == small && view->shown() && view->shown()->clip->light == small && std::abs(view->shown()->frames.time - at) < 0.02;
        }, 10000);
        check(ok, QString("shows the %1 at %2, not %3 at %4").arg(small ? "copy" : "original").arg(at).arg(player.usingLight() ? "copy" : "original").arg(player.position()) + QString(", drawn %1 of %2, settled %3").arg(view->shown() ? view->shown()->frames.time : -1).arg(view->shown() && view->shown()->clip->light ? "copy" : "original").arg(player.settled()));
        QTest::qWait(100);  // the correction for the join follows a moment later
        return window.grabWindow();
    };
    project.openAll({QUrl::fromLocalFile(still), QUrl::fromLocalFile(moving)});
    settled(false, 0);
    check(QTest::qWaitFor([&] { return project.media()[1].toMap()["length"].toDouble() > 0; }, 10000), "reads the clips");
    check(light.large() == 0 && light.ready() == 0, "small clips need no copy");
    light.make();
    check(!light.making(), "and get none");
    light.setLarge(1'000'000);
    check(light.large() == 1 && light.megabytesToMake() > 0, "what counts as large");
    light.setLarge(1);
    check(light.large() == 2 && !light.making(), "nothing is made unasked");
    project.goTo(1);
    view->setYaw(60);
    const QImage original = settled(false, 1);

    // Held while something plays.
    light.setBusy(true);
    light.make();
    QTest::qWait(400);
    check(light.making() && light.waiting() && light.left() == 2 && copies().isEmpty(), "waits while the card is busy");
    light.setBusy(false);
    check(QTest::qWaitFor([&] { return !light.making(); }, 60000) && light.ready() == 2 && light.error().isEmpty(), "makes both: " + light.error());
    check(copies().size() == 2 && light.megabytes() > 0 && light.has(still), "they are in the folder");
    const QImage small = settled(true, 1);
    std::printf("copy and original differ by %.2f of 255\n", apart(small, original));
    check(apart(small, original) < 2.5, "the picture changes over to the copy and looks the same");
    check(player.duration() > 2.9 && player.summary().contains("light copy"), "and the window says so");
    check(project.keyCount() == 0 && std::abs(view->yaw() - 60) < 1e-6, "the edit is as it was");

    // Playing runs from one copy into the next.
    project.goTo(2.5);
    settled(true, 2.5);
    project.trimStartHere();
    project.addToTimeline(0);
    project.addToTimeline(1);
    project.backToTimeline();
    settled(true, 2.5);
    int fromCopies = 0, fromOriginals = 0;
    const auto watch = QObject::connect(&player, &Player::presented, [&] { ++(view->shown() && view->shown()->clip->light ? fromCopies : fromOriginals); });
    project.goTo(0);
    player.play();
    check(QTest::qWaitFor([&] { return project.sectionIndex() == 1 && player.position() > 0.4; }, 10000), "plays on into the next section");
    // Stalls are for information: a build server without a graphics card doesn't always keep up.
    std::printf("played %d pictures from copies and %d from originals, %d stalls, %d skipped\n", fromCopies, fromOriginals, player.health().stalls, player.health().skipped);
    check(fromCopies > 10 && fromOriginals == 0, "from copies only");
    light.setUse(false);
    QTest::qWait(200);
    check(player.playing() && player.usingLight(), "a change of mind waits until playing stops");
    player.pause();
    check(QTest::qWaitFor([&] { return !player.usingLight() && player.settled(); }, 10000), "and then holds");
    QObject::disconnect(watch);

    // With the wrong pictures in its copy, the preview is wrong and the export is right.
    const QStringList made = copies();
    const QString ofStill = folder + '/' + made.filter("still").value(0), ofMoving = folder + '/' + made.filter("moving").value(0);
    project.goTo(0.2);
    view->setYaw(60);
    settled(false, 2.7);
    check(QFile::remove(ofStill) && QFile::copy(ofMoving, ofStill), "swaps the copies");
    light.setUse(true);
    QTest::qWait(100);
    project.lookAt(0);
    project.goTo(1);
    check(apart(settled(true, 1), original) > 8, "the preview really shows the copy");
    project.backToTimeline();
    check(QTest::qWaitFor([&] { return session.exporter.ready() && player.settled() && player.usingLight(); }, 10000), "ready to export");
    session.exporter.setCodec(VideoCodec::H264);
    session.exporter.setEncoder("mpeg4");
    session.exporter.setSize(2);
    bool ended = false, ok = false;
    QObject::connect(&session.exporter, &Exporter::finished, [&](bool success) { ended = true; ok = success; });
    const QString out = dir.filePath("out.mp4");
    session.exporter.run(QUrl::fromLocalFile(out));
    check(QTest::qWaitFor([&] { return ended; }, 90000) && ok, "exports: " + session.exporter.error());
    {
        // Straight ahead at 60 degrees to the right, the scene has a colour that is known.
        std::string error;
        const auto back = ClipReader::open(path(out), {}, error);
        const auto f = back ? back->next() : std::nullopt;
        check(f.has_value(), "reads the export: " + QString::fromStdString(error));
        if (f) {
            // A little to the side, off the grid line.
            const Picture& p = *f->picture[0];
            const int x = p.width() / 2 + p.width() / 10, y = p.height() / 2 - p.height() / 10;
            const auto ray = viewRay(view->pose(), 16.0 / 9, 2.0 * x / p.width() - 1, 1 - 2.0 * y / p.height());
            const auto m = poseMatrix(view->pose());
            std::array<double, 3> d{};
            for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * (*ray)[0] + m[i * 3 + 1] * (*ray)[1] + m[i * 3 + 2] * (*ray)[2];
            const double want = 16 + 219 * (0.5 + 0.35 * (0.2126 * d[0] + 0.7152 * d[1] + 0.0722 * d[2]));
            const double got = p.tenBit() ? 0 : p.plane(0)[ptrdiff_t(y) * p.stride(0) + x];
            check(std::abs(got - want) < 6, QString("the export comes from the original: %1, not %2").arg(got).arg(want));
        }
    }

    // ---- things that go wrong ----
    project.lookAt(0);
    project.goTo(1);
    settled(true, 1);
    light.setUse(false);
    QTest::qWait(300);
    QFile broken(ofStill);
    check(broken.open(QIODevice::WriteOnly) && broken.write("nothing") == 7, "write");
    broken.close();
    light.setUse(true);
    project.goTo(1);
    check(QTest::qWaitFor([&] { return player.settled() && player.loaded() && view->shown() && !view->shown()->clip->light && std::abs(view->shown()->frames.time - 1) < 0.02; }, 10000),
          "a damaged copy gives way to the original");
    light.setLarge(1);

    light.deleteAll();
    check(QTest::qWaitFor([&] { return !light.deleting(); }, 15000) && copies().isEmpty() && light.ready() == 0 && light.megabytes() == 0, "deletes the copies: " + light.error());
    check(QFile::exists(foreign.fileName()) && QFile::exists(still) && QFile::exists(moving), "and nothing else");
    check(QTest::qWaitFor([&] { return player.settled() && player.usingOriginal(); }, 10000), "back to the original");

    light.setAutomatic(true);
    check(light.making(), "makes them unasked once told to");
    light.stop();
    check(QTest::qWaitFor([&] { return !light.making(); }, 10000) && light.error().isEmpty(), "stops");
    QTest::qWait(200);
    check(!light.making() && QDir(folder).entryList({"*.part"}).isEmpty(), "stays stopped, and leaves nothing half made");
    light.make();
    check(QTest::qWaitFor([&] { return !light.making(); }, 60000) && light.ready() == 2, "until asked again: " + light.error());

    // A clip that has changed is another clip.
    const QString another = dir.filePath("elsewhere");
    light.setFolder(QUrl::fromLocalFile(another));
    check(light.ready() == 2 && copies().size() == 2, "copies in the old folder stay in use");
    light.setAutomatic(false);
    {
        QFile f(still);
        check(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime), "changes a clip");
    }
    project.openAsVideo(QUrl::fromLocalFile(moving));
    check(QTest::qWaitFor([&] { return player.loaded() && player.usingLight(); }, 10000), "a new project finds the copy at once");
    project.importClips({QUrl::fromLocalFile(still)});
    check(QTest::qWaitFor([&] { return light.large() == 2; }, 10000) && light.ready() == 1, "but not one of an older version of the clip");
    light.make();
    check(QTest::qWaitFor([&] { return !light.making(); }, 60000) && light.ready() == 2 && QDir(another).entryList({"*.light.mov"}).size() == 1, "new ones go to the new folder: " + light.error());

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
