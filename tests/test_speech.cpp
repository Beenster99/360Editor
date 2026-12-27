// Finding speech in noise, planning the shots, and the keyframes they become; then all of it as the person uses it.
#include "Wav.h"
#include "media/SoundFile.h"
#include "speech/VoiceSwitch.h"

#include <QFile>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <random>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

static double turned(double a, double b) { return std::abs(std::remainder(a - b, 360.0)); }

static void plans() {
    const TurnSettings usual;
    // A cough is not speech, and a breath doesn't end it.
    Heard heard(600, 0);
    const auto say = [&](double from, double to) { for (int i = int(from * 10); i < int(to * 10); ++i) heard[size_t(i)] = 200; };
    say(5, 5.2), say(10, 12), say(12.3, 14), say(30, 33);
    const auto found = speechIn(heard, 0.5);
    check(found.size() == 2 && std::abs(found[0].start - 10) < 0.01 && std::abs(found[0].end - 14) < 0.01, "stretches of speech");
    for (int i = 400; i < 440; ++i) heard[size_t(i)] = 60;
    check(speechIn(heard, 0.5).size() == 2 && speechIn(heard, 1).size() == 3, "sensitivity");

    const auto shots = planShots(found, 0, 60, 1, usual);
    check(shots.size() == 5, QString("%1 shots").arg(shots.size()));
    check(shots[1].view == Shot::kSpeaker && std::abs(shots[1].start - (10 - usual.before)) < 0.01 && shots[2].view == 0, "turns before the first word and back");
    check(planShots({{10, 12}, {14, 16}}, 0, 60, 1, usual).size() == 3, "a short pause keeps the speaker");
    check(planShots({{1, 2}}, 0, 60, 1, usual).front() == Shot{Shot::kSpeaker, 0}, "no glance at the road before early speech");
    check(planShots({}, 3, 60, 1, usual) == std::vector<Shot>{{0, 3}}, "silence is one view");
    const auto many = planShots({{30, 40}}, 0, 100, 3, usual);
    for (size_t i = 0; i + 1 < many.size(); ++i) {
        check(many[i + 1].start - many[i].start >= usual.shortest - 1e-6, "no shot is too short");
        check(many[i].view != many[i + 1].view, "every shot is another view");
    }
    check(many.size() >= 7, "long silences change view");
    // Whatever is said when, shots stay in order and long enough.
    std::mt19937 dice(4);
    for (int round = 0; round < 300; ++round) {
        std::vector<Speech> words;
        for (double t = dice() % 80 / 10.0; t < 70; t += 0.6 + dice() % 90 / 10.0) {
            const double end = t + 0.3 + dice() % 60 / 10.0;
            words.push_back({t, end});
            t = end;
        }
        const auto s = planShots(words, 5, 60, 1 + int(dice() % 3), usual);
        bool good = !s.empty() && s.front().start == 5;
        for (size_t i = 0; i + 1 < s.size(); ++i) good = good && s[i + 1].start - s[i].start >= usual.shortest - 1e-6;
        check(good && 60 - s.back().start >= usual.shortest - 1e-6, QString("round %1").arg(round));
    }
}

static void keyframes() {
    TurnSettings how;
    Aim me, road;
    me.pose = {170, 10, 0, 70, 0};
    me.body = {std::sin(170 * M_PI / 180) * std::cos(10 * M_PI / 180), std::cos(170 * M_PI / 180) * std::cos(10 * M_PI / 180), std::sin(10 * M_PI / 180)};
    me.onCamera = true;
    const std::vector<Shot> shots{{0, 0}, {Shot::kSpeaker, 10}, {0, 20}};
    auto track = directShots(shots, 30, 1.0 / 30, me, {road}, how, nullptr, {});
    check(track.keys.size() == 5, QString("%1 keyframes on a still camera").arg(track.keys.size()));
    check(track.at(9.9) == road.pose && track.at(25) == road.pose, "the road");
    check(turned(track.at(15).yaw, 170) < 0.1 && std::abs(track.at(15).pitch - 10) < 0.1 && track.at(15).fov == 70, "the speaker");
    check(track.at(10.6).yaw > 40 && track.at(10.6).yaw < 130, "sweeps in between");

    // A bike going round a bend, leaning into it, with the view kept facing one way: the rider must stay in the middle.
    std::vector<double> times;
    std::vector<Stabilizer::Attitude> attitudes;
    for (int i = 0; i <= 900; ++i) {
        const double t = i / 30.0, heading = -t * 6 * M_PI / 180, lean = 25 * std::sin(t / 3) * M_PI / 180;
        times.push_back(t);
        const double a = std::cos(heading / 2), b = std::sin(heading / 2), c = std::cos(lean / 2), d = std::sin(lean / 2);
        attitudes.push_back({a * c, b * d, a * d, b * c});  // heading about up, then lean about forwards
    }
    const auto motion = Stabilizer::fromAttitudes(times, attitudes);
    StabilizeSettings steady;
    for (const bool lock : {false, true}) {
        steady.lockDirection = lock;
        for (const double turn : {1.2, 0.0}) {
            how.turn = turn;
            Aim ahead = road;
            ahead.onCamera = lock;
            track = directShots(shots, 30, 1.0 / 30, me, {ahead}, how, motion.get(), steady);
            double worst = 0;
            for (double t = 10 + turn; t < 19.9; t += 0.1) {
                const auto r = motion->bodyFromView(t, steady);
                const auto m = poseMatrix(track.at(t));
                double dot = 0;
                for (size_t i = 0; i < 3; ++i) dot += me.body[i] * (r[i * 3] * m[1] + r[i * 3 + 1] * m[4] + r[i * 3 + 2] * m[7]);
                worst = std::max(worst, std::acos(std::min(1.0, dot)) * 180 / M_PI);
            }
            std::printf("lock %d, turn %.1f: %zu keyframes, rider %.1f degrees off at worst\n", lock, turn, track.keys.size(), worst);
            check(worst < 5, "the rider stays in the middle");
            check(track.keys.size() < 40, "few enough keyframes to edit");
        }
        if (!lock) check(track.at(5) == road.pose, "the road view stays put");
    }
}

static void listening(const QString& speech, const QString& folder) {
    std::atomic<bool> cancel{false};
    std::string error;
    const auto voice = SoundFile::read(speech.toStdString(), cancel, error);
    check(voice != nullptr, "the test's speech");
    QFile file(":/speech/silero_vad_16k.onnx");
    check(file.open(QIODevice::ReadOnly), "the model");
    const QByteArray model = file.readAll();
    if (!voice || model.isEmpty()) return;
    // Sentences at 6, 14 and 22 seconds in 30 seconds of wind: rumble in gusts, hiss, and the beat of an engine.
    const auto place = [&](int64_t i) -> double {
        const int64_t each = 4 * SoundFile::kRate, gap = 8 * SoundFile::kRate, k = i - 6 * SoundFile::kRate;
        if (k < 0 || k / gap > 2 || k % gap >= each) return 0;
        return voice->samples[size_t(std::min((k / gap) * each + k % gap, voice->length() - 1)) * 2] / 32768.0;
    };
    double power = 0;
    int64_t spoken = 0;
    for (int64_t i = 0; i < 30 * SoundFile::kRate; ++i)
        if (const double v = place(i); v != 0) power += v * v, ++spoken;
    const double loud = std::sqrt(power / double(spoken));
    for (const double noise : {0.0, 1.0, 1.4}) {  // how much louder the noise is than the voice
        std::mt19937 dice(1);
        const auto hiss = [](std::mt19937& d) { double sum = -6; for (int k = 0; k < 12; ++k) sum += double(d()) / 4294967296.0; return sum; };  // the same everywhere
        double low = 0, gust = 1, aim = 1;
        std::vector<double> bed(size_t(30 * SoundFile::kRate));
        double sum = 0;
        for (size_t i = 0; i < bed.size(); ++i) {
            const double x = hiss(dice);
            low += 0.01 * (x - low);
            if (i % 9600 == 0) aim = std::exp(0.5 * hiss(dice));
            gust += 0.0005 * (aim - gust);
            const double t = double(i) / SoundFile::kRate;
            double engine = 0;
            for (int h = 1; h < 12; ++h) engine += std::sin(2 * M_PI * 62 * h * t + h * h) / h;
            bed[i] = gust * (12 * low + 0.08 * x) + 0.25 * engine;
            sum += bed[i] * bed[i];
        }
        const double level = noise * loud / std::sqrt(sum / double(bed.size()));
        const auto name = (folder + "/wind.wav").toStdString();
        writeWav(name, int64_t(bed.size()), [&](int64_t i) { return int16_t(std::clamp((place(i) + level * bed[size_t(i)]) * 12000, -32000.0, 32000.0)); });
        double most = 0;
        QElapsedTimer clock;
        clock.start();
        const auto heard = findSpeech(name, {model.constData(), size_t(model.size())}, cancel, [&](double p) { most = p; }, error);
        check(heard.has_value(), QString::fromStdString(error));
        if (!heard) return;
        const auto words = speechIn(*heard, 0.5);
        std::printf("noise %.1f times the voice, %lld ms:", noise, static_cast<long long>(clock.elapsed()));
        for (const auto& w : words) std::printf(" %.1f-%.1f", w.start, w.end);
        std::printf("\n");
        int hit = 0, wrong = 0;
        for (const auto& w : words) wrong += !(w.end > 6 && std::fmod(w.start - 5.7, 8) < 4 && w.start > 5.5);
        for (double at : {6.0, 14.0, 22.0})
            hit += std::any_of(words.begin(), words.end(), [&](const Speech& w) { return w.start > at - 0.5 && w.start < at + 1 && w.end < at + 4; });
        check(hit == 3 && wrong == 0, "finds the three sentences and nothing else");
        check(heard->size() >= 298 && heard->size() <= 302 && most > 0.9, "listens to all of it");
    }
    cancel = true;
    check(!findSpeech((folder + "/wind.wav").toStdString(), {model.constData(), size_t(model.size())}, cancel, [](double) {}, error) && error.empty(), "stops quietly");
    cancel = false;
    check(!findSpeech((folder + "/none.wav").toStdString(), {model.constData(), size_t(model.size())}, cancel, [](double) {}, error) && !error.empty(), "says when it can't");
}

static void wholeThing(const QString& clip) {
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Player player;
    player.setView(view);
    Project project(&player);
    VoiceSwitch voice(&player, &project);
    project.open(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return voice.ready() && view->shown(); }, 20000), "clip opens");
    if (!voice.ready()) return;
    voice.make();
    check(project.keyCount() == 0, "nothing to make yet");
    voice.listen();
    check(voice.running(), "listens");
    check(QTest::qWaitFor([&] { return !voice.running(); }, 30000) && !voice.failed() && voice.heard(), "has listened: " + voice.message());
    check(voice.count() == 0 && voice.stretches().isEmpty(), "a tone is not speech");

    // Pretend someone spoke in the middle.
    const double length = player.duration();
    Heard heard(size_t(length / kHeardStep), 0);
    for (size_t i = heard.size() * 4 / 10; i < heard.size() * 6 / 10; ++i) heard[i] = 255;
    voice.set("heard", QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(heard.data()), qsizetype(heard.size())).toBase64()));
    voice.set("shortest", length / 6);
    voice.set("turn", length / 20);
    voice.set("before", length / 20);
    check(voice.count() == 1 && voice.stretches().size() == 1, "one stretch");
    view->setYaw(150);
    voice.speakerHere();
    check(voice.speaker() == "Back right", voice.speaker());
    view->setYaw(-90);
    voice.addOther();
    check(voice.others() == QStringList{"Forwards", "Left"}, voice.others().join(','));
    voice.removeOther(1);
    voice.removeOther(0);
    check(voice.others() == QStringList{"Forwards"}, "one view always stays");
    voice.make();
    const int made = project.keyCount();
    check(made >= 4 && !voice.message().isEmpty(), QString("%1 keyframes").arg(made));
    const auto camera = project.camera();
    check(turned(camera(length / 2).yaw, 150) < 1 && std::abs(camera(length * 0.05).yaw) < 1 && std::abs(camera(length * 0.95).yaw) < 1, "turns to the speaker and back");
    project.undo();
    check(project.keyCount() == 0 && voice.message().isEmpty(), "one undo takes it all back");
    voice.toggle(length / 2);
    check(voice.count() == 0 && voice.stretches().size() == 1, "left out");
    voice.toggle(length / 2);
    check(voice.count() == 1, "taken back");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    QTemporaryDir folder;
    plans();
    keyframes();
    listening(E360_SPEECH_SOUND, folder.path());
    wholeThing(argv[1]);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
