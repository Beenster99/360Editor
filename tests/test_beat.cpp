// Finding the beat of music with the real model, the sums that put cuts and moves on it, and all of it on a real timeline.
#include "app/Session.h"
#include "beat/BeatFit.h"

#include "Band.h"
#include "Wav.h"

#include <QFile>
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

static std::vector<char> model() {
    QFile file(":/beat/beat_this_small.onnx");
    check(file.open(QIODevice::ReadOnly), "the model is in the program");
    const QByteArray all = file.readAll();
    return {all.begin(), all.end()};
}

static void finder() {
    const auto net = model();
    const std::atomic<bool> go{false}, stop{true};
    for (const double tempo : {123.0, 92.0}) {
        SoundFile sound;
        const double lead = 0.37, beat = 60 / tempo, length = 45;  // more than the model takes at once
        sound.samples.reserve(size_t(length * SoundFile::kRate * 2));
        for (int64_t i = 0; i < int64_t(length * SoundFile::kRate); ++i) {
            const auto v = int16_t(std::clamp(band(double(i) / SoundFile::kRate, lead, beat), -1.0, 1.0) * 28000);
            sound.samples.push_back(v), sound.samples.push_back(v);
        }
        std::string error;
        double told = 0;
        const auto beats = findBeats(sound, net, go, [&](double p) { check(p >= told, "progress goes forward"), told = p; }, error);
        check(beats && error.empty(), QString("hears a beat at %1").arg(tempo));
        if (!beats) continue;
        near(beats->tempo(), tempo, 0.5, "beats a minute");
        near(told, 1, 1e-9, "progress ends at the end");
        double off = 0, worst = 0;
        for (double t : beats->times) {
            const double d = std::remainder(t - lead, beat);
            off += d, worst = std::max(worst, std::abs(d));
        }
        off /= double(beats->times.size());
        std::printf("%.0f a minute: %d beats, on average %.1f ms late, at worst %.1f ms off\n", tempo, int(beats->times.size()), off * 1000, worst * 1000);
        check(worst < 0.035 && std::abs(off) < 0.025, "beats are where they were played");
        near(double(beats->times.size()), (length - lead) / beat, 2, "none are missing");
        const auto bars = beats->bars();
        int right = 0;
        for (double t : bars) right += std::abs(std::remainder(t - lead, 4 * beat)) < 0.05;
        check(!bars.empty() && right == int(bars.size()) && std::abs(double(bars.size()) - double(beats->times.size()) / 4) <= 1, QString("%1 of %2 bars begin on the first beat").arg(right).arg(bars.size()));
        if (tempo == 92) check(!findBeats(sound, net, stop, [](double) {}, error) && error.empty(), "can be stopped");
    }
    SoundFile quiet;
    quiet.samples.assign(SoundFile::kRate * 20, 0);
    std::string error;
    check(!findBeats(quiet, net, go, [](double) {}, error) && !error.empty(), "says so when there is no beat");
}

static void reading() {
    // Beats every half second, on frames 10, 35, 60 …, with one missing, one too many, and bars of three.
    std::vector<float> beat(1000, -5.f), first(1000, -5.f);
    for (int n = 0; n < 39; ++n) {
        const size_t at = size_t(10 + 25 * n);
        if (n != 20) beat[at] = 4, beat[at + 1] = 2, beat[at - 1] = 0;
        if (n % 3 == 1 && n != 10) first[at] = 3;
    }
    beat[10 + 25 * 7 + 8] = 0.5;
    const Beats b = readBeats(beat, first);
    check(b.times.size() == 39 && b.first.size() == 39, QString("%1 beats").arg(b.times.size()));
    for (size_t i = 0; i < b.times.size(); ++i) {
        near(b.times[i], 0.2 + 0.5 * double(i), 0.01, QString("beat %1").arg(i));
        check(b.first[i] == (i % 3 == 1), QString("bar at beat %1").arg(i));
    }
    near(b.tempo(), 120, 0.1, "tempo");
    const Beats half = b.counted(-1, 0), twice = b.counted(1, 0), later = b.counted(0, 1);
    check(half.bars() == b.bars() && twice.bars() == b.bars(), "bars stay when the beats are counted another way");
    near(double(twice.times.size()), 77, 0, "twice as many");
    near(twice.tempo(), 240, 0.5, "twice as fast");
    check(later.times == b.times && later.first[2] && !later.first[1], "bars can begin a beat later");
    check(b.counted(0, 0) == b, "counted as heard");
    check(readBeats({}, {}).times.empty(), "nothing in, nothing out");
}

static double lengthOf(const Room& r, const Nudge& s) { return r.length + s.before + s.after; }

static void fitting() {
    std::vector<double> beats;
    for (int i = 0; i <= 40; ++i) beats.push_back(0.25 + 0.5 * i);  // until 20.25
    const auto onBeat = [&](double t) { return std::any_of(beats.begin(), beats.end(), [&](double b) { return std::abs(b - t) < 1e-9; }); };
    {
        const std::vector<Room> rooms{{3.1, 0, 5}, {2, 5, 0}, {1.3, 0, 0}, {4, 9, 9}, {30, 0, 9}};
        const auto by = cutsToBeat(beats, rooms);
        double t = 0, was = 0;
        for (size_t i = 0; i < rooms.size(); ++i) {
            const double length = lengthOf(rooms[i], by[i]);
            t += length, was += rooms[i].length;
            if (i < 4) {
                check(onBeat(t), QString("cut %1 at %2 is on a beat").arg(i).arg(t));
                near(t, was, i == 2 ? 0.51 : 0.2501, "not far from where it was");
            }
            check(by[i].before <= rooms[i].before + 1e-9 && by[i].after <= rooms[i].after + 1e-9, "never more than the clip has");
        }
        near(by[0].before, 0, 0, "a section keeps the moment it begins with");
        check(by[4] == Nudge{}, "a cut long after the music stays");
        const auto again = cutsToBeat(beats, {{lengthOf(rooms[0], by[0]), 0, 5}, {lengthOf(rooms[1], by[1]), 5, 0}});
        check(std::abs(again[0].after) < 1e-9 && std::abs(again[1].after) < 1e-9, "nothing to do twice");
    }
    {
        const std::vector<Room> rooms{{3, 1, 1}, {1, 4, 0}, {2, 0, 4}, {0.7, 0, 0.4}, {5, 0, 0}};
        const auto by = evenSections(beats, rooms, 4);
        const double want[] = {2.25, 2, 2, 1, 2};  // the first also has what comes before the beat; the fourth has footage for two beats
        for (size_t i = 0; i < rooms.size(); ++i) near(lengthOf(rooms[i], by[i]), want[i], 1e-9, QString("section %1").arg(i));
        near(by[0].before, by[0].after, 1e-9, "cut at both ends alike");
        check(by[1].after == 0 && by[2].before == 0, "from the end that has footage");
        check(evenSections({}, rooms, 4)[0] == Nudge{} && cutsToBeat({}, rooms)[0] == Nudge{}, "nothing without a beat");
    }
    {
        const auto to = movesToBeat(beats, {0.02, 1.1, 3.4, 5.1, 5.2, 5.3, 9.0, 30}, 0, 31);
        const std::vector<double> want{0.02, 1.25, 3.25, 5.1, 5.2, 5.3, 9.0, 30};
        for (size_t i = 0; i < want.size(); ++i) near(to[i], i == 6 ? to[6] : want[i], 1e-9, QString("keyframe %1").arg(i));
        near(std::abs(to[6] - 9), 0.25, 1e-9, "to either side when it is in the middle");
    }
}

static void timeline(const QString& still, const QString& moving) {
    QQuickWindow window;
    window.resize(640, 360);
    auto* view = new SphereView(window.contentItem());
    view->setSize({640, 360});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Session session;
    Player& player = session.player;
    Project& project = session.project;
    Rhythm& rhythm = session.rhythm;
    player.setView(view);
    QTemporaryDir dir;
    const QString tune = dir.filePath("tune.wav");
    const double beat = 0.4;
    writeWav(tune.toStdU16String(), 48000 * 20, [&](int64_t i) { return int16_t(std::clamp(band(double(i) / 48000, 0.2, beat), -1.0, 1.0) * 28000); });

    project.openAll({QUrl::fromLocalFile(still), QUrl::fromLocalFile(moving)});
    check(QTest::qWaitFor([&] { return project.media().size() == 2 && project.facts(project.state().media[0].clip).usable() && project.facts(project.state().media[1].clip).usable() && !player.loading(); }, 20000), "clips");
    project.addParts({{0, 0.5, 1.4, {}}, {1, 0.2, 1.3, {}}, {0, 1, 2.1, {}}});
    project.backToTimeline(0);
    check(QTest::qWaitFor([&] { return !player.loading() && project.sectionIndex() == 0; }, 10000), "on the timeline");
    project.addMusic({QUrl::fromLocalFile(tune)});
    check(!rhythm.running() && !rhythm.found() && rhythm.beats().size() == 1, "nobody asked for the beat yet");
    check(QTest::qWaitFor([&] { return project.soundOf(0) != nullptr; }, 10000), "music is read");
    project.setMusic(0, {{"beat", true}});
    check(rhythm.running(), "listens");
    check(QTest::qWaitFor([&] { return rhythm.found(); }, 60000), "finds the beat " + rhythm.problem());
    check(!rhythm.running(), "and is done");
    near(rhythm.tempo(), 150, 1.5, "tempo");
    check(rhythm.perBar() == 4, "four in a bar");
    const auto beats = [&] {
        std::vector<double> t;
        for (const auto& v : rhythm.beats()[0].toMap()["times"].toList()) t.push_back(v.toDouble());
        return t;
    };
    near(rhythm.snap(1.03, 0.1), 1.0, 0.035, "holds on to a beat");
    near(rhythm.snap(1.2, 0.05), 1.2, 0, "but not from afar");
    near(rhythm.snap(1.03, 0.1, 0), 1.03, 0, "nor to its own beat");
    project.setMusic(0, {{"start", 0.1}});
    near(rhythm.snap(1.13, 0.1), 1.1, 0.035, "beats move with the music");
    project.setMusic(0, {{"start", 0}, {"from", 0.4}});
    near(rhythm.snap(1.03, 0.1), 1.0, 0.035, "and with what is left out");
    project.setMusic(0, {{"from", 0}});

    const auto onBeat = [&](double t) { return std::abs(rhythm.snap(t, 0.3) - t) < 1e-4; };
    const double was = project.timelineLength();
    rhythm.moveCuts(false);
    for (int i = 0; i < 3; ++i) check(onBeat(project.onTimelineOf(i, project.endOfSection(i))), QString("cut %1 is on a beat").arg(i));
    near(project.timelineLength(), was, beat, "about as long as before");
    check(rhythm.message().contains("3"), rhythm.message());
    project.undo();
    near(project.timelineLength(), was, 1e-9, "one undo takes it back");

    // At twice the speed the second section needs twice the footage.
    project.goTo(1.2);
    check(QTest::qWaitFor([&] { return !player.loading() && project.sectionIndex() == 1; }, 10000), "second section");
    project.setSpeed(2, 2);
    rhythm.evenSections(2, false);
    const auto b = beats();
    near(project.onTimelineOf(0, project.endOfSection(0)), b[1], 1e-4, "the first cut is two beats in");
    near(project.onTimelineOf(1, project.endOfSection(1)), b[3], 1e-4, "the next two more, at another speed");
    near(project.timelineLength(), b[5], 1e-4, "and the end");
    const auto& s = project.state().sections[1];
    near(project.endOfSection(1) - s.trimStart, (b[3] - b[1]) * 2, 1e-4, "twice the footage");

    // Keyframes.
    CameraTrack track;
    const double at = project.inClip(b[2] + 0.09), end = project.inClip(b[3] - 0.02);
    track.insert({s.trimStart, {10, 0}});
    track.insert({at, {40, 0}});
    track.insert({end, {80, 0}});
    project.setTrack(track);
    rhythm.moveKeyframes();
    const auto& keys = project.state().sections[1].track.keys;
    near(project.onTimelineOf(1, keys[1].time), b[2] + 0.09, 1e-6, "a keyframe close to the next stays");
    track.keys.pop_back();
    project.setTrack(track);
    rhythm.moveKeyframes();
    const auto& fewer = project.state().sections[1].track.keys;
    check(fewer.size() == 2 && fewer[0].time == s.trimStart, "the one at the start stays");
    near(project.onTimelineOf(1, fewer[1].time), b[2], 1e-4, "the other goes to the beat");
    check(rhythm.message().startsWith("One"), rhythm.message());

    // It is saved, and found again after opening.
    project.setMusic(0, {{"beatRate", -1}, {"beatShift", 1}});
    near(rhythm.tempo(), 75, 1, "half as many");
    check(rhythm.perBar() == 2, "two in a bar");
    const QUrl file = QUrl::fromLocalFile(dir.filePath("a.360project"));
    check(project.saveAs(file), "saved");
    Session other;
    other.player.setView(view);
    other.project.open(file);
    check(QTest::qWaitFor([&] { return other.rhythm.beats().size() == 1 && !other.rhythm.beats()[0].toMap()["times"].toList().isEmpty(); }, 60000), "the beat is back");
    check(other.project.state().music == project.state().music && other.rhythm.beats() == rhythm.beats(), "and the same");
    project.setMusic(0, {{"beat", false}});
    check(!rhythm.found() && beats().empty(), "gone when it isn't wanted");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    if (argc == 4) {  // by hand: what is heard in a piece of music
        std::string error;
        const auto sound = SoundFile::read(std::filesystem::path(QString(argv[3]).toStdU16String()), false, error);
        const auto beats = sound ? findBeats(*sound, model(), false, [](double) {}, error) : std::nullopt;
        if (!beats) return std::puts(error.c_str()), 1;
        std::printf("%.2f beats a minute\n", beats->tempo());
        for (size_t i = 0; i < beats->times.size(); ++i) std::printf("%.3f%s\n", beats->times[i], beats->first[i] ? " bar" : "");
        return 0;
    }
    reading();
    fitting();
    finder();
    timeline(argv[1], argv[2]);
    std::puts(failures ? "FAILED" : "OK");
    return failures ? 1 : 0;
}
