// Several clips on one timeline: cutting, arranging, undo, and playing across the cuts without a pause.
#include "app/Session.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QTemporaryDir>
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
static void near(double got, double want, double within, const QString& what) {
    check(std::abs(got - want) <= within, QString("%1: %2, not %3").arg(what).arg(got).arg(want));
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    const QString still = argv[1], moving = argv[2];  // 3 s and 2 s, 30 frames a second
    QQuickWindow window;
    window.resize(640, 360);
    auto* view = new SphereView(window.contentItem());
    view->setSize({640, 360});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Session session;
    Player& player = session.player;
    Project& project = session.project;
    player.setView(view);
    const auto shown = [&] { return QFileInfo(QString::fromStdU16String(view->shown() ? view->shown()->clip->path.u16string() : u"")).fileName(); };
    const auto settled = [&](const QString& clip, double at) {
        const bool ok = QTest::qWaitFor([&] {
            return !player.loading() && shown() == QFileInfo(clip).fileName() && std::abs(view->shown()->frames.time - at) < 0.02 && std::abs(player.position() - at) < 0.02;
        }, 10000);
        check(ok, QString("shows %1 at %2, not %3 at %4").arg(QFileInfo(clip).fileName()).arg(at).arg(shown()).arg(player.position()));
        return ok;
    };

    // ---- choosing parts of several clips ----
    project.openAll({QUrl::fromLocalFile(still), QUrl::fromLocalFile(moving), QUrl::fromLocalFile(still)});
    if (!settled(still, 0)) return 1;
    check(project.mediaCount() == 2 && project.sectionCount() == 0 && project.previewing(), "two clips to choose from, each once");
    check(QTest::qWaitFor([&] { return project.media()[1].toMap()["picture"].toString().startsWith("data:image/png"); }, 20000), "clips get a picture");
    near(project.media()[0].toMap()["length"].toDouble(), 3, 0.1, "length");
    check(!session.exporter.ready(), "nothing to export yet");
    project.goTo(0.5);
    settled(still, 0.5);
    project.trimStartHere();
    project.goTo(1.5);
    settled(still, 1.5);
    project.trimEndHere();
    project.addToTimeline(0);
    // A second part of the same clip, further on. The old end must not be in the way.
    project.goTo(2);
    settled(still, 2);
    project.trimStartHere();
    near(project.trimEnd(), player.duration(), 1e-6, "marking a later start lets go of the end");
    project.goTo(2.4);
    settled(still, 2.4);
    project.trimEndHere();
    project.lookAt(1);
    settled(moving, 0);
    check(player.is360() && project.previewing() && !project.trimmed(), "each clip has its own marks");
    player.setLevel(false);
    project.addToTimeline(1);
    project.addToTimeline(0);
    check(project.sectionCount() == 3 && project.previewing(), "three sections");
    // 0: still 0.5 to 1.533, 1: moving, all 2 s, 2: still 2 to 2.433
    const double first = 31 / 30.0, second = first + project.media()[1].toMap()["length"].toDouble(), end = second + 13 / 30.0;
    near(project.timelineLength(), end, 0.01, "length of the timeline");
    check(QTest::qWaitFor([&] { return session.exporter.ready(); }, 10000), "ready to export once the motion has been read");
    near(session.exporter.seconds(), end, 0.01, "export knows the length");

    // ---- going about on the timeline ----
    project.backToTimeline();
    settled(still, 0.5);
    check(project.sectionIndex() == 0 && !project.previewing(), "back on the timeline");
    near(project.now(), 0, 0.001, "at its start");
    view->setYaw(40);
    project.goTo(first + 0.5);
    settled(moving, 0.5);
    check(project.sectionIndex() == 1 && !player.level(), "each section has its own settings");
    near(view->yaw(), 0, 1e-6, "and its own view");
    view->setYaw(-70);
    project.goTo(first);
    settled(moving, 0);
    project.step(-1);
    settled(still, 1.5);
    near(view->yaw(), 40, 1e-6, "back one frame, over the cut");
    check(player.level(), "with the settings from before the cut");
    project.step(1);
    settled(moving, 0);
    project.goTo(99);
    settled(still, 2.4);
    check(project.sectionIndex() == 2, "the end");
    for (double t : {0.2, first + 0.3, 0.4, first + 1, second + 0.2, 0.1, first + 0.2}) project.goTo(t, true);  // a quick drag
    project.goTo(first + 0.8);
    settled(moving, 0.8);

    // ---- playing across the cuts ----
    project.goTo(0);
    settled(still, 0.5);
    struct Seen { double now, wall; int section; QString clip; double yaw; bool level; };
    std::vector<Seen> seen;
    QElapsedTimer wall;
    wall.start();
    const auto watch = QObject::connect(&player, &Player::positionChanged, [&] {
        if (player.playing()) seen.push_back({project.now(), double(wall.elapsed()) / 1000, project.sectionIndex(), shown(), view->yaw(), player.level()});
    });
    project.togglePlay();
    check(player.playing() && QTest::qWaitFor([&] { return !player.playing(); }, 15000), "plays to the end");
    QObject::disconnect(watch);
    near(project.now(), end - 1 / 30.0, 0.04, "stops on the last frame");
    double jump = 0, late = 0;
    int sections = 0;
    for (size_t i = 0; i < seen.size(); ++i) {
        const Seen& s = seen[i];
        check(s.clip == QFileInfo(s.section == 1 ? moving : still).fileName() && s.level == (s.section != 1) &&
                  std::abs(s.yaw - (s.section == 0 ? 40 : s.section == 1 ? -70 : 0)) < 1e-6,
              QString("at %1 the picture, view and settings belong together").arg(s.now));
        if (i == 0) continue;
        sections += s.section != seen[i - 1].section;
        jump = std::max(jump, std::abs(s.now - seen[i - 1].now));
        late = std::max(late, s.wall - seen[i - 1].wall);
        check(s.now > seen[i - 1].now, "time runs forward");
    }
    std::printf("%d pictures, longest step %.3f s of video, %.3f s of waiting, %d stalls\n", int(seen.size()), jump, late, player.health().stalls);
    check(sections == 2 && jump < 0.15 && late < 0.25, "plays over both cuts without a pause");
    project.togglePlay();
    check(QTest::qWaitFor([&] { return player.playing() && project.sectionIndex() == 0; }, 5000), "playing again starts at the beginning");
    player.pause();

    // ---- cutting and arranging ----
    project.goTo(first + 1);
    settled(moving, 1);
    project.addKeyframe();
    project.split();
    check(project.sectionCount() == 4 && project.sectionIndex() == 2 && project.keyCount() == 1, "split");
    near(project.now(), first + 1, 0.01, "the playhead stays where it was");
    near(project.timelineLength(), end, 0.01, "splitting changes nothing about the length");
    check(!project.canSplit(), "no second split in the same place");
    project.goTo(first + 0.7);
    settled(moving, 0.7);
    project.togglePlay();
    check(QTest::qWaitFor([&] { return project.sectionIndex() == 2; }, 5000) && player.playing(), "plays straight over a split");
    player.pause();
    QTest::qWait(200);
    project.goTo(first + 1.2);
    settled(moving, 1.2);
    project.moveSection(2, 0);
    check(project.sectionIndex() == 0, "the playhead goes with its section");
    near(project.now(), 0.2, 0.02, "to its new place");
    project.undo();
    check(project.sectionIndex() == 2 && project.sectionCount() == 4, "undo a move");
    project.removeSection(2);
    check(project.sectionCount() == 3 && project.sectionIndex() == 2, "removing goes to the next section");
    settled(still, 2);
    project.undo();
    settled(moving, 1);
    check(project.sectionCount() == 4 && project.sectionIndex() == 2, "undo brings it and the playhead back");
    project.undo();
    check(project.sectionCount() == 3, "undo the split");
    project.goTo(0.5);
    settled(still, 1);
    project.setTrimStart(1.2);
    settled(still, 1.2);
    near(project.now(), 0, 0.01, "trimming keeps the playhead inside");
    near(project.timelineLength(), end - 0.7, 0.01, "and closes the gap");
    project.undo();
    project.removeMedia(0);
    check(project.mediaCount() == 2, "a clip in use can't be removed");

    // ---- saved and opened again ----
    QTemporaryDir dir;
    check(project.saveAs(QUrl::fromLocalFile(dir.filePath("several"))) && !project.dirty(), "saves");
    const ProjectState saved = project.state();
    for (int i = project.sectionCount(); i-- > 0;) project.removeSection(i);
    check(project.sectionCount() == 0 && project.previewing(), "an empty timeline shows a clip");
    project.open(QUrl::fromLocalFile(dir.filePath("several.360project")));
    settled(still, 0.5);
    check(project.state() == saved && !project.dirty() && project.sectionIndex() == 0, "opens as saved");

    // ---- the whole as one video ----
    check(QTest::qWaitFor([&] { return session.exporter.ready(); }, 10000), "ready to export");
    std::string encoder = "mpeg4", error;
    session.exporter.setCodec(VideoCodec::H264);
    session.exporter.setEncoder(encoder);
    session.exporter.setSize(2);
    bool ended = false, ok = false;
    QObject::connect(&session.exporter, &Exporter::finished, [&](bool success) { ended = true; ok = success; });
    session.exporter.run(QUrl::fromLocalFile(dir.filePath("out.mp4")));
    check(QTest::qWaitFor([&] { return ended; }, 90000) && ok && session.exporter.warning().isEmpty(), "exports: " + session.exporter.error() + session.exporter.warning());
    const auto back = ClipReader::open(std::filesystem::path(dir.filePath("out.mp4").toStdU16String()), {}, error);
    check(back != nullptr, QString::fromStdString(error));
    if (back) near(back->info().duration, end, 0.05, "the video is as long as the timeline");

    // ---- things that go wrong ----
    QFile text(dir.filePath("not a clip.mp4"));
    check(text.open(QIODevice::WriteOnly) && text.write("hello") == 5, "write");
    text.close();
    project.importClips({QUrl::fromLocalFile(text.fileName())});
    check(QTest::qWaitFor([&] { return !project.media()[2].toMap()["problem"].toString().isEmpty(); }, 5000), "says what is wrong with a clip");
    project.addToTimeline(2);
    project.lookAt(2);
    check(project.sectionCount() == 3 && !project.previewing(), "and doesn't use it");
    project.removeMedia(2);
    check(project.mediaCount() == 2, "it can be taken away");

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
