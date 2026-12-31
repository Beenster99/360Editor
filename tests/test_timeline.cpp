// Several clips on one timeline: cutting, arranging, undo, and playing across the cuts without a pause.
#include "app/Session.h"

#include "Wav.h"
#include "media/PhotoFile.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>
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
    double end;
    const double first = 31 / 30.0, second = first + project.media()[1].toMap()["length"].toDouble();
    end = second + 13 / 30.0;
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

    // ---- one section turning into another ----
    project.setEntrance(1, int(Blend::Dissolve), 0.6);
    project.setEntrance(2, int(Blend::Dissolve), 9);
    near(project.joint(2).half, 13 / 60.0, 0.01, "a change never takes more than half of a section");
    project.setEntrance(2, int(Blend::Dissolve), 0.3);
    near(project.timelineLength(), end, 0.01, "changes don't move anything");
    // The scene is still, so the picture that belongs to a moment can be told by its time.
    const auto mixed = [&](double now, double other, double strength, const QString& what) {
        check(QTest::qWaitFor([&] { return player.settled(); }, 5000), what + ": arrives");
        const auto& b = view->beside();
        check(b.shown != nullptr, what + ": has both pictures");
        if (b.shown) near(b.shown->frames.time, other, 0.02, what + ": time of the other");
        near(project.now(), now, 0.02, what + ": place");
        const Mix& m = view->mix();
        near(m.ownOnTop ? m.own : m.other, strength, 0.04, what + ": strength of the new one");
    };
    project.goTo(first - 0.15);
    mixed(first - 0.15, 0, 0.25, "before the cut");  // nothing before its first picture, so that one is held
    near(view->beside().pose.yaw, -70, 1e-6, "the other section has its own view");
    check(view->join() == view->beside().join, "and join");
    project.goTo(first + 0.15);
    mixed(first + 0.15, 1.5333 + 0.15, 0.75, "after the cut");
    near(view->beside().pose.yaw, 40, 1e-6, "the one before keeps its view");
    project.goTo(first + 0.25, true);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives while dragging");
    mixed(project.now(), view->beside().shown ? view->beside().shown->frames.time : 0, 0.5 + (project.now() - first) / 0.6, "while dragging");
    project.goTo(first + 0.5);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000) && view->mix().plain() && !view->beside().shown, "nothing beside it further on");
    project.goTo(0);
    settled(still, 0.5);
    int two = 0, wanted = 0;
    double off = 0, wait = 0;
    wall.start();
    const auto both = QObject::connect(&player, &Player::presented, [&] {
        if (!player.playing()) return;
        wait = std::max(wait, double(wall.restart()) / 1000);
        const double t = project.now(), a = t - first, b = t - second;
        if (std::abs(a) > 0.29 && std::abs(b) > 0.14) return;
        if (std::abs(std::abs(a) - 0.3) < 0.02 || std::abs(std::abs(b) - 0.15) < 0.02) return;
        ++wanted;
        const auto& s = view->beside().shown;
        two += s != nullptr;
        if (!s) return;
        // What the other clip shows at this moment, or the end of it that is nearest.
        const double other = std::abs(a) < 0.3 ? (a < 0 ? std::max(0.0, a) : 1.5333 + a) : b < 0 ? 2 + b : std::min(b + 2, 59 / 30.0);
        off = std::max(off, std::abs(s->frames.time - other));
    });
    project.togglePlay();
    check(QTest::qWaitFor([&] { return !player.playing(); }, 15000), "plays to the end");
    QObject::disconnect(both);
    std::printf("changes: %d of %d pictures with both, off by %.3f s at most, %.3f s of waiting, %d stalls\n", two, wanted, off, wait, player.health().stalls);
    check(wanted > 5 && two == wanted && off < 0.04 && wait < 0.6, "both pictures all the way through");
    near(project.now(), end - 1 / 30.0, 0.04, "stops on the last frame");
    project.setFadeOut(0.2);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    near(view->mix().own, 1 / 6.0, 0.05, "fades out");
    project.setEntrance(0, int(Blend::Dissolve), 1);
    near(project.joint(0).half, 0, 0, "the first section has nothing to turn from");
    project.setEntrance(0, int(Blend::Black), 0.4);
    near(project.joint(0).half, 0.4, 1e-6, "but can come out of black");
    project.setAllEntrances(0, 1);
    check(project.joint(1).half == 0 && project.joint(2).half == 0 && project.joint(0).half > 0, "all cuts at once");
    project.undo();
    check(project.joint(2).both(), "undo");
    for (int i = 0; i < 3; ++i) project.setEntrance(i, 0, 1);
    project.setFadeOut(0);

    // ---- titles ----
    project.goTo(first + 0.2);
    settled(moving, 0.2);
    project.addTitle();
    check(project.title() == 0 && project.titles().size() == 1, "adds a title and chooses it");
    project.setTitle(0, {{"text", "Second"}, {"fade", 0}, {"seconds", 0.6}});
    const auto startOfTitle = [&] { return project.titles()[0].toMap()["start"].toDouble(); };
    near(startOfTitle(), first + 0.2, 0.02, "at the playhead");
    check(view->overlays().size() == 1 && view->overlays()[0].strength == 1, "it shows");
    project.goTo(first + 0.1);
    settled(moving, 0.1);
    check(view->overlays().empty(), "not before its time");
    project.moveSection(1, 2);
    near(startOfTitle(), project.timelineLength() - (second - first) + 0.2, 0.05, "it moves with its section");
    project.undo();
    near(startOfTitle(), first + 0.2, 0.02, "and back");
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    project.removeSection(0);
    near(startOfTitle(), 0.2, 0.02, "it moves up when a section before it goes");
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    project.undo();
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    project.addTitle();
    check(project.tracks()[0].toMap()["lanes"].toInt() == 1 || project.titles().size() == 2, "a second one");
    project.setTitle(1, {{"start", first + 0.3}});
    check(project.tracks()[0].toMap()["lanes"].toInt() == 2, "two at once take two rows");
    project.removeTitle(1);
    project.removeTitle(0);
    check(project.titles().empty() && project.title() == -1 && view->overlays().empty(), "removed");
    project.goTo(0);
    settled(still, 0.5);

    // ---- music, and how loud each section is ----
    QTemporaryDir songs;
    const QString song = songs.filePath(QString::fromUtf8("n\u00fcmbers.wav"));
    // Every sample says which millisecond of the file it is.
    writeWav(std::filesystem::path(song.toStdU16String()), 48000 * 5, [](int64_t i) { return int16_t(i / 48); });
    project.importClips({QUrl::fromLocalFile(song), QUrl::fromLocalFile(song)});
    const auto sound = [&] { return project.sounds().value(0).toMap(); };
    check(project.sounds().size() == 1 && project.musics().empty() && project.mediaCount() == 2, "a sound file goes in the media base, once");
    check(QTest::qWaitFor([&] { return !sound()["reading"].toBool(); }, 5000) && sound()["problem"].toString().isEmpty() && !sound()["used"].toBool(), "it is looked at");
    near(sound()["length"].toDouble(), 5, 0.01, "its length in the media base");
    project.lookAt(0);
    project.addMusic({sound()["url"].toUrl()});
    check(!project.previewing() && project.musics().size() == 1 && project.music() == 0, "adding it goes back to the timeline, where it shows");
    check(project.sounds().size() == 1 && sound()["used"].toBool() && sound()["current"].toBool(), "the media base says that it is used");
    settled(still, 0.5);
    const auto piece = [&] { return project.musics()[0].toMap(); };
    check(QTest::qWaitFor([&] { return !piece()["reading"].toBool(); }, 5000) && piece()["problem"].toString().isEmpty(), "it is read");
    near(piece()["whole"].toDouble(), 5, 0.01, "its length");
    near(piece()["seconds"].toDouble(), end, 0.01, "it stops with the video");
    check(project.musicPeaks(0, 0, 5, 10).size() == 10 && project.musicPeaks(0, 0, 5, 10)[9].toDouble() > 0.12, "its loudness can be drawn");
    project.setMusic(0, {{"fadeOut", 0}});
    project.setSetting("muted", true);
    project.soundEverywhere();
    const auto plays = [&](double from, double offset, double volume, const QString& what) {
        project.goTo(from);
        check(QTest::qWaitFor([&] { return player.settled(); }, 5000), what + ": arrives");
        const double began = project.now(), clip = player.position();
        double wrong = 0;
        int compared = 0;
        const auto listen = QObject::connect(&player, &Player::presented, [&] {
            if (!player.playing() || project.now() > end - 0.1) return;
            // Playing time goes on from where the first clip was.
            const auto s = player.audio().peek(clip + project.now() - began + 0.05, 1);
            wrong = std::max(wrong, std::abs(s[0] / volume - (project.now() + 0.05 + offset) * 1000));
            ++compared;
        });
        project.togglePlay();
        QTest::qWaitFor([&] { return !player.playing(); }, 15000);
        QObject::disconnect(listen);
        std::printf("%s: music at most %.1f ms off in %d pictures\n", qPrintable(what), wrong, compared);
        check(compared > 10 && wrong < 3, what);
    };
    plays(0.2, 0, 1, "music across the cuts");
    project.setMusic(0, {{"start", 0.3}, {"from", 1.0}, {"volume", 0.5}});
    plays(second - 0.5, 0.7, 0.5, "music moved, cut and softer");
    project.setMusic(0, {{"seconds", 60}});
    near(piece()["seconds"].toDouble(), 4, 0.01, "no longer than the file");

    // ---- faster and slower ----
    project.setMusic(0, {{"start", 0}, {"from", 0}, {"volume", 1}});
    project.goTo(first + 0.1);
    settled(moving, 0.1);
    project.setSpeed(2, 2);
    near(project.timelineLength(), end - 1, 0.01, "twice as fast takes half as long");
    near(project.now(), first + 0.05, 0.02, "the playhead stays with its picture");
    project.goTo(first + 0.5);
    settled(moving, 1);
    const double usual = end;
    const auto across = [&](double length, const QString& what) {
        end = project.timelineLength();
        near(end, length, 0.01, what + ": length");
        project.setEntrance(2, int(Blend::Dissolve), 0.3);
        plays(0.6, 0, 1, what + ", with music");
        near(project.now(), end - 1 / 30.0, 0.05, what + ": stops at the end");
        project.setEntrance(2, 0, 0.3);
    };
    across(usual - 1, "twice as fast");
    project.goTo(first + 0.1);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    project.setSpeed(0.5, 3);
    across(first + 4 / 3.5 + usual - second, "half to three times");
    // Cutting it in two changes nothing about how it plays.
    project.goTo(first + 0.6);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    const double place = player.position();
    project.split();
    near(project.timelineLength(), end, 1e-6, "a cut leaves the speed as it was");
    near(project.sections()[1].toMap()["speedAtEnd"].toDouble(), project.sections()[2].toMap()["speed"].toDouble(), 1e-9, "goes on at the same speed");
    near(player.position(), place, 1e-6, "in the same place");
    project.undo();
    project.goTo(first + 0.1);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    const double before = player.position();
    project.step(1);
    check(QTest::qWaitFor([&] { return player.settled(); }, 5000), "arrives");
    near(player.position(), before + 1 / 30.0, 0.005, "a step is one picture, however slow it plays");
    project.setSpeed(1, 1);
    end = usual;
    near(project.timelineLength(), end, 0.01, "back to normal");
    std::vector<int32_t> bed(2);
    project.setMusic(0, {{"start", 0}, {"from", 0}, {"volume", 1}, {"seconds", 2}, {"fadeIn", 1}, {"fadeOut", 1}});
    project.soundBed()(24000, bed.data(), 1);
    near(bed[0], 250, 2, "fades in");
    bed = {0, 0};
    project.soundBed()(72000, bed.data(), 1);
    near(bed[1], 750, 2, "fades out");
    project.addMusic({QUrl::fromLocalFile("/nowhere/song.mp3")});
    check(QTest::qWaitFor([&] { return !project.musics()[1].toMap()["problem"].toString().isEmpty(); }, 5000), "says so when a file can't be read");
    check(project.unreadableMusic() == QStringList{"song.mp3"} && project.timelineReady(), "and exports without it");
    project.removeMusic(1);
    project.removeMusic(0);
    check(project.musics().empty() && project.music() == -1 && !project.soundBed(), "removed");
    check(project.sounds().size() == 2 && !sound()["used"].toBool(), "but still in the media base");
    check(!project.sounds()[1].toMap()["problem"].toString().isEmpty(), "which says what can't be read");
    project.addMusic({sound()["url"].toUrl()});
    project.removeSound(song);
    check(project.sounds().size() == 2, "what is used stays");
    project.undo();
    project.removeSound(song);
    project.removeSound("/nowhere/song.mp3");
    check(project.sounds().empty(), "the rest can be taken away");
    project.setSetting("muted", false);
    check(project.volumeOf(project.state().sections[size_t(project.sectionIndex())]) == 1 && project.volumeOf(project.state().sections[0]) == 0, "each section has its own");
    project.soundEverywhere();
    project.goTo(0);
    settled(still, 0.5);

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

    // ---- dragging, and empty space ----
    {
        const ProjectState before = project.state();
        const double whole = project.timelineLength(), one = 31 / 30.0, last = 13 / 30.0, two = whole - one - last;
        const auto empties = [&] { QList<int> out; for (int i = 0; i < project.sectionCount(); ++i) if (project.sections()[i].toMap()["empty"].toBool()) out << i; return out; };
        const auto startOf = [&](int i) { return project.sections()[i].toMap()["start"].toDouble(); };
        const auto idle = [&] { return QTest::qWaitFor([&] { return !player.loading() && player.settled(); }, 10000); };
        const auto undone = [&] { idle(); project.undo(); idle(); check(project.state() == before, "one undo puts it back"); };
        project.goTo(0.2);
        settled(still, 0.7);

        // Past the end, with a gap before it.
        QVariantMap spot = project.dropSpot(0, -1, whole + 2, whole + 1.5, 0.1);
        near(spot["at"].toDouble(), whole + 1.5, 1e-6, "it will land where it is held");
        project.dropSection(0, whole + 2, whole + 1.5, 0.1);
        check(project.sectionCount() == 4 && empties() == QList<int>{2} && project.sectionIndex() == 3, "parked after a gap, and the playhead with it");
        near(project.timelineLength(), whole + 1.5, 1e-6, "as long as the gap makes it");
        check(project.sections()[3].toMap()["number"].toInt() == 3 && project.clipCount() == 3, "a gap has no number");
        const double gap = startOf(2);
        project.goTo(gap + 0.5);
        settled(QString::fromStdU16String(kEmptyClip.u16string()), 0.5);
        check(project.inSpace() && !project.canSplit(), "the playhead can be in the gap");
        QTest::qWait(100);
        const QColor seen = window.grabWindow().pixelColor(320, 180);
        check(seen.red() < 3 && seen.green() < 3 && seen.blue() < 3, "where the picture is black");
        project.setSpeed(2, 2);
        project.setSetting("volume", 0.5);
        project.clearTrim();
        near(project.timelineLength(), whole + 1.5, 1e-6, "a gap has no settings");
        project.goTo(gap - 0.3);
        idle();
        QSet<int> visited;
        double least = 1e9, was = project.now(), jump = 0;
        const auto watching = QObject::connect(&player, &Player::positionChanged, [&] {
            if (!player.playing()) return;
            visited << project.sectionIndex();
            least = std::min(least, project.now() - was);
            jump = std::max(jump, project.now() - was);
            was = project.now();
        });
        project.togglePlay();
        check(QTest::qWaitFor([&] { return !player.playing(); }, 15000), "plays to the end");
        QObject::disconnect(watching);
        near(project.now(), whole + 1.5 - 1 / 30.0, 0.04, "through the gap to the last frame");
        check(visited.contains(1) && visited.contains(2) && visited.contains(3) && least > -0.01 && jump < 0.4, "without a hole");
        check(!session.exporter.missing().size() && session.exporter.ready(), "it can be exported");
        near(session.exporter.emptyAt(), gap, 1e-6, "the export knows of the gap");

        // The export is as long, and black in the gap.
        QTemporaryDir made;
        const QString file = made.filePath("gap.mp4");
        bool done = false, fine = false;
        const auto ending = QObject::connect(&session.exporter, &Exporter::finished, [&](bool ok) { done = true; fine = ok; });
        session.exporter.setCodec(VideoCodec::H264);
        session.exporter.setEncoder("mpeg4");
        session.exporter.setSize(2);
        session.exporter.run(QUrl::fromLocalFile(file));
        check(QTest::qWaitFor([&] { return done; }, 60000) && fine, "exports");
        QObject::disconnect(ending);
        std::string error;
        ReaderOptions options;
        options.hardware = false;
        if (const auto reader = ClipReader::open(std::filesystem::path(file.toStdU16String()), options, error)) {
            near(reader->info().duration, whole + 1.5, 0.1, "length of the export");
            const auto light = [&](double t) {
                const auto frames = reader->seek(t, true) ? reader->next() : std::nullopt;
                if (!frames) return -1.0;
                const Picture& p = *frames->picture[0];
                double sum = 0;
                for (int y = 0; y < p.height(); y += 8) for (int x = 0; x < p.width(); x += 8) sum += p.plane(0)[y * p.stride(0) + x];
                return sum / ((p.height() + 7) / 8 * ((p.width() + 7) / 8));
            };
            check(light(gap + 0.7) < 20 && light(gap + 0.7) >= 0, "black in the gap");
            check(light(gap - 0.2) > 30 && light(gap + 1.7) > 30, "and not on either side");
        } else {
            check(false, "the export can be read");
        }

        // Saved and opened, the gap is still there.
        QTemporaryDir place;
        QString trouble;
        const QString project4 = place.filePath("gap.360project");
        check(saveProject(project4, project.state(), trouble), "saves");
        const auto again = loadProject(project4, trouble);
        check(again && again->sections.size() == 4 && isEmpty(again->sections[2]) && again->sections[2] == project.state().sections[2], "a gap is saved");
        QFile json(project4);
        check(json.open(QIODevice::ReadOnly) && json.readAll().contains("\"format\":4"), "in a format that older versions know they can't read");
        json.close();
        ProjectState pushed = project.state();
        pushed.sections[1].entrance = Blend::PushUp;
        const bool kept = saveProject(project4, pushed, trouble);
        const auto back = loadProject(project4, trouble);
        check(kept && back && back->sections[1].entrance == Blend::PushUp && json.open(QIODevice::ReadOnly) && json.readAll().contains("\"format\":5"), "and so are the later transitions, in a newer one");
        check(back && back->tracks == pushed.tracks, "without changing the tracks");

        // Closer to its neighbour than the snap, there is no gap.
        project.dropSection(3, gap + 0.2, gap + 0.06, 0.1);
        check(empties().isEmpty() && project.sectionCount() == 3, "dragged back, the gap closes");
        project.undo();
        idle();
        // Something that fits in the gap leaves the rest where it is. Something longer pushes it along.
        project.dropSection(1, gap + 0.5, gap + 0.4, 0.1);
        check(empties() == QList<int>{1, 3} && project.sectionCount() == 5, "a gap on both sides");
        near(startOf(4), gap + 1.5, 1e-6, "what follows stays");
        project.undo();
        idle();
        project.dropMedia(1, gap + 0.5, gap + 0.5, 0.1);
        check(empties() == QList<int>{2}, "the space after it is used up");
        near(startOf(4), gap + 0.5 + two, 1e-6, "a longer one pushes the rest along");
        project.undo();
        idle();
        // Two gaps that meet become one, and one at the end is nothing.
        project.dropSection(1, whole + 5, whole + 4.5, 0.1);
        check(empties() == QList<int>{1, 3}, "two gaps");
        project.goTo(startOf(3) + 0.3);
        idle();
        project.removeSection(2);
        idle();
        check(empties() == QList<int>{1} && project.sectionCount() == 3 && project.sectionIndex() == 1, "become one, with the playhead in it");
        project.removeSection(2);
        idle();
        check(empties().isEmpty() && project.sectionCount() == 1 && project.sectionIndex() == 0, "nothing is left after the last clip");
        project.undo();
        idle();
        project.removeSection(0);
        idle();
        project.removeSection(1);
        idle();
        check(project.sectionCount() == 0 && project.previewing() && player.loaded(), "a gap alone is an empty timeline");
        for (int i = 0; i < 20 && !(project.state() == before); ++i) { project.undo(); idle(); }
        check(project.state() == before, "all undone");

        // From the list of clips to anywhere: before or after the one it is dropped on.
        project.goTo(one + 0.3);
        settled(moving, 0.3);
        const double added = project.media()[0].toMap()["length"].toDouble();
        check(added > 0, "known");
        check(project.dropMedia(0, one + 0.2, one + 0.2, 0.1) == 1 && project.sectionCount() == 4 && empties().isEmpty(), "goes before the clip it is dropped on");
        check(project.sectionIndex() == 2 && std::abs(player.position() - 0.3) < 0.02, "the playhead stays with its picture");
        check(startOf(2) > one + 0.3, "which has moved along");
        undone();
        check(project.dropMedia(0, one + two - 0.2, one + two - 0.2, 0.1) == 2, "or after it");
        undone();
        check(project.dropMedia(0, whole + 3, whole + 3, 0.1) == 4 && empties() == QList<int>{3}, "or past the end");
        near(startOf(4), whole + 3, 1e-6, "right there");
        undone();
        // Changing the order by dragging, with nothing left behind.
        project.dropSection(2, one + 0.1, one, 0.1);
        check(project.sectionCount() == 3 && empties().isEmpty() && std::abs(startOf(2) - one - last) < 1e-6, "dragged to another place");
        undone();
        check(project.dropSpot(1, -1, one + 0.5, one + 0.3, 0.1)["stays"].toBool() && project.dropSpot(1, -1, 0.9, 0.5, 0.1)["stays"].toBool(), "a short drag changes nothing");
        project.dropSection(1, one + 0.5, one + 0.3, 0.1);
        check(project.state() == before, "and does nothing");
        project.goTo(0);
        settled(still, 0.5);
    }

    // ---- saved and opened again ----
    project.setEntrance(1, int(Blend::Dissolve), 0.4);
    project.setEntrance(2, int(Blend::Wipe), 0.3);
    project.setFadeOut(0.2);
    QTemporaryDir dir;
    QString trouble;
    project.goTo(project.sections()[1].toMap()["start"].toDouble() + 0.7);
    check(QTest::qWaitFor([&] { return project.sectionIndex() == 1 && player.settled(); }, 10000), "goes to the second section");
    const double left = player.position();
    const QString leftIn = project.here().clip;
    check(project.saveAs(QUrl::fromLocalFile(dir.filePath("several"))) && !project.dirty(), "saves");
    const ProjectState saved = project.state();
    for (int i = project.sectionCount(); i-- > 0;) project.removeSection(i);
    check(project.sectionCount() == 0 && project.previewing(), "an empty timeline shows a clip");
    project.open(QUrl::fromLocalFile(dir.filePath("several.360project")));
    settled(leftIn, left);
    check(project.state() == saved && !project.dirty() && project.sectionIndex() == 1, "opens as saved, in the same place");

    // ---- the same edit in other shapes ----
    {
        const ProjectState before = project.state();
        Player& p = player;
        project.goTo(0);
        check(QTest::qWaitFor([&] { return project.sectionIndex() == 0 && p.settled(); }, 10000), "at the first section");
        QTest::qWait(100);
        const CameraPose pose = view->pose();
        const auto middle = [&] { return view->directionAt(view->width() / 2, view->height() / 2).value(); };
        const auto was = middle();
        project.setShape("9:16");
        project.setSetting("frame.9:16.pan", 40);
        project.setSetting("frame.9:16.zoom", 2);
        const auto now = middle();
        near(std::acos(was[0] * now[0] + was[1] * now[1] + was[2] * now[2]) * 180 / M_PI, 40, 0.01, "the view of this shape turns");
        check(view->pose() == pose, "but the camera of the edit doesn't");
        project.settingsEverywhere("frame.9:16.");
        check(framingOf(project.state().sections[1].settings, "9:16") == Framing{40, 0, 2}, "every section gets it");
        project.setShape("16:9");
        check(middle() == was, "the other shape is as it was");
        // A title near the edge, that is wider in a tall picture.
        project.addTitle();
        project.setTitle(0, {{"text", "A long title"}, {"x", 0.85}, {"y", 0.5}});
        Title t = project.state().titles[0];
        const QRectF wide = titleBox(t, 16.0 / 9), tall = titleBox(t, 9.0 / 16);
        check(wide.right() <= 1 && tall.right() > 1, QString("the test needs one that runs over: %1 %2").arg(wide.right()).arg(tall.right()));
        const auto boxIn = [&](const QString& shape, QSize size) {
            const auto all = session.overlays(shape)(t.start + t.seconds / 2, size);
            check(all.size() == 1, "one title");
            return all.empty() ? QRectF() : all[0].place;
        };
        check(std::abs(boxIn("16:9", {1920, 1080}).right() - wide.right()) < 0.002, "the project's own shape has it where it was put");
        check(boxIn("9:16", {1080, 1920}).right() <= 1.002 && boxIn("9:16", {1080, 1920}).left() >= -0.002, "it stays inside a tall picture");
        const QRectF round = boxIn("360", {3840, 1920});
        check(round.left() > 0.5 && round.right() < 0.5 + kScreenFov / 720 + 0.002, "in a 360 video it hangs in front of the viewer");
        const auto parts = session.parts("360");
        check(parts.size() == project.state().sections.size() && parts[0].camera(1).wide == kWholeSphere && parts[0].camera(0) == parts[0].camera(1) && parts[0].framing == Framing{},
              "a 360 video faces one way");
        near(std::remainder(parts[0].camera(0).yaw - project.jobs()[0].camera(project.state().sections[0].trimStart).yaw, 360), 0, 1e-9, "the way the view begins");
        while (project.canUndo() && project.state() != before) project.undo();
        check(project.state() == before, "undone");
    }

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

    // ---- the parts for another editor ----
    {
        const ProjectState before = project.state();
        // The second section uses the middle of its clip, so there is more on both sides.
        const double at = project.sections()[1].toMap()["start"].toDouble();
        project.goTo(at + 0.5);
        check(QTest::qWaitFor([&] { return project.sectionIndex() == 1 && player.settled(); }, 10000), "goes there");
        project.trimStartHere();
        project.goTo(at + 1);
        QTest::qWaitFor([&] { return player.settled(); }, 10000);
        project.trimEndHere();
        project.setEntrance(1, int(Blend::Dissolve), 0.4);
        project.setEntrance(2, int(Blend::Dissolve), 0.4);
        project.goTo(0.2);
        project.addTitle();
        project.setTitle(0, {{"text", "Up we go"}});
        writeWav(dir.filePath("hum & strum.wav").toStdU16String(), 48000 * 4, [](int64_t i) { return int16_t(3000 * std::sin(double(i) / 20)); });
        project.addMusic({QUrl::fromLocalFile(dir.filePath("hum & strum.wav"))});
        const int song = int(project.state().music.size()) - 1;
        check(QTest::qWaitFor([&] { return !project.musicPieces().empty(); }, 10000) && song >= 0, "music");
        project.setMusic(song, {{"start", 0.5}, {"from", 1}, {"fadeIn", 0.2}, {"fadeOut", 0.3}, {"volume", 0.5}});

        // A clip that is still opening takes no settings.
        check(QTest::qWaitFor([&] { return player.settled(); }, 10000), "the first section is open");
        const double said = project.here().trimStart * 100;
        project.setSetting("words.said", QString("%1 %2 Hello\n").arg(int(said) + 10).arg(int(said) + 50));
        project.setCaptions({{"show", true}});

        Exporter& exporter = session.exporter;
        check(QTest::qWaitFor([&] { return exporter.ready(); }, 10000), "ready");
        exporter.setHandoff(true);
        const QString place = dir.filePath("other");
        check(QDir().mkpath(place), "a place for it");
        ended = false;
        exporter.run(QUrl::fromLocalFile(place + "/x"));
        check(QTest::qWaitFor([&] { return ended; }, 90000) && ok, "makes the parts: " + exporter.error());
        const QString xml = exporter.queue().last().toMap()["file"].toUrl().toLocalFile();
        const QDir folder = QFileInfo(xml).dir();
        check(xml.endsWith(" timeline.xml") && folder.entryList({"*.mp4"}).size() == 3 && folder.entryList({"title*.png"}).size() == 1 && folder.entryList({"music*.wav"}).size() == 1,
              "a folder with everything: " + folder.entryList(QDir::Files).join(", "));

        QFile srt(folder.filePath("captions.srt"));
        check(srt.open(QIODevice::ReadOnly) && srt.readAll().contains("Hello"), "with the captions as subtitles");

        // What the timeline says: for each track its clips, with the numbers an editor goes by.
        struct Item { QString kind, id, name, address; int start = 0, end = 0, in = 0, out = 0, frames = 0; };
        std::vector<std::vector<Item>> tracks;
        QFile f(xml);
        check(f.open(QIODevice::ReadOnly), "opens");
        QXmlStreamReader r(&f);
        QStringList path;
        while (!r.atEnd()) {
            r.readNext();
            if (r.isEndElement()) path.removeLast();
            if (!r.isStartElement()) continue;
            const QString name = r.name().toString(), parent = path.isEmpty() ? QString() : path.last();
            path << name;
            if (name == "track") tracks.emplace_back();
            if (name == "clipitem" || name == "transitionitem") tracks.back().push_back({name, r.attributes().value("id").toString()});
            if (tracks.empty() || tracks.back().empty()) continue;
            Item& i = tracks.back().back();
            const auto text = [&] { path.removeLast(); return r.readElementText(); };
            if (parent == i.kind && name == "name") i.name = text();
            else if (parent == i.kind && name == "start") i.start = text().toInt();
            else if (parent == i.kind && name == "end") i.end = text().toInt();
            else if (parent == i.kind && name == "in") i.in = text().toInt();
            else if (parent == i.kind && name == "out") i.out = text().toInt();
            else if (parent == i.kind && name == "duration") i.frames = text().toInt();
            else if (name == "pathurl") i.address = text();
        }
        check(!r.hasError(), "the timeline is proper XML: " + r.errorString());
        check(tracks.size() == 6, QString("pictures, titles, two sides of the clips' sound and two of the music: %1").arg(tracks.size()));
        const auto& cuts = tracks[0];
        check(cuts.size() == 5 && cuts[1].kind == "transitionitem" && cuts[3].kind == "transitionitem", "three clips with a dissolve between each");
        if (cuts.size() == 5) {
            // 31, 15 or 16, and 13 frames long; the dissolves are 12 long, around the cuts.
            check(cuts[0].start == 0 && cuts[0].end == -1 && cuts[2].start == -1 && cuts[2].end == -1 && cuts[4].start == -1, "ends under a dissolve are left open");
            near(cuts[1].start, 31 - 6, 1, "the first dissolve starts");
            near(cuts[1].end, 31 + 6, 1, "and ends");
            check(cuts[0].out - cuts[0].in == cuts[1].end && cuts[2].out - cuts[2].in == cuts[3].end - cuts[1].start && cuts[4].out - cuts[4].in == cuts[4].end - cuts[3].start,
                  "each clip is as long as the place it fills");
            near(cuts[4].end, project.timelineLength() * 30, 1, "the whole length");
            for (int i : {0, 2, 4}) {
                const auto clip = ClipReader::open(std::filesystem::path(folder.filePath(cuts[size_t(i)].name).toStdU16String()), {}, error);
                check(clip != nullptr, cuts[size_t(i)].name + ": " + QString::fromStdString(error));
                if (clip) near(clip->info().duration * 30, cuts[size_t(i)].frames, 1.6, "frames in the file");
                check(cuts[size_t(i)].in >= 0 && cuts[size_t(i)].out <= cuts[size_t(i)].frames, "nothing is used that isn't there");
                check(cuts[size_t(i)].address.startsWith("file://localhost/") && !cuts[size_t(i)].address.contains(' '), "an address: " + cuts[size_t(i)].address);
            }
        }
        const Title& t = project.state().titles[0];
        const QImage words = QImage(folder.filePath("title 01.png"));
        check(words.width() > 0 && words.hasAlphaChannel() && qAlpha(words.pixel(0, 0)) == 0, "a see-through title");
        const auto dark = [&] { int n = 0; for (int y = 0; y < words.height(); ++y) for (int x = 0; x < words.width(); ++x) n += qAlpha(words.pixel(x, y)) > 200; return n; };
        check(dark() > 100, "with words in it");
        const auto& over = tracks[1];
        check(over.size() == 3 && over[1].kind == "clipitem", "the title fades in and out");
        if (over.size() == 3) {
            near(over[0].start, t.start * 30, 1, "the title starts");
            near(over[2].end, std::min(t.end(), project.timelineLength()) * 30, 1, "the title ends");
        }
        const auto& tune = tracks[4];
        check(tune.size() == 1 && tune[0].start == 15 && tune[0].in == 30 && tune[0].frames == 120, "the music lies where it did");
        if (!tune.empty()) near(tune[0].end, project.timelineLength() * 30, 1, "to the end");

        // Stopped half way, nothing is left behind.
        const QStringList there = QDir(place).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        ended = false;
        exporter.run(QUrl::fromLocalFile(place + "/x"));
        check(QTest::qWaitFor([&] { return QDir(place).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size() == 2; }, 10000), "a second one gets its own folder");
        exporter.cancel();
        check(QTest::qWaitFor([&] { return ended; }, 30000) && !ok, "stops");
        check(QDir(place).entryList(QDir::Dirs | QDir::NoDotAndDotDot) == there, "and takes its folder away");
        exporter.setHandoff(false);
        // Going back is refused while a clip opens.
        check(QTest::qWaitFor([&] { if (project.state() != before) project.undo(); return project.state() == before; }, 10000), "undone");
        if (const QByteArray keep = qgetenv("E360_KEEP"); !keep.isEmpty()) QDir().rename(folder.path(), QString::fromLocal8Bit(keep));
    }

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

    // ---- a project whose footage is partly gone ----
    {
        const QString away = dir.filePath("away.osv"), back = dir.filePath("back"), file = dir.filePath("holed.360project");
        ProjectState holed = saved;
        for (auto* list : {&holed.media, &holed.sections})
            for (Section& s : *list)
                if (QFileInfo(s.clip) == QFileInfo(still)) s.clip = away;  // the test may have been given it in another way of writing
        check(saveProject(file, holed, trouble), "written");
        QString asked;
        QObject::connect(&project, &Project::clipMissing, [&](const QString& path) { asked = path; });
        project.open(QUrl::fromLocalFile(file));
        check(asked == away, "asks for the clip that is gone");
        project.openWithout();
        settled(moving, left);
        check(project.sectionIndex() == 1 && project.sectionCount() == 3 && !project.dirty(), "opens where there is something to see, and leaves the rest in place");
        check(QTest::qWaitFor([&] { return project.unreadableClip() == "away.osv"; }, 10000) && session.exporter.missing() == "away.osv" && !session.exporter.ready(), "the export says which one it needs");
        // Playing, looking and cutting go on around it.
        project.togglePlay();
        check(QTest::qWaitFor([&] { return !player.playing(); }, 15000), "playing ends before the hole");
        project.goTo(0);
        check(QTest::qWaitFor([&] { return !player.loading() && !player.error().isEmpty(); }, 10000) && project.sectionIndex() == 0 && project.clip() == away, "in the hole it says what is wrong");
        project.goTo(project.sections()[1].toMap()["start"].toDouble() + 0.5);
        settled(moving, 0.5 + project.here().trimStart);
        project.addKeyframe();
        project.goTo(0);
        check(QTest::qWaitFor([&] { return !player.loading() && !player.error().isEmpty(); }, 10000), "back in the hole");
        // It turns up under another name and place.
        check(QDir().mkpath(back) && QFile::copy(still, back + "/found.osv"), "copied");
        project.findClip(away, QUrl::fromLocalFile(back + "/found.osv"));
        check(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && shown() == "found.osv"; }, 10000), "shows once it is found");
        check(project.state().sections[0].clip == back + "/found.osv" && project.state().sections[2].clip == back + "/found.osv" && project.dirty(), "in every section");
        check(QTest::qWaitFor([&] { return session.exporter.ready(); }, 10000) && session.exporter.missing().isEmpty(), "and can be exported");
        project.undo();
        check(QTest::qWaitFor([&] { return !player.loading(); }, 10000), "looks for it again");
        project.undo();
        check(!project.dirty(), "undone");
        // It comes back where it was, as with a disk that is plugged in again.
        project.goTo(0);
        check(QTest::qWaitFor([&] { return !player.loading() && !player.error().isEmpty(); }, 10000) && QFile::copy(still, away), "in the hole again");
        project.findClip(away, QUrl::fromLocalFile(away));
        check(QTest::qWaitFor([&] { return player.loaded() && session.exporter.ready(); }, 10000) && !project.dirty(), "the same file in the same place needs no change");
        check(!project.changedElsewhere(), "nobody else has touched the project");
        ProjectState other = holed;
        other.sections.pop_back();
        check(saveProject(file, other, trouble) && project.changedElsewhere(), "another window has");
        check(project.save() && !project.changedElsewhere(), "saving makes it ours");
    }

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
