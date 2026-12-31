// Taking wind and noise out of a sound: on its own, while playing, and in an export. Voices are from LibriSpeech (see
// test_speech); wind and engine are made here. The real model comes from tools/get_tracker.py.
#include "Wav.h"
#include "clean/SoundCleaner.h"
#include "export/ExportJob.h"
#include "media/SoundFile.h"
#include "project/Project.h"

#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>

using namespace e360;

static int failures = 0;
#define CHECK(ok, ...) do { if (!(ok)) { ++failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Mono = std::vector<double>;
constexpr double kPi = std::numbers::pi;

static Mono left(const std::vector<int16_t>& s) {
    Mono out(s.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) out[i] = s[i * 2];
    return out;
}
static double level(const Mono& s, size_t from = 0) {
    double sum = 1e-9;
    for (size_t i = from; i < s.size(); ++i) sum += s[i] * s[i];
    return std::sqrt(sum / double(std::max<size_t>(1, s.size() - from)));
}
static double decibels(double ratio) { return 20 * std::log10(ratio); }
static Mono scaled(Mono s, double to) {
    const double by = to / level(s);
    for (double& v : s) v *= by;
    return s;
}
static Mono sum(const Mono& a, const Mono& b) {
    Mono out(std::min(a.size(), b.size()));
    for (size_t i = 0; i < out.size(); ++i) out[i] = a[i] + b[i];
    return out;
}
// How far `wanted` stands above everything else in `got`, in decibels. The first second is left to settle.
static double clearness(const Mono& wanted, const Mono& got) {
    double both = 0, own = 1e-9, rest = 1e-9;
    const size_t n = std::min(wanted.size(), got.size());
    for (size_t i = 48000; i < n; ++i) both += wanted[i] * got[i], own += wanted[i] * wanted[i];
    for (size_t i = 48000; i < n; ++i) rest += std::pow(got[i] - both / own * wanted[i], 2);
    return 10 * std::log10(both * both / own / rest);
}

// Turbulence on a microphone: strongest at the bottom, coming in gusts.
static Mono windSound(size_t n, unsigned seed) {
    std::mt19937 dice(seed);
    std::normal_distribution<double> any;
    Mono out(n);
    double a = 0, b = 0, gust = 0.6, to = 0.6;
    for (size_t i = 0; i < n; ++i) {
        if (i % 12000 == 0) to = 0.25 + 0.75 * double(dice() % 1000) / 1000;
        gust += (to - gust) / 6000;
        a += (any(dice) - a) * 0.012, b += (a - b) * 0.05;
        out[i] = b * gust;
    }
    return out;
}
static Mono engineSound(size_t n) {
    Mono out(n);
    for (size_t i = 0; i < n; ++i)
        for (int k = 1; k <= 12; ++k) out[i] += std::sin(2 * kPi * 95 * k * double(i) / 48000 + k * k) / k;
    return out;
}

static std::vector<int16_t> stereo(const Mono& l, const Mono& r) {
    std::vector<int16_t> out;
    for (size_t i = 0; i < l.size(); ++i)
        for (double v : {l[i], r[i]}) out.push_back(int16_t(std::clamp(std::lround(v), -32768L, 32767L)));
    return out;
}

static std::vector<int16_t> cleaned(const std::vector<int16_t>& in, const SoundCleaning& how, bool wait = false) {
    SoundCleaner cleaner(how);
    std::vector<int16_t> out;
    const double begin = 12.5;
    double time = 0;
    const auto take = [&](double behind) {
        const auto more = cleaner.take(time, behind);
        CHECK(std::abs(time - begin - double(out.size() / 2) / 48000) < 1e-4, "every piece follows the one before: %f", time);
        out.insert(out.end(), more.begin(), more.end());
    };
    constexpr size_t kPiece = 1601;
    for (size_t at = 0; at < in.size() / 2; at += kPiece) {
        const std::vector<int16_t> piece(in.begin() + ptrdiff_t(at * 2), in.begin() + ptrdiff_t(std::min(in.size() / 2, at + kPiece) * 2));
        cleaner.push(piece, begin + double(at) / 48000);
        take(wait ? 0 : 1);
        if (wait) CHECK(double(at + piece.size() / 2) / 48000 - double(out.size() / 2) / 48000 <= SoundCleaner::kDelay, "no later than it says");
    }
    cleaner.finish();
    take(0);
    CHECK(out.size() == in.size(), "as long as it was: %zu of %zu", out.size() / 2, in.size() / 2);
    return out;
}

static void sounds(const Mono& voice) {
    const size_t n = voice.size();
    const Mono wind = scaled(windSound(n, 1), 3000), engine = scaled(engineSound(n), 1200), other = scaled(windSound(n, 2), 3000);
    const auto alone = [](const Mono& s, const SoundCleaning& how) { return left(cleaned(stereo(s, s), how)); };

    const auto start = std::chrono::steady_clock::now();
    const Mono noWind = alone(wind, {1, 0});
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("one microphone takes %.2f of its own time\n", took / (double(n) / 48000));
    std::printf("wind alone %.1f dB, engine alone %.1f dB\n", decibels(level(noWind, 48000) / level(wind, 48000)), decibels(level(alone(engine, {1, 0}), 48000) / level(engine, 48000)));
    CHECK(level(noWind, 48000) < 0.25 * level(wind, 48000), "wind goes: %f", level(noWind, 48000) / level(wind, 48000));
    CHECK(level(alone(engine, {1, 0}), 48000) > 0.8 * level(engine, 48000), "an engine stays");
    CHECK(level(alone(engine, {0, 1}), 48000) < 0.1 * level(engine, 48000), "unless only voices are wanted");
    CHECK(clearness(voice, alone(voice, {1, 1})) > 12, "a clean voice stays as it is: %f", clearness(voice, alone(voice, {1, 1})));

    const Mono ride = sum(sum(voice, wind), engine);
    const double before = clearness(voice, ride);
    const auto both = cleaned(stereo(ride, sum(sum(voice, other), engine)), {1, 0.9}, true);
    const double after = clearness(voice, left(both)), windless = clearness(voice, alone(ride, {1, 0}));
    std::printf("voice above the rest: %.1f dB, without wind %.1f dB, voices only %.1f dB\n", before, windless, after);
    CHECK(windless > before + 5 && after > before + 9 && after > windless, "the voice comes out");
    const auto half = alone(engine, {0, 0.5});
    CHECK(std::abs(level(half, 48000) / level(engine, 48000) - 0.5) < 0.06, "half way: %f", level(half, 48000) / level(engine, 48000));

    // Sound that is missing in the middle must not move what follows.
    SoundCleaner gap({1, 0});
    double time = 0;
    gap.push(std::vector<int16_t>(9600 * 2, 0), 0);
    std::vector<int16_t> click(9600 * 2, 0);
    for (size_t i = 0; i < 200; ++i) click[i] = int16_t(20000 * std::sin(double(i / 2) * 0.6));
    gap.push(click, 1);
    gap.finish();
    const Mono g = left(gap.take(time, 0));
    const auto loudest = size_t(std::max_element(g.begin(), g.end()) - g.begin());
    CHECK(g.size() == 57600 && loudest > 47990 && loudest < 48110, "in its place after a gap: %zu", loudest);
}

// The clip's sound, played and exported.
static void inClip(size_t samples) {
    QTemporaryDir folder;
    const auto file = [&](const char* name) { return std::filesystem::path(folder.filePath(name).toStdU16String()); };
    // A film of three seconds with wind in it.
    const Mono wind = scaled(windSound(samples, 5), 3000);
    std::string error;
    {
        WriterOptions o;
        o.width = 640, o.height = 360, o.fps = {30, 1}, o.codec = VideoCodec::H264, o.encoder = "mpeg4", o.sound = true;
        auto w = VideoWriter::open(file("ride.mp4"), o, error);
        CHECK(w, "%s", error.c_str());
        if (!w) return;
        const std::vector<uint8_t> grey(640 * 360 * 3 / 2, 128);
        const auto sound = stereo(wind, wind);
        bool ok = true;
        for (int i = 0; i < 90 && ok; ++i) ok = w->writePicture(grey.data(), error) && w->writeSound(sound.data() + i * 3200, 1600, error);
        CHECK(ok && w->finish(error), "%s", error.c_str());
    }
    const auto soundOf = [&](const std::filesystem::path& p) {
        const std::atomic<bool> no{false};
        const auto s = SoundFile::read(p, no, error);
        CHECK(s, "%s", error.c_str());
        return s ? left(s->samples) : Mono();
    };
    std::unique_ptr<QOffscreenSurface> surface;
#ifndef Q_OS_WIN
    surface = std::make_unique<QOffscreenSurface>();
    surface->create();
#endif
    const auto exported = [&](std::vector<ExportPart> parts, const char* name) {
        ExportSettings s;
        s.parts = std::move(parts);
        s.output = file(name);
        s.width = 320, s.height = 180, s.codec = VideoCodec::H264, s.encoder = "mpeg4";
        const std::atomic<bool> no{false};
        const auto r = runExport(s, surface.get(), no, [](int64_t, int64_t, const std::string&) {});
        CHECK(r.ok, "%s", r.error.c_str());
        return soundOf(s.output);
    };
    ExportPart plain;
    plain.clip = file("ride.mp4");
    plain.start = 0.5, plain.end = 2.5;
    ExportPart clean = plain;
    clean.clean = {1, 0};
    const Mono as = exported({plain}, "plain.mp4"), out = exported({clean}, "clean.mp4");
    CHECK(as.size() > 90000 && std::abs(double(as.size()) - double(out.size())) < 2100, "no sound is lost: %zu and %zu", as.size(), out.size());
    CHECK(level(out, 24000) < 0.3 * level(as, 24000), "less wind in the export: %f", level(out, 24000) / level(as, 24000));
    ExportPart fast = clean;
    fast.speed = {2, 2};
    const Mono mixed = exported({plain, clean, fast}, "mixed.mp4");
    CHECK(std::abs(double(mixed.size()) / 48000 - 5) < 0.06, "three parts: %f s", double(mixed.size()) / 48000);

    // The player hands on the same.
    QQuickWindow window;
    window.resize(320, 180);
    auto* view = new SphereView(window.contentItem());
    view->setSize({320, 180});
    window.show();
    CHECK(QTest::qWaitForWindowExposed(&window), "a window");
    Player player;
    player.setView(view);
    Project project(&player);
    project.openAsVideo(QUrl::fromLocalFile(folder.filePath("ride.mp4")));
    CHECK(QTest::qWaitFor([&] { return player.loaded() && player.settled(); }, 10000), "opens");
    const auto played = [&] {
        project.goTo(0.5);
        CHECK(QTest::qWaitFor([&] { return player.settled(); }, 5000), "goes there");
        player.play();
        CHECK(QTest::qWaitFor([&] { return player.position() > 1.6 || !player.playing(); }, 15000), "plays");
        const Mono heard = left(player.audio().peek(1.0, 24000));
        player.pause();
        return heard;
    };
    const double loud = level(played());
    project.setSetting("clean.wind", 1.0);
    const double quiet = level(played());
    CHECK(loud > 1000 && quiet < 0.35 * loud, "less wind while playing: %f and %f", loud, quiet);
    project.undo();
    CHECK(level(played()) > 0.9 * loud, "and back with undo");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 5) return 2;
    setVoiceModel(std::filesystem::path(argv[4]) / "voice.onnx");
    const std::atomic<bool> no{false};
    std::string error;
    const auto speech = SoundFile::read(E360_SPEECH_SOUND, no, error);
    CHECK(speech, "%s", error.c_str());
    if (!speech) return 1;
    Mono voice = left(speech->samples);
    voice.resize(5 * 48000);
    voice = scaled(voice, 2500);
    sounds(voice);
    inClip(5 * 48000);
    std::printf(failures ? "%d failures\n" : "clean: all passed\n", failures);
    return failures != 0;
}
