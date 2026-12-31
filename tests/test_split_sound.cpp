// The sound of a clip on a row of its own: it is heard as before, can be edited apart from the picture, stays with it
// when sections move, and goes back. Needs a display.
#include "app/Session.h"
#include "export/VideoWriter.h"

#include <QDirIterator>
#include <QGuiApplication>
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

// A tone that goes up all the time, so that no moment sounds like another, with a beat to its loudness.
static int16_t rising(double t) { return int16_t(9000 * (0.7 + 0.3 * std::sin(t * 20)) * std::sin(2 * 3.14159265358979 * (300 * t + 60 * t * t))); }

static std::vector<int16_t> soundOf(const QString& file) {
    std::string error;
    const std::atomic<bool> no{false};
    const auto s = SoundFile::readClip(pathOf(file), {0, 100}, no, error);
    return s ? s->samples : std::vector<int16_t>();
}
static double level(const std::vector<int16_t>& s, double from, double to) {
    double sum = 0;
    size_t n = 0;
    for (auto i = size_t(from * 96000); i < std::min(s.size(), size_t(to * 96000)); ++i, ++n) sum += double(s[i]) * s[i];
    return n ? std::sqrt(sum / double(n)) : 0;
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir dir;
    const QString clip = dir.filePath("ride.mp4"), other = dir.filePath("other.mp4");
    std::string error;
    std::thread([&] {
        for (const QString& name : {clip, other}) {
            WriterOptions o;
            o.codec = VideoCodec::H264, o.encoder = "mpeg4", o.width = 320, o.height = 180, o.fps = {25, 1}, o.bitRate = 1'000'000;
            auto w = VideoWriter::open(pathOf(name), o, error);
            const std::vector<uint8_t> grey(320 * 180 * 3 / 2, 128);
            std::vector<int16_t> tone(48000 * 4 * 2);
            if (name == clip) for (size_t i = 0; i < tone.size(); ++i) tone[i] = rising(double(i / 2) / 48000);
            bool ok = w != nullptr;
            for (int i = 0; ok && i < 100; ++i) ok = w->writePicture(grey.data(), error);
            ok = ok && w->writeSound(tone.data(), tone.size() / 2, error) && w->finish(error);
            check(ok, QString::fromStdString(error));
        }
    }).join();

    // ---- reading part of a clip gives what the player hears there ----
    {
        const auto reader = ClipReader::open(pathOf(clip), {}, error);
        const std::atomic<bool> no{false};
        const auto part = SoundFile::readClip(pathOf(clip), {1.3, 2.1}, no, error);
        if (!reader || !part) return std::puts("FAILED"), 1;
        check(part->first == 62400 && part->length() == 38400, QString("begins and ends where it should: %1, %2").arg(part->first).arg(part->length()));
        reader->seek(1.0, true);
        double worst = 1e9, at = 0;
        std::vector<int16_t> heard;
        double from = -1;
        while (const auto f = reader->next()) {
            const auto more = reader->takeAudio(at);
            if (from < 0 && !more.empty()) from = at;
            heard.insert(heard.end(), more.begin(), more.end());
            if (f->time > 2.6) break;
        }
        const auto offset = int64_t(std::llround((1.3 - from) * 48000));
        if (offset >= 0 && heard.size() / 2 >= size_t(offset) + 38400) {
            worst = 0;
            for (int64_t i = 0; i < 38400; ++i) worst = std::max(worst, std::abs(double(heard[size_t(offset + i) * 2]) - part->samples[size_t(i) * 2]));
        }
        check(worst <= 2, QString("the same samples as the clip reader gives: off by %1").arg(worst));
    }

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
    const auto settled = [&] { return QTest::qWaitFor([&] { return player.loaded() && !player.loading() && player.settled(); }, 10000); };
    const auto ready = [&] { check(QTest::qWaitFor([&] { return exporter.ready() && project.timelineReady(); }, 20000), "ready to export"); };
    exporter.setCodec(VideoCodec::H264);
    exporter.setEncoder("mpeg4");
    exporter.setSize(2);
    bool ended = false, ok = false;
    QObject::connect(&exporter, &Exporter::finished, [&](bool success) { ended = true; ok = success; });
    int number = 0;
    const auto heard = [&] {
        ready();
        ended = false;
        const QString out = dir.filePath(QString("out%1.mp4").arg(++number));
        exporter.run(QUrl::fromLocalFile(out));
        check(QTest::qWaitFor([&] { return ended; }, 60000) && ok, "exports: " + exporter.error());
        return soundOf(out);
    };
    const auto alike = [&](const std::vector<int16_t>& a, const std::vector<int16_t>& b, const QString& what) {
        check(!a.empty() && a.size() == b.size(), what + QString(": as long as before, %1 and %2").arg(a.size()).arg(b.size()));
        double off = 0;
        for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) off += std::pow(double(a[i]) - b[i], 2);
        off = std::sqrt(off / double(std::max<size_t>(1, a.size())));
        const double loud = level(a, 0, 100);
        std::printf("%s: %.0f off in %.0f\n", qPrintable(what), off, loud);
        check(loud > 1000 && off < loud * 0.03, what + ": sounds the same");
    };
    const auto music = [&](int i) { return project.state().music[size_t(i)]; };

    project.openAll({QUrl::fromLocalFile(clip), QUrl::fromLocalFile(other)});
    settled();
    check(QTest::qWaitFor([&] { return project.facts(clip).usable() && project.facts(other).usable(); }, 10000), "clips");
    // One: 0.5 to 1.5 of the ride. Two: 1 to 2 of the silent one. Three: 2 to 3 of the ride.
    project.addParts({{0, 0.5, 1.5, {}}, {1, 1, 2, {}}, {0, 2, 3, {}}});
    project.backToTimeline(0);
    settled();
    near(project.timelineLength(), 3, 1e-6, "three seconds");

    // ---- splitting changes nothing that is heard ----
    const auto whole = heard();
    check(level(whole, 0.1, 0.9) > 4000 && level(whole, 1.1, 1.9) < 50, "the silent clip is silent");
    check(project.canSplitSound(0) && !project.canSplitSound(-1) && !project.canSplitSound(3), "has sound to split");
    project.splitSound(0);
    project.splitSound(2);
    check(project.sounds().empty(), "the sound of a clip is not listed as music in the media base");
    check(project.state().music.size() == 2 && project.soundRows() == 1 && project.musicRows() == 0 && project.music() == 1, "two sounds on one row, the last chosen");
    check(!project.canSplitSound(0) && project.volumeOf(project.state().sections[0]) == 0 && project.sections()[0].toMap()["soundLink"].toInt() == 1, "the picture has none any more");
    near(music(1).start, 2, 1e-6, "lies under its picture");
    near(music(1).from, 2, 1e-6, "and begins where that does");
    alike(whole, heard(), "split");
    const auto map = project.musics()[1].toMap();
    near(map["whole"].toDouble(), project.facts(clip).duration, 1e-6, "can be drawn out over the whole clip");
    const auto peaks = project.musicPeaks(1, 2, 3, 20);
    check(peaks.size() == 20 && peaks[10].toDouble() > 0.1 && project.musicPeaks(1, -1, -0.5, 5)[2].toDouble() == 0, "its loudness can be drawn");

    // The preview plays it.
    project.goTo(0.1);
    settled();
    double loudest = 0;
    const auto listen = QObject::connect(&player, &Player::presented, [&] {
        for (int16_t v : player.audio().peek(player.position() + 0.05, 200)) loudest = std::max(loudest, std::abs(double(v)));
    });
    project.togglePlay();
    QTest::qWait(400);
    player.pause();
    QObject::disconnect(listen);
    check(loudest > 3000, QString("is heard while playing: %1").arg(loudest));

    // ---- edited on its own ----
    project.setMusic(0, {{"volume", 0}});
    project.setMusic(1, {{"start", 1}});
    near(project.timelineLength(), 3, 1e-6, "the pictures stay where they are");
    const auto moved = heard();
    check(level(moved, 0.1, 0.9) < 50 && level(moved, 1.1, 1.9) > 4000 && level(moved, 2.1, 2.9) < 50, "silent, moved under the other picture, and gone from its own");
    project.undo();
    project.undo();
    near(music(1).start, 2, 1e-6, "undone");
    project.setMusic(0, {{"seconds", 60}});
    near(music(0).seconds, project.facts(clip).duration - 0.5, 1e-6, "its end can be drawn out to the end of the clip");
    project.undo();
    project.setMusic(0, {{"start", 0}, {"from", 0.2}, {"seconds", 1.3}});
    near(music(0).from, 0.2, 1e-6, "and its start");
    project.undo();
    check(project.canCutMusic(0, 0.4) && !project.canCutMusic(0, 1.2) && !project.canCutMusic(0, 0), "can be cut where it is");
    project.cutMusic(0, 0.4);
    check(project.state().music.size() == 3 && project.music() == 1 && music(1).link == music(0).link, "in two");
    near(music(1).from, 0.9, 1e-6, "the second goes on where the first ends");
    near(music(1).start + music(1).seconds, 1, 1e-6, "and ends where it did");
    alike(whole, heard(), "cut in two");
    project.removeMusic(0);
    const auto rest = heard();
    check(level(rest, 0.05, 0.35) < 50 && level(rest, 0.45, 0.95) > 4000, "one piece goes, the other stays");
    project.undo();
    project.undo();
    check(project.state().music.size() == 2, "whole again");

    // ---- it stays with its picture ----
    const ProjectState as = project.state();
    const auto put = [&] { while (project.canUndo() && !(project.state() == as)) project.undo(); check(project.state() == as, "undo puts it back"); settled(); };
    project.moveSection(2, 0);
    settled();
    near(music(1).start, 0, 1e-6, "moves with its section");
    near(music(0).start, 1, 1e-6, "and so does the one that made room");
    put();
    project.setMusic(1, {{"start", 2.2}});
    project.moveSection(1, 0);
    settled();
    near(music(1).start, 2.2, 1e-6, "a sound that was shifted");
    project.moveSection(2, 0);
    settled();
    near(music(1).start, 0.2, 1e-6, "stays as far from its picture");
    put();
    project.goTo(0);
    settled();
    project.setTrimStart(0.9);
    settled();
    near(music(0).start, -0.4, 1e-6, "trimming the picture leaves them together");
    near(music(1).start, 1.6, 1e-6, "also after it");
    project.setMusic(0, {{"volume", 0.5}});
    near(music(0).start, -0.4, 1e-6, "and a change of volume moves nothing");
    put();
    project.removeSection(0);
    settled();
    near(music(0).start, 0, 1e-6, "without its picture it stays where it is");
    near(music(1).start, 1, 1e-6, "while the other follows its own");
    put();
    // Taking a stretch out of the video takes it out of both.
    check(project.cutOut(0.6, 2.4), "cuts out");
    settled();
    check(project.state().music.size() == 2, "both sounds are left");
    near(music(0).seconds, 0.6, 1e-6, "the first is shorter");
    near(music(1).start, 0.6, 1e-6, "the second follows on");
    near(music(1).from, 2.4, 1e-6, "from where its picture does");
    put();
    check(project.cutOut(0.3, 0.6), "cuts out of the middle");
    settled();
    check(project.state().music.size() == 3 && std::abs(music(1).start - 0.3) < 1e-6 && std::abs(music(1).from - 1.1) < 1e-6, "in two pieces that touch");
    put();

    // ---- saved, and back into the picture ----
    const QString file = dir.filePath("ride.360project");
    check(project.saveAs(QUrl::fromLocalFile(file)), "saves");
    QString why;
    const auto loaded = loadProject(file, why);
    check(loaded && loaded->music == project.state().music && loaded->sections == project.state().sections, "opens as it was saved");
    project.joinSound(music(0).link);
    check(project.state().music.size() == 1 && project.canSplitSound(0) && !project.canSplitSound(2), "back into its picture");
    alike(whole, heard(), "one back");
    project.joinSound(music(0).link);
    check(project.state().music.empty(), "both back");

    // ---- for another editor: a file of its own, also where it reaches out before the video ----
    project.splitSound(0);
    project.goTo(0);
    settled();
    project.setTrimStart(0.7);
    settled();
    near(music(0).start, -0.2, 1e-6, "begins before the video");
    ready();
    const QString place = dir.filePath("parts");
    QDir().mkpath(place);
    exporter.setHandoff(true);
    ended = false;
    exporter.run(QUrl::fromLocalFile(place + "/x"));
    check(QTest::qWaitFor([&] { return ended; }, 60000) && ok, "makes the parts: " + exporter.error());
    exporter.setHandoff(false);
    QString sound;
    for (QDirIterator i(place, {"sound 01*.wav"}, QDir::Files, QDirIterator::Subdirectories); i.hasNext();) sound = i.next();
    check(level(soundOf(sound), 0, 1) > 1000, "the sound is a file");
    project.joinSound(music(0).link);
    project.setTrimStart(0.5);
    settled();

    // ---- faster, faded, and cleaned up ----
    project.goTo(0);
    settled();
    project.setSpeed(2, 1);
    project.setSetting("volume", 0.8);
    project.setEntrance(0, int(Blend::Black), 0.3);
    const auto paced = heard();
    project.splitSound(0);
    near(music(0).seconds, project.sections()[0].toMap()["end"].toDouble(), 1e-6, "as long as its picture shows");
    near(music(0).volume, 0.8, 1e-9, "as loud");
    const auto apart = heard();
    // The pieces that make up the new pace fall elsewhere, so the waves differ, but not how loud each moment is.
    for (double t = 0; t < 0.6; t += 0.1) near(level(apart, t, t + 0.1), level(paced, t, t + 0.1), 500, QString("the same pace at %1").arg(t));
    const double from = music(0).from;
    project.cutMusic(0, 0.3);
    near(music(1).from, from + 0.3, 1e-6, "cut in the time of someone who watches");
    project.setMusic(0, {{"wind", 1}});
    check(music(0).clean.wind == 1 && music(1).clean.wind == 0, "cleaned up apart from the rest");
    check(QTest::qWaitFor([&] { return project.timelineReady(); }, 30000) && project.musicPieces().size() == 2, "and read again");
    project.joinSound(music(0).link);
    check(project.state().music.empty(), "all pieces go back");

    // Two sections that show at once: their sounds lie over each other, on two rows.
    project.setSpeed(1, 1);
    project.setEntrance(0, 0, 0.3);
    project.moveSection(1, 2);
    settled();
    project.setEntrance(1, int(Blend::Dissolve), 0.4);
    project.splitSound(0);
    project.splitSound(1);
    check(project.soundRows() == 2, "one above the other");
    near(music(0).start + music(0).seconds, 1.2, 1e-6, "the first runs on");
    near(music(1).start, 0.8, 1e-6, "the second begins early");
    near(music(1).fadeIn, 0.4, 1e-6, "and comes in meanwhile");

    std::puts(failures ? "FAILED" : "all good");
    return failures ? 1 : 0;
}
