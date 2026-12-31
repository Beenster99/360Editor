// Tracks of the timeline: what covers what, hiding, locking, ordering, moving things between them, saving, playing and
// exporting. Needs a display.
#include "app/Session.h"
#include "export/VideoWriter.h"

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
static std::filesystem::path pathOf(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

// Bright red or bright blue, by its two colour planes, with a tone.
static void makeClip(const QString& name, bool red, double loud) {
    std::string error;
    WriterOptions o;
    o.codec = VideoCodec::H264, o.encoder = "mpeg4", o.width = 320, o.height = 180, o.fps = {25, 1}, o.bitRate = 1'000'000;
    auto w = VideoWriter::open(pathOf(name), o, error);
    std::vector<uint8_t> picture(320 * 180 * 3 / 2, 110);  // NV12
    for (size_t i = 320 * 180; i < picture.size(); i += 2) picture[i] = red ? 90 : 220, picture[i + 1] = red ? 220 : 90;
    std::vector<int16_t> tone(48000 * 4 * 2);
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = int16_t(loud * std::sin(double(i / 2) / 48000 * 2 * 3.14159265 * 440));
    bool ok = w != nullptr;
    for (int i = 0; ok && i < 100; ++i) ok = w->writePicture(picture.data(), error);
    ok = ok && w->writeSound(tone.data(), tone.size() / 2, error) && w->finish(error);
    check(ok, "makes a clip: " + QString::fromStdString(error));
}
static QString nameOf(QColor c) {
    if (c.red() + c.green() + c.blue() < 60) return "black";
    if (c.red() > c.blue() + 40 && c.red() > c.green() + 40) return "red";
    if (c.blue() > c.red() + 40 && c.blue() > c.green() + 40) return "blue";
    if (c.green() > c.red() + 40 && c.green() > c.blue() + 40) return "green";
    return c.name();
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    QTemporaryDir dir;
    const QString red = dir.filePath("red.mp4"), blue = dir.filePath("blue.mp4"), green = dir.filePath("green.png");
    std::thread([&] { makeClip(red, true, 9000); }).join();
    std::thread([&] { makeClip(blue, false, 0); }).join();
    QImage leaf(640, 360, QImage::Format_RGB888);
    leaf.fill(QColor(20, 170, 30));
    check(leaf.save(green), "makes a photo");

    QQuickWindow window;
    window.resize(320, 180);
    auto* view = new SphereView(window.contentItem());
    view->setSize({320, 180});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Session session;
    Player& player = session.player;
    Project& project = session.project;
    Exporter& exporter = session.exporter;
    player.setView(view);
    const auto idle = [&] { check(QTest::qWaitFor([&] { return !player.loading() && player.settled() && project.timelineReady(); }, 15000), "settles"); };
    const auto screen = [&] {
        idle();
        QString seen;
        QTest::qWait(60);
        seen = nameOf(window.grabWindow().pixelColor(160, 40));
        return seen;
    };
    const auto row = [&] {  // what shows after what: the name of the clip and how long
        QStringList out;
        for (const Showing& s : project.shots()) out << QString("%1 %2").arg(isEmpty(s.section) ? "nothing" : QFileInfo(s.section.clip).baseName()).arg(s.length, 0, 'f', 1);
        return out.join(", ");
    };
    const auto shows = [&](const QString& want, const QString& what) { idle(); check(row() == want, QString("%1: %2").arg(what, row())); };
    const auto trackOf = [&](int i) { return project.tracks()[i].toMap(); };
    const auto idOf = [&](const QString& name) { for (const auto& t : project.tracks()) if (t.toMap()["name"] == name) return t.toMap()["id"].toInt(); return 0; };
    QStringList refused;
    QObject::connect(&project, &Project::refused, [&](const QString& track) { refused << track; });

    project.openAsVideo(QUrl::fromLocalFile(red));
    check(QTest::qWaitFor([&] { return player.loaded(); }, 10000), "opens");
    project.importClips({QUrl::fromLocalFile(blue), QUrl::fromLocalFile(green)});
    check(QTest::qWaitFor([&] { return project.mediaCount() == 3 && project.media()[1].toMap()["length"].toDouble() > 0 && !project.media()[2].toMap()["picture"].toString().isEmpty(); }, 15000), "imports");
    if (project.previewing()) project.backToTimeline();
    idle();

    // ---- a new project has one of each kind ----
    check(project.tracks().size() == 4 && trackOf(0)["name"] == "Text 1" && trackOf(1)["name"] == "Photo 1" && trackOf(2)["name"] == "Video 1" && trackOf(3)["name"] == "Audio 1", "four tracks to begin with");
    check(trackOf(2)["main"].toBool() && trackOf(2)["used"].toBool() && !trackOf(0)["used"].toBool(), "the clip is on the video track");
    const QString file = dir.filePath("tracks.360project");
    QString trouble;
    const auto saved = [&] { QFile f(file); check(saveProject(file, project.state(), trouble) && f.open(QIODevice::ReadOnly), "saves"); return f.readAll(); };
    check(!saved().contains("\"tracks\""), "a project that doesn't use them stays readable for older versions");

    // ---- a clip on a higher track covers what is below ----
    const int second = project.addTrack(int(TrackKind::Video));
    check(trackOf(2)["name"] == "Video 2" && trackOf(3)["name"] == "Video 1", "a new video track goes above the other: " + trackOf(2)["name"].toString());
    check(project.dropMedia(1, 1, 1, 0.1, second) == 2 && project.sections()[1].toMap()["empty"].toBool(), "drops a clip there, with empty space below where it is longer");
    idle();
    project.goToSection(2, 1.5);
    idle();
    project.setTrimEnd(1);
    shows("red 1.0, blue 1.0, red 2.0", "it covers a part of the clip below");
    near(project.timelineLength(), 4, 0.05, "without making the video longer");
    project.goTo(0.5);
    check(screen() == "red", "before it: " + screen());
    project.goTo(1.5);
    check(screen() == "blue" && !project.covered() && project.sectionIndex() == 1, "in it the higher one shows");
    project.goToSection(0, 1.5);
    check(screen() == "red" && project.covered() && project.sectionIndex() == 0, "a click on the covered clip shows that one, to work on it");
    near(project.now(), 1.5, 0.05, "at the same moment");
    project.goTo(2.5);
    check(screen() == "red" && !project.covered(), "after it the lower one goes on");
    near(player.position(), 2.5, 0.05, "where it would have been");

    // Playing goes through all of it.
    project.goToSection(0, 0.6);
    QStringList seen;
    double was = project.now(), back = 0, jump = 0;
    const auto watching = QObject::connect(&player, &Player::positionChanged, [&] {
        if (player.loading()) return;
        const QString name = player.title();
        if (seen.isEmpty() || seen.last() != name) seen << name;
        back = std::min(back, project.now() - was);
        jump = std::max(jump, project.now() - was);
        was = project.now();
    });
    project.togglePlay();
    check(QTest::qWaitFor([&] { return !player.playing(); }, 20000), "plays to the end");
    QObject::disconnect(watching);
    check(seen == QStringList{"red.mp4", "blue.mp4", "red.mp4"}, "plays one after the other: " + seen.join(" "));
    check(back > -0.05 && jump < 0.5, QString("without a hole: back %1, on %2").arg(back).arg(jump));
    near(project.now(), 4, 0.1, "to the end");

    // ---- the export has the same picture, and the sound of the clip below goes on ----
    exporter.setCodec(VideoCodec::H264);
    exporter.setEncoder("mpeg4");
    exporter.setSize(2);
    struct Made { QStringList colours; std::vector<double> loud; double length = 0; };
    int number = 0;
    const auto make = [&](std::vector<double> times) {
        Made out;
        check(QTest::qWaitFor([&] { return exporter.ready() && project.timelineReady(); }, 20000), "ready to export");
        const QString to = dir.filePath(QString("made %1.mp4").arg(++number));
        bool ended = false, ok = false;
        const auto c = QObject::connect(&exporter, &Exporter::finished, [&](bool good) { ended = true; ok = good; });
        exporter.run(QUrl::fromLocalFile(to));
        check(QTest::qWaitFor([&] { return ended; }, 90000) && ok, "exports");
        QObject::disconnect(c);
        std::string error;
        ReaderOptions options;
        options.hardware = false;
        const std::atomic<bool> no{false};
        const auto sound = SoundFile::readClip(pathOf(to), {0, 100}, no, error);
        if (const auto reader = ClipReader::open(pathOf(to), options, error)) {
            out.length = reader->info().duration;
            for (double t : times) {
                const auto f = reader->seek(t, true) ? reader->next() : std::nullopt;
                if (f) {
                    const Picture& p = *f->picture[0];
                    const int y = p.plane(0)[p.height() / 4 * p.stride(0) + p.width() / 2];
                    const uint8_t* uv = p.plane(1) + p.height() / 8 * p.stride(1) + p.width() / 4 * 2;
                    out.colours << (y < 30 ? "black" : uv[1] > uv[0] + 40 ? "red" : uv[0] > uv[1] + 40 ? "blue" : uv[0] < 110 && uv[1] < 110 ? "green" : QString("%1 %2 %3").arg(y).arg(uv[0]).arg(uv[1]));
                } else {
                    out.colours << "none";
                }
                double sum = 0;
                size_t n = 0;
                if (sound) for (auto i = size_t(std::max(0.0, t - 0.2) * 96000); i < std::min(sound->samples.size(), size_t((t + 0.2) * 96000)); ++i, ++n) sum += double(sound->samples[i]) * sound->samples[i];
                out.loud.push_back(n ? std::sqrt(sum / double(n)) : 0);
            }
        }
        return out;
    };
    {
        const Made m = make({0.5, 1.5, 2.5});
        check(m.colours == QStringList{"red", "blue", "red"}, "the exported pictures: " + m.colours.join(" "));
        near(m.length, 4, 0.1, "length of the export");
        check(m.loud.size() == 3 && m.loud[0] > 3000 && std::abs(m.loud[1] / m.loud[0] - 1) < 0.1 && std::abs(m.loud[2] / m.loud[0] - 1) < 0.1,
              QString("the sound below goes on: %1 %2 %3").arg(m.loud[0]).arg(m.loud[1]).arg(m.loud[2]));
    }

    // ---- hiding ----
    project.setTrackHidden(second, true);
    shows("red 4.0", "hidden, a track covers nothing");
    project.setTrackHidden(second, false);
    project.setTrackHidden(kMainTrack, true);
    shows("nothing 1.0, blue 1.0, nothing 2.0", "with the main track hidden there is nothing below");
    project.goTo(0.5);
    check(screen() == "black", "black on screen: " + screen());
    {
        const Made m = make({0.5, 1.5});
        check(m.colours == QStringList{"black", "blue"} && m.loud[0] < 100 && m.loud[1] < 100, "and in the export, without its sound: " + m.colours.join(" "));
    }
    project.setTrackHidden(kMainTrack, false);

    // ---- locking ----
    {
        project.setTrackLocked(kMainTrack, true);
        const ProjectState as = project.state();
        project.goToSection(0, 0.5);
        idle();
        refused.clear();
        project.split();
        project.removeSection(0);
        project.setTrimStart(0.4);
        project.setSetting("color.exposure", 1.0);
        project.addToTimeline(1);
        project.dropMedia(1, 0, 0, 0.1);
        project.dropSection(0, 3, 3, 0.1, second);
        idle();
        check(project.state() == as, "a locked track stays as it is");
        check(refused.size() >= 5 && refused.count("Video 1") == refused.size(), "and says so: " + refused.join(", "));
        refused.clear();
        project.addTitle();
        project.goToSection(1, 1.2);
        idle();
        project.setTrimEnd(0.8);
        check(refused.isEmpty() && project.titles().size() == 1, "the others can still be changed");
        shows("red 1.0, blue 0.8, red 2.2", "a shorter clip above");
        while (project.state() != as && project.canUndo()) project.undo();
        project.setTrackLocked(kMainTrack, false);
        idle();
    }

    // ---- the ends of a clip on another track ----
    project.goToSection(1, 1.5);
    idle();
    project.setTrimStart(0.4);
    shows("red 1.4, blue 0.6, red 2.0", "a later start leaves its end where it was");
    project.undo();
    idle();

    // ---- cutting, copying and pasting on another track ----
    {
        const ProjectState as = project.state();
        project.cutAt("section", 1, 1.4);
        shows("red 1.0, blue 0.4, blue 0.6, red 2.0", "cut in two, both halves stay where they were");
        check(project.copy("section", 2), "copies the second");
        project.goTo(3);
        idle();
        project.paste();
        shows("red 1.0, blue 0.4, blue 0.6, red 1.0, blue 0.6, red 0.4", "pasted on its own track, at the playhead");
        project.setTrackLocked(second, true);
        const ProjectState locked = project.state();
        refused.clear();
        project.cut("section", 1);
        project.cutAt("section", 1, 1.2);
        project.setLength("section", 1, 0.2, false);
        project.setLabel("section", 1, "red");
        project.removeFromBase(project.sections()[1].toMap()["name"] == "blue.mp4" ? project.state().sections[1].clip : blue);
        idle();
        check(project.state() == locked && refused.size() == 5, QString("locked, none of that works: %1 refused").arg(refused.size()));
        project.setTrackLocked(second, false);
        project.goTo(0.2);
        project.setTrackHidden(second, true);
        project.paste();
        idle();
        check(project.sections().last().toMap()["track"].toInt() == second, "a hidden track takes it too");
        for (int i = 0; i < 20 && project.state() != as; ++i) { project.undo(); idle(); }
        check(project.state() == as, "all undone");
    }

    // ---- what is put before it on the main track takes it along ----
    project.dropMedia(1, 0, 0, 0.1);
    shows("blue 4.0, red 1.0, blue 1.0, red 2.0", "it stays over the picture it was put on");
    project.undo();
    idle();

    // ---- moving a clip between tracks ----
    project.dropSection(1, 5, 5, 0.1, second);
    shows("red 4.0, nothing 1.0, blue 1.0", "past the end there is nothing below it");
    project.undo();
    idle();
    if (project.sectionCount() == 2) {
        project.dropSection(1, 3.9, 3.9, 0.1);
        shows("red 4.0, blue 1.0", "let go on the main track it takes its place there");
        project.undo();
        idle();
        project.dropSection(0, 2.5, 2.5, 0.1, second);
        check(project.sections()[0].toMap()["empty"].toBool() && project.sectionCount() == 3, "taken off the main track, a clip leaves its place empty");
        near(project.sections()[2].toMap()["start"].toDouble(), 2.5, 0.01, "and lies where it was let go");
        project.undo();
        idle();
    } else {
        check(false, QString("two clips again, not %1").arg(project.sectionCount()));
    }

    // ---- photos ----
    project.goTo(3);
    idle();
    project.addToTimeline(2);
    idle();
    const auto added = [&] { for (const auto& s : project.sections()) if (s.toMap()["photo"].toBool()) return s.toMap(); return QVariantMap(); }();
    check(added["track"].toInt() == kPhotoTrack, "the plus puts a photo on its own track");
    near(added["start"].toDouble(), 3, 0.05, "at the playhead");
    project.goTo(3.5);
    check(screen() == "green", "it shows: " + screen());
    check(project.dropSpot(-1, 1, 1, 1, 0.1, kPhotoTrack).isEmpty(), "a video doesn't go on a track for photos");

    // ---- the order of the tracks ----
    project.goTo(3.2);
    idle();
    project.addTitle();
    const auto covered = [&] { return !project.titlesShown()[0].covered.empty(); };
    check(!covered() && project.titles()[0].toMap()["track"].toInt() == kTextTrack, "text begins on top");
    project.moveTrack(kTextTrack, 3);
    check(trackOf(3)["name"] == "Text 1" && covered(), "below a photo it is covered");
    project.moveTrack(idOf("Audio 1"), 0);
    check(project.tracks().last().toMap()["name"] == "Audio 1", "those for sound stay below the others");
    project.undo();
    project.undo();
    project.moveTrack(second, 0);
    shows("red 1.0, blue 1.0, red 1.0, green 5.0", "the order of two that don't lie over each other makes no difference");
    project.undo();

    // ---- sounds ----
    project.goToSection(0, 0.5);
    idle();
    const int more = project.addTrack(int(TrackKind::Audio));
    project.splitSound(0);
    check(project.musics().size() == 1, "splits the sound off");
    idle();
    project.setMusic(0, {{"track", more}});
    check(project.musics()[0].toMap()["track"].toInt() == more && project.musics()[0].toMap()["row"].toInt() == 0, "a sound can go to another track");
    project.setTrackHidden(more, true);
    {
        const Made m = make({0.5, 2.5});
        check(m.loud[0] < 100 && m.loud[1] < 100, QString("a silent track isn't heard: %1 %2").arg(m.loud[0]).arg(m.loud[1]));
    }

    // ---- saved and opened ----
    const QByteArray json = saved();
    check(json.contains("\"format\":5") || json.contains("\"format\": 5"), "in a format that older versions know they can't read");
    const auto again = loadProject(file, trouble);
    check(again && again->tracks == project.state().tracks && again->sections == project.state().sections && again->music == project.state().music && again->titles == project.state().titles, "comes back as it was: " + trouble);

    // ---- taking tracks away ----
    const int had = int(project.tracks().size());
    project.removeTrack(kMainTrack);
    check(project.tracks().size() == had, "the main track stays");
    project.goToSection(1, 1.5);
    idle();
    project.removeTrack(second);
    check(project.tracks().size() == had - 1 && !project.previewing(), "another one goes");
    shows("red 3.0, green 5.0", "with what was on it");
    project.undo();
    shows("red 1.0, blue 1.0, red 1.0, green 5.0", "and comes back");
    refused.clear();
    project.setTrackLocked(second, true);
    project.removeTrack(second);
    check(project.tracks().size() == had && refused == QStringList{"Video 2"}, "but not while it is locked");

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
