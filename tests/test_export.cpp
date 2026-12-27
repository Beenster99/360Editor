// Exports the synthetic clip and reads the result back: right size, length, colours, camera moves and sound.
#include "Wav.h"
#include "titles/Title.h"
#include "export/Exporter.h"
#include "export/FrameRenderer.h"
#include "render/Layer.h"

#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

using namespace e360;

static int failures = 0;
#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            ++failures;                                               \
            std::printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                 \
            std::printf("\n");                                        \
        }                                                             \
    } while (0)

// The scene's Y, Cb, Cr codes in a direction (tools/make_test_osv.py), or false close to a grid line.
static bool expected(const double (&d)[3], double (&yuv)[3], double margin) {
    const double lon = std::atan2(d[0], d[1]) * 180 / M_PI, lat = std::asin(std::clamp(d[2], -1.0, 1.0)) * 180 / M_PI;
    const auto near30 = [](double v) { return std::abs(std::remainder(v, 30.0)); };
    if (near30(lat) < margin || near30(lon) * std::cos(lat * M_PI / 180) < margin) return false;
    const double r = 0.5 + 0.35 * d[0], g = 0.5 + 0.35 * d[1], b = 0.5 + 0.35 * d[2];
    const double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    yuv[0] = 16 + 219 * y;
    yuv[1] = 128 + 224 * (b - y) / 1.8556;
    yuv[2] = 128 + 224 * (r - y) / 1.5748;
    return true;
}

static void checkPicture(const Picture& p, const CameraPose& pose, double time, double margin = 3) {
    const auto m = poseMatrix(pose);
    const double half = std::tan(pose.fov * M_PI / 360) * 9 / 16;
    const int w = p.width(), h = p.height();
    int compared = 0;
    double worst = 0;
    for (int py = 6; py < h - 6; py += 14)
        for (int px = 6; px < w - 6; px += 14) {
            const double x = (2.0 * (px + 1) / w - 1) * half * w / h, z = (1 - 2.0 * (py + 1) / h) * half;
            const double n = std::sqrt(x * x + 1 + z * z), c[3] = {x / n, 1 / n, z / n};
            double d[3], want[3];
            for (size_t i = 0; i < 3; ++i) d[i] = m[i * 3] * c[0] + m[i * 3 + 1] * c[1] + m[i * 3 + 2] * c[2];
            if (!expected(d, want, margin)) continue;
            const auto read = [&](int plane, int x_, int y_) {
                const uint8_t* row = p.plane(plane) + ptrdiff_t(y_) * p.stride(plane);
                return p.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[x_] >> 6) / 4 : double(row[x_]);
            };
            const double got[3] = {read(0, px, py), read(1, px / 2 * 2, py / 2), read(1, px / 2 * 2 + 1, py / 2)};
            for (int i = 0; i < 3; ++i) worst = std::max(worst, std::abs(got[i] - want[i]));
            ++compared;
        }
    std::printf("  %.3f s: %d points, worst difference %.1f of 255\n", time, compared, worst);
    CHECK(compared > 300 && worst <= 9, "picture at %f does not match the scene", time);
}

static double loudness(const std::vector<int16_t>& s) {
    double sum = 0;
    for (int16_t v : s) sum += double(v) * v;
    return s.empty() ? 0 : std::sqrt(sum / double(s.size()));
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    const std::filesystem::path clip = argv[1];
    QTemporaryDir dir;
    // A name with letters outside the local alphabet must work too.
    const auto file = [&](const char16_t* name) { return std::filesystem::path(dir.path().toStdU16String()) / name; };
    std::unique_ptr<QOffscreenSurface> surface;
#ifndef Q_OS_WIN
    surface = std::make_unique<QOffscreenSurface>();
    surface->create();
#endif
    std::atomic<bool> cancel = false;
    const auto quiet = [](int64_t, int64_t, const std::string&) {};

    // Exports use whichever real encoder this machine has. A build machine may have none; MPEG-4 is in every FFmpeg,
    // and good enough to check the rest.
    std::string encoder = "mpeg4";
    VideoCodec use = VideoCodec::H264;
    for (VideoCodec codec : {VideoCodec::H265, VideoCodec::H264}) {
        WriterOptions o;
        o.codec = codec;
        std::string error;
        auto w = VideoWriter::open(file(u"probe.mp4"), o, error);
        std::printf("4K %s: %s\n", codec == VideoCodec::H264 ? "H.264" : "H.265", w ? w->encoderName().c_str() : error.c_str());
        if (w) {
            encoder.clear();
            use = codec;
        }
        if (!w) CHECK(!error.empty(), "a missing encoder must explain itself");
    }
    // As in the app, where every export has a thread of its own.
    const auto exportNow = [&](const ExportSettings& s, const ExportProgress& progress) {
        ExportResult r;
        std::thread([&] { r = runExport(s, surface.get(), cancel, progress); }).join();
        return r;
    };

    // ---- a moving camera, a trimmed range, every shape ----
    const CameraPath path = [](double t) { return CameraPose{t * 60 - 60, t * 10, t * 5, 80, 0}; };
    struct { const char16_t* name; int w, h; double fps, start, end; int frames; } runs[] = {
        {u"wide é 日本.mp4", 1280, 720, 0, 0, 0, 90},
        {u"tall.mp4", 720, 1280, 0, 0.5, 1.5, 30},
        {u"square60.mp4", 720, 720, 60, 1, 2, 60},
        {u"film.mp4", 1280, 720, 24000 / 1001.0, 0, 2, 48}};
    for (const auto& run : runs) {
        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = clip;
        s.output = file(run.name);
        s.parts[0].camera = path;
        s.width = run.w;
        s.height = run.h;
        s.fps = run.fps;
        s.parts[0].start = run.start;
        s.parts[0].end = run.end;
        s.bitRate = 40'000'000;
        s.codec = use;
        s.encoder = encoder;
        std::printf("%dx%d\n", run.w, run.h);
        const ExportResult r = exportNow(s, quiet);
        CHECK(r.ok && r.warning.empty(), "%s%s", r.error.c_str(), r.warning.c_str());
        if (!r.ok) continue;
        std::printf("  by %s\n", r.encoder.c_str());
        std::string error;
        auto back = ClipReader::open(s.output, {}, error);
        CHECK(back, "%s", error.c_str());
        if (!back) continue;
        const double fps = run.fps > 0 ? run.fps : 30, length = run.frames / fps;
        CHECK(back->info().width == run.w && back->info().height == run.h, "size");
        CHECK(std::abs(back->info().fps - fps) < 0.01, "%f fps", back->info().fps);
        CHECK(back->info().hasAudio, "no sound");
        std::vector<int16_t> sound;
        double at = 0, soundStart = -1;
        int n = 0;
        while (auto f = back->next()) {
            CHECK(std::abs(f->time - n / fps) < 0.002, "frame %d is at %f", n, f->time);
            const double t = run.start + n / fps;
            if (n % 20 == 0) checkPicture(*f->picture[0], path(t), t);
            auto more = back->takeAudio(at);
            if (soundStart < 0 && !more.empty()) soundStart = at;
            sound.insert(sound.end(), more.begin(), more.end());
            ++n;
        }
        auto rest = back->takeAudio(at);
        sound.insert(sound.end(), rest.begin(), rest.end());
        CHECK(n == run.frames, "%d frames, expected %d", n, run.frames);
        CHECK(std::abs(soundStart) < 0.03, "sound starts at %f", soundStart);
        CHECK(std::abs(double(sound.size()) / 2 / ClipReader::kAudioRate - length) < 0.05, "%zu samples of sound", sound.size() / 2);
        CHECK(loudness(sound) > 500, "the sound is silent (%f)", loudness(sound));
    }

    // ---- stabilised: the motion clip's camera turns and shakes, and the locked view must not ----
    {
        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = argv[2];
        s.output = file(u"steady.mp4");
        s.width = 1280;
        s.height = 720;
        s.bitRate = 40'000'000;
        s.codec = use;
        s.encoder = encoder;
        std::string error;
        s.parts[0].stabilizer = Stabilizer::load(s.parts[0].clip, CameraModel::Osmo360II, error);
        s.parts[0].stabilize = {false, true, true};
        CHECK(s.parts[0].stabilizer, "%s", error.c_str());
        std::printf("stabilised\n");
        const ExportResult r = exportNow(s, quiet);
        CHECK(r.ok, "%s", r.error.c_str());
        auto back = ClipReader::open(s.output, {}, error);
        CHECK(back, "%s", error.c_str());
        for (int n = 0; back; ++n) {
            auto f = back->next();
            if (!f) break;
            if (n % 15 == 0) checkPicture(*f->picture[0], {}, f->time, 5);  // its small pictures blur the lines more
        }
    }

    // ---- several clips, one after the other, each with its own size, rate, camera and sound ----
    {
        // An ordinary clip: grey pictures at 25 a second and a loud tone, made here.
        const auto plain = file(u"plain.mp4");
        std::string error;
        std::thread([&] {
            WriterOptions o;
            o.codec = use;
            o.encoder = encoder;
            o.width = 640;
            o.height = 360;
            o.fps = {25, 1};
            auto w = VideoWriter::open(plain, o, error);
            const std::vector<uint8_t> grey(640 * 360 * 3 / 2, 128);
            std::vector<int16_t> tone(ClipReader::kAudioRate * 2 * 2);
            for (size_t i = 0; i < tone.size(); ++i) tone[i] = int16_t(12000 * std::sin(double(i / 2) * 0.1));
            bool ok = w != nullptr;
            for (int i = 0; ok && i < 50; ++i) ok = w->writePicture(grey.data(), error);
            ok = ok && w->writeSound(tone.data(), tone.size() / 2, error) && w->finish(error);
            CHECK(ok, "%s", error.c_str());
        }).join();
        ExportSettings s;
        s.output = file(u"several.mp4");
        s.width = 1280;
        s.height = 720;
        s.bitRate = 40'000'000;
        s.codec = use;
        s.encoder = encoder;
        s.parts.resize(4);
        s.parts[0].clip = clip;       // 0 to 0.5 s
        s.parts[0].camera = path;
        s.parts[0].start = 1;
        s.parts[0].end = 1.5;
        s.parts[1].clip = plain;      // 0.5 to 1.3 s
        s.parts[1].start = 0.4;
        s.parts[1].end = 1.2;
        s.parts[2].clip = argv[2];    // 1.3 to 2 s
        s.parts[2].start = 0;
        s.parts[2].end = 0.7;
        s.parts[2].stabilizer = Stabilizer::load(s.parts[2].clip, CameraModel::Osmo360II, error);
        s.parts[2].stabilize = {false, true, true};
        s.parts[3] = s.parts[0];      // 2 to 3 s
        s.parts[3].start = 0.2;
        s.parts[3].end = 1.2;
        std::printf("several clips\n");
        const ExportResult r = exportNow(s, quiet);
        CHECK(r.ok && r.warning.empty() && r.frames == 90, "%d frames %s%s", int(r.frames), r.error.c_str(), r.warning.c_str());
        auto back = ClipReader::open(s.output, {}, error);
        CHECK(back, "%s", error.c_str());
        std::vector<int16_t> sound;
        double at = 0;
        for (int n = 0; back; ++n) {
            const auto f = back->next();
            if (!f) break;
            const auto more = back->takeAudio(at);
            sound.insert(sound.end(), more.begin(), more.end());
            if (n == 0 || n == 14) checkPicture(*f->picture[0], path(1 + n / 30.0), f->time);
            if (n == 15 || n == 38) {
                const Picture& p = *f->picture[0];
                const uint8_t* row = p.plane(0) + ptrdiff_t(p.height() / 2) * p.stride(0);
                const int grey = p.tenBit() ? reinterpret_cast<const uint16_t*>(row)[p.width() / 2] >> 8 : row[p.width() / 2];
                CHECK(std::abs(grey - 128) < 4, "frame %d belongs to the ordinary clip, but is %d", n, grey);
            }
            if (n == 39 || n == 59) checkPicture(*f->picture[0], {}, f->time, 5);
            if (n == 60 || n == 89) checkPicture(*f->picture[0], path(0.2 + (n - 60) / 30.0), f->time);
        }
        CHECK(std::abs(double(sound.size()) / 2 / ClipReader::kAudioRate - 3) < 0.05, "%zu samples of sound", sound.size() / 2);
        // The tone is far louder than anything else, so it shows where the sound changes hands.
        const auto loud = [&](double from, double to) {
            const auto i = [&](double t) { return sound.begin() + ptrdiff_t(std::min(sound.size() / 2, size_t(t * ClipReader::kAudioRate)) * 2); };
            return loudness({i(from), i(to)});
        };
        CHECK(loud(0.55, 1.25) > 7000 && loud(0.1, 0.47) < 6000 && loud(1.33, 1.9) < 6000, "sound changes with the picture: %f %f %f",
              loud(0.1, 0.47), loud(0.55, 1.25), loud(1.33, 1.9));

        // One section turning into another: the grey clip into the scene, and the other way round.
        ExportSettings m = s;
        m.output = file(u"mixed.mp4");
        m.fps = 30;
        m.parts.resize(3);
        m.parts[0].clip = plain;                       // 0 to 1 s, and 0.2 s more beside the next
        m.parts[0].camera = nullptr;
        m.parts[0].start = 0.4;
        m.parts[0].end = 1.4;
        m.parts[1].clip = clip;                        // 1 to 2 s
        m.parts[1].camera = [](double) { return CameraPose{}; };
        m.parts[1].start = 1;
        m.parts[1].end = 2;
        m.parts[2] = m.parts[0];                       // 2 to 2.9 s, with nothing left beyond its end
        m.parts[2].start = 1.1;
        m.parts[2].end = 2;
        const auto luma = [](const Picture& p, double x, double y) {
            const uint8_t* row = p.plane(0) + ptrdiff_t(p.height() * y) * p.stride(0);
            const int i = int(p.width() * x);
            return p.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[i] >> 6) / 4 : double(row[i]);
        };
        // The scene's brightness at two places away from its lines, from the clip on its own.
        double left = 0, right = 0;
        const auto look = [&](Blend kind, auto&& each) {
            m.parts[0].in = {Blend::Black, 0.3};
            m.parts[0].out = m.parts[1].in = {kind, 0.2};
            m.parts[1].out = m.parts[2].in = {kind, 0.2};
            m.parts[2].out = {Blend::Black, 0.3};
            const ExportResult mixed = exportNow(m, quiet);
            CHECK(mixed.ok && mixed.warning.empty() && mixed.frames == 87, "%d frames %s%s", int(mixed.frames), mixed.error.c_str(), mixed.warning.c_str());
            auto in = ClipReader::open(m.output, {}, error);
            CHECK(in, "%s", error.c_str());
            std::vector<int16_t> heard;
            for (int n = 0; in; ++n) {
                const auto f = in->next();
                if (!f) break;
                const auto more = in->takeAudio(at);
                heard.insert(heard.end(), more.begin(), more.end());
                if (n == 45) left = luma(*f->picture[0], 0.3, 0.3), right = luma(*f->picture[0], 0.7, 0.3);
                each(n, *f->picture[0]);
            }
            CHECK(std::abs(double(heard.size()) / 2 / ClipReader::kAudioRate - 2.9) < 0.06, "%zu samples of sound", heard.size() / 2);
            return heard;
        };
        const auto part = [&](const std::vector<int16_t>& all_, double from, double to) {
            return loudness({all_.begin() + ptrdiff_t(from * ClipReader::kAudioRate) * 2, all_.begin() + ptrdiff_t(to * ClipReader::kAudioRate) * 2});
        };
        std::printf("one into the other\n");
        look(Blend::Dissolve, [](int, const Picture&) {});  // learns left and right
        const double l = left, g = 128;
        CHECK(std::abs(l - g) > 12, "the test needs a difference to look at (%f)", l);
        auto heard = look(Blend::Dissolve, [&](int n, const Picture& p) {
            const double t = n / 30.0, a = std::clamp((t - 0.8) / 0.4, 0.0, 1.0), b = std::clamp((t - 1.8) / 0.4, 0.0, 1.0);
            double want = g + (l - g) * (a - b);
            if (t < 0.3) want = 16 + (want - 16) * t / 0.3;
            if (t > 2.6) want = 16 + (want - 16) * (2.9 - t) / 0.3;
            CHECK(std::abs(luma(p, 0.3, 0.3) - want) < 5, "dissolve, frame %d is %f, not %f", n, luma(p, 0.3, 0.3), want);
        });
        // The tone goes on under the change, which reaches 0.2 s into the scene, and is gone after it.
        CHECK(part(heard, 0.4, 0.75) > 7000 && part(heard, 1.02, 1.08) > 4000 && part(heard, 1.3, 1.7) < 6000 && part(heard, 0, 0.05) < 1500,
              "sound: %f %f %f %f", part(heard, 0.4, 0.75), part(heard, 1.02, 1.08), part(heard, 1.3, 1.7), part(heard, 0, 0.05));
        look(Blend::Wipe, [&](int n, const Picture& p) {
            if (n == 28) CHECK(std::abs(luma(p, 0.3, 0.3) - l) < 5 && std::abs(luma(p, 0.7, 0.3) - g) < 4, "wipe: the left is new, the right is old");
            if (n == 58) CHECK(std::abs(luma(p, 0.3, 0.3) - g) < 4 && std::abs(luma(p, 0.7, 0.3) - right) < 5, "wipe back");
        });
        heard = look(Blend::White, [&](int n, const Picture& p) {
            if (n == 30) CHECK(luma(p, 0.3, 0.3) > 230, "white in the middle, not %f", luma(p, 0.3, 0.3));
            if (n == 27) CHECK(std::abs(luma(p, 0.3, 0.3) - (g + 235) / 2) < 5, "half way to white, not %f", luma(p, 0.3, 0.3));
        });
        CHECK(part(heard, 0.98, 1.02) < 1500, "quiet in the middle: %f", part(heard, 0.98, 1.02));

        // Music under everything, also under a clip without sound, and the clip's own volume.
        std::printf("music\n");
        {
            writeWav(file(u"song.wav"), 48000 * 2, [](int64_t i) { return int16_t(6000 * std::sin(i * 0.05)); });
            const std::atomic<bool> no{false};
            const auto song = SoundFile::read(file(u"song.wav"), no, error);
            CHECK(song && song->length() == 48000 * 2 && song->peaks.size() == 100, "reads a sound file: %s", error.c_str());
            ExportSettings u = m;
            u.parts.resize(1);
            u.parts[0].in = u.parts[0].out = {};
            const auto exported = [&] {
                CHECK(exportNow(u, quiet).ok, "exports");
                std::vector<int16_t> all_;
                if (auto in = ClipReader::open(u.output, {}, error))
                    while (in->next()) {
                        const auto more = in->takeAudio(at);
                        all_.insert(all_.end(), more.begin(), more.end());
                    }
                return all_;
            };
            const double own = part(exported(), 0.2, 0.8);
            u.parts[0].volume = 0.25;
            const double soft = part(exported(), 0.2, 0.8);
            CHECK(std::abs(soft / own - 0.25) < 0.03, "a quarter as loud: %f and %f", soft, own);
            u.parts[0].volume = 0;
            u.music = [song](int64_t from, int32_t* sum, int64_t count) {
                for (int64_t i = 0; i < count; ++i)
                    if (from + i >= 24000 && from + i < 24000 + song->length()) sum[i * 2] += song->samples[size_t(from + i - 24000) * 2], sum[i * 2 + 1] += song->samples[size_t(from + i - 24000) * 2];
            };
            const auto both = exported();
            CHECK(part(both, 0, 0.45) < 60 && std::abs(part(both, 0.55, 0.95) - 6000 / std::sqrt(2.0)) < 300, "music from half a second on: %f %f", part(both, 0, 0.45), part(both, 0.55, 0.95));
            const auto silent = file(u"silent.mp4");
            std::thread([&] {
                WriterOptions o;
                o.width = 640, o.height = 360, o.fps = {30, 1}, o.codec = s.codec, o.encoder = s.encoder, o.sound = false;
                auto writer = VideoWriter::open(silent, o, error);
                const std::vector<uint8_t> grey(640 * 360 * 3 / 2, 128);
                for (int i = 0; writer && i < 30; ++i) writer->writePicture(grey.data(), error);
                CHECK(writer && writer->finish(error), "%s", error.c_str());
            }).join();
            u.parts[0].clip = silent;
            u.parts[0].start = 0;
            u.parts[0].end = 1;
            const auto alone = exported();
            CHECK(std::abs(double(alone.size()) / 96000 - 1) < 0.06 && std::abs(part(alone, 0.55, 0.95) - 6000 / std::sqrt(2.0)) < 300, "music under a silent clip: %zu, %f", alone.size(), part(alone, 0.55, 0.95));
        }

        // Faster, slower and changing on the way. Every picture says by its brightness which one it is.
        std::printf("speeds\n");
        {
            const auto steps = file(u"steps.mp4");
            std::thread([&] {
                WriterOptions o;
                o.width = 640, o.height = 360, o.fps = {30, 1}, o.codec = s.codec, o.encoder = s.encoder, o.bitRate = 20'000'000;
                auto writer = VideoWriter::open(steps, o, error);
                std::vector<uint8_t> grey(640 * 360 * 3 / 2, 128);
                std::vector<int16_t> tone(size_t(ClipReader::kAudioRate) * 3 * 2);
                for (size_t i = 0; i < tone.size(); ++i) tone[i] = int16_t(12000 * std::sin(double(i / 2) * 2 * M_PI * 440 / 48000));
                for (int i = 0; writer && i < 90; ++i) {
                    std::fill_n(grey.begin(), 640 * 360, uint8_t(30 + i * 2));
                    writer->writePicture(grey.data(), error);
                }
                CHECK(writer && writer->writeSound(tone.data(), tone.size() / 2, error) && writer->finish(error), "%s", error.c_str());
            }).join();
            for (const Speed speed : {Speed{2, 2}, Speed{0.5, 0.5}, Speed{0.5, 3}}) {
                ExportSettings u = m;
                u.parts.assign(2, m.parts[0]);
                u.parts[0].clip = steps;
                u.parts[0].start = 0.5;
                u.parts[0].end = 2.5;
                u.parts[0].speed = speed;
                u.parts[0].in = {};
                u.parts[0].out = u.parts[1].in = {Blend::Dissolve, 0.1};
                u.parts[1].out = {};
                const Pace pace(0.5, 2.5, speed);
                const double lasts = pace.watched(2.5) - 0.5;
                const ExportResult r = exportNow(u, quiet);
                CHECK(r.ok && r.warning.empty() && std::abs(double(r.frames) - (lasts + 1) * 30) <= 1, "%d frames %s%s", int(r.frames), r.error.c_str(), r.warning.c_str());
                auto in = ClipReader::open(u.output, {}, error);
                double worst = 0;
                std::vector<int16_t> heard_;
                for (int n = 0; in; ++n) {
                    const auto f = in->next();
                    if (!f) break;
                    const auto more = in->takeAudio(at);
                    heard_.insert(heard_.end(), more.begin(), more.end());
                    if (n / 30.0 > lasts - 0.12) continue;
                    worst = std::max(worst, std::abs((luma(*f->picture[0], 0.5, 0.5) - 30) / 2 - pace.clip(0.5 + n / 30.0) * 30));
                }
                int crossings = 0;
                const auto from = size_t(0.1 * 48000), to = size_t((lasts - 0.2) * 48000);
                for (size_t i = from; i < to && i + 1 < heard_.size() / 2; ++i) crossings += heard_[i * 2] < 0 && heard_[i * 2 + 2] >= 0;
                const double pitch = crossings / (double(to - from) / 48000);
                std::printf("%g to %g times: pictures at most %.2f off, %.0f Hz\n", speed.start, speed.end, worst, pitch);
                CHECK(worst < 1.7, "shows the right pictures, %f", worst);
                CHECK(std::abs(pitch - 440) < 12, "keeps the pitch: %f", pitch);
                CHECK(std::abs(double(heard_.size()) / 96000 - lasts - 1) < 0.06, "sound as long as the pictures: %f", double(heard_.size()) / 96000);
            }
        }

        // Words over the picture, in the right place, coming and going.
        std::printf("a title\n");
        Title words;
        words.text = QString::fromUtf8("\u2588\u2588\u2588\u2588");  // solid, so that its brightness is known
        words.back = TitleBack::None;
        words.fade = 0.3;
        words.start = 0.2;
        words.seconds = 0.6;
        words.x = 0.1;
        words.align = -1;
        words.y = 0.25;
        words.size = 20;
        const QRectF at_ = titleBox(words, double(s.width) / s.height);
        CHECK(std::abs(at_.left() - 0.1) < 1e-6 && std::abs(at_.center().y() - 0.25) < 1e-6 && at_.width() > 0.1 && at_.width() < 0.7, "box: %f %f", at_.left(), at_.width());
        ExportSettings w = m;
        w.parts.resize(1);
        w.parts[0].in = w.parts[0].out = {};
        w.overlays = [set = std::make_shared<TitleSet>(std::vector{words})](double t, QSize size) { return set->at(t, size); };
        CHECK(exportNow(w, quiet).ok, "exports a title");
        if (auto in = ClipReader::open(w.output, {}, error)) {
            const double x = at_.center().x(), y = at_.center().y();
            for (int n = 0;; ++n) {
                const auto f = in->next();
                if (!f) break;
                const Picture& p = *f->picture[0];
                const double t = n / 30.0, strength = t < 0.199 || t > 0.799 ? 0 : std::min({1.0, (t - 0.2) / 0.3, (0.8 - t) / 0.3});
                const double want = 128 + (235 - 128) * strength;
                CHECK(std::abs(luma(p, x, y) - want) < 7, "frame %d: %f, not %f", n, luma(p, x, y), want);
                CHECK(std::abs(luma(p, x, 1 - y) - 128) < 4 && std::abs(luma(p, 0.05, y) - 128) < 4 && std::abs(luma(p, at_.right() + 0.05, y) - 128) < 4, "only there, frame %d", n);
            }
        }

        s.parts[1].clip = file(u"not there.mp4");
        const ExportResult bad = exportNow(s, quiet);
        CHECK(!bad.ok && bad.error.find("not there.mp4") != std::string::npos, "says which clip is the trouble: %s", bad.error.c_str());
    }

    // ---- sound that runs on past the last picture must not add pictures ----
    {
        WriterOptions o;
        o.codec = use;
        o.encoder = encoder;
        o.width = 640;
        o.height = 360;
        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = file(u"long sound.mp4");
        s.output = file(u"long sound out.mp4");
        s.width = 640;
        s.height = 360;
        s.codec = use;
        s.encoder = encoder;
        std::string error;
        std::thread([&] {
            auto w = VideoWriter::open(s.parts[0].clip, o, error);
            const std::vector<uint8_t> grey(640 * 360 * 3 / 2, 128);
            const std::vector<int16_t> tone(ClipReader::kAudioRate * 13 / 30 * 2, 1000);
            bool ok = w != nullptr;
            for (int i = 0; ok && i < 10; ++i) ok = w->writePicture(grey.data(), error);
            ok = ok && w->writeSound(tone.data(), tone.size() / 2, error) && w->finish(error);
        }).join();
        const ExportResult r = exportNow(s, quiet);
        CHECK(r.ok && r.frames == 10, "%d frames, expected 10 %s%s", int(r.frames), error.c_str(), r.error.c_str());
    }

    // ---- ten bits ----
    {
        std::string error;
        auto reader = ClipReader::open(clip, {}, error);
        const auto frames = reader ? reader->next() : std::nullopt;
        CHECK(frames, "%s", error.c_str());
        for (PixelLayout layout : {PixelLayout::P010, PixelLayout::P210}) {
            auto renderer = FrameRenderer::create(640, 360, layout, surface.get(), error);
            QByteArray pixels;
            const bool ok = frames && renderer && renderer->draw({std::make_shared<ClipInfo>(reader->info()), *frames, {}, kNoRotation, {}, {}}, nullptr, {}, {}, pixels, error);
            CHECK(ok && pixels.size() == pictureBytes(layout, 640, 360), "%s", error.c_str());
            if (!ok) continue;
            // The scene is smooth, so its brightness must use the steps between those of 8 bits.
            const auto* luma = reinterpret_cast<const uint16_t*>(pixels.constData());
            int between = 0;
            for (int i = 0; i < 640 * 360; ++i) {
                CHECK((luma[i] & 63) == 0, "ten bits belong at the top");
                between += (luma[i] >> 6) % 4 != 0;
            }
            CHECK(between > 640 * 360 / 2, "only %d finer values", between);
        }

        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = clip;
        s.output = file(u"edit.mov");
        s.parts[0].camera = path;
        s.width = 1280;
        s.height = 720;
        s.parts[0].end = 1;
        s.codec = VideoCodec::ProRes;
        std::printf("ProRes\n");
        const ExportResult r = exportNow(s, quiet);
        CHECK(r.ok && r.frames == 30, "%s", r.error.c_str());
        auto back = ClipReader::open(s.output, {}, error);
        CHECK(back && back->info().hasAudio && back->info().videoCodec.find("prores") != std::string::npos, "%s %s", error.c_str(),
              back ? back->info().videoCodec.c_str() : "");
        std::vector<int16_t> sound;
        double at = 0;
        int n = 0;
        for (; back; ++n) {
            const auto f = back->next();
            if (!f) break;
            CHECK(f->picture[0]->tenBit(), "ProRes has ten bits");
            if (n % 10 == 0) checkPicture(*f->picture[0], path(f->time), f->time);
            const auto more = back->takeAudio(at);
            sound.insert(sound.end(), more.begin(), more.end());
        }
        CHECK(n == 30 && loudness(sound) > 500 && std::abs(double(sound.size()) / 2 / ClipReader::kAudioRate - 1) < 0.05,
              "%d frames, %zu samples, loudness %f", n, sound.size() / 2, loudness(sound));

        WriterOptions o;
        o.codec = VideoCodec::H265Ten;
        auto w = VideoWriter::open(file(u"ten.mp4"), o, error);
        std::printf("4K 10-bit H.265: %s\n", w ? w->encoderName().c_str() : error.c_str());
        CHECK(w || !error.empty(), "a missing encoder must explain itself");
        if (w) {
            w.reset();
            s.codec = VideoCodec::H265Ten;
            s.output = file(u"ten out.mp4");
            s.bitRate = 40'000'000;
            const ExportResult ten = exportNow(s, quiet);
            CHECK(ten.ok, "%s", ten.error.c_str());
            back = ClipReader::open(s.output, {}, error);
            const auto f = back ? back->next() : std::nullopt;
            CHECK(f && f->picture[0]->tenBit(), "%s", error.c_str());
            if (f) checkPicture(*f->picture[0], path(0), 0);
        }
    }

#ifdef Q_OS_WIN
    // ---- pictures that stay on the graphics card must export the same. Works with Windows' software Direct3D too ----
    {
        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = clip;
        s.output = file(u"card.mp4");
        s.parts[0].reader.hardware = false;
        s.parts[0].reader.uploadSoftware = s.parts[0].reader.eightBit = true;
        s.parts[0].camera = path;
        s.width = 1280;
        s.height = 720;
        s.bitRate = 40'000'000;
        s.codec = use;
        s.encoder = encoder;
        const ExportResult r = exportNow(s, quiet);
        std::printf("on the card: %d of 180 pictures\n", int(r.directPictures));
        CHECK(r.ok && r.frames == 90 && r.directPictures == 180, "%s", r.error.c_str());
        std::string error;
        auto back = ClipReader::open(s.output, {}, error);
        CHECK(back, "%s", error.c_str());
        for (int n = 0; back; ++n) {
            auto f = back->next();
            if (!f) break;
            if (n % 20 == 0) checkPicture(*f->picture[0], path(f->time), f->time);
        }
    }
#endif

    // ---- the same edit in another shape, with a framing of its own ----
    {
        std::printf("framing\n");
        for (const CameraPose& pose : {CameraPose{30, 20, 10, 80, 0}, CameraPose{-170, -60, 0, 120, 0.5}, CameraPose{0, 90, 40, 100, 1}, CameraPose{10, 5, 0, 200, 1.7}}) {
            const Framing f{25, -15, 1.5};
            const CameraPose moved = framed(pose, f);
            // The middle of the new picture is what was that far from the middle of the old one.
            const auto was = poseMatrix(pose), now = poseMatrix(moved);
            const double p = f.pan * M_PI / 180, t = f.tilt * M_PI / 180, v[3] = {std::sin(p) * std::cos(t), std::cos(p) * std::cos(t), std::sin(t)};
            for (size_t i = 0; i < 3; ++i)
                CHECK(std::abs(was[i * 3] * v[0] + was[i * 3 + 1] * v[1] + was[i * 3 + 2] * v[2] - now[i * 3 + 1]) < 1e-9, "points elsewhere");
            CHECK(std::abs(halfHeight(moved) - halfHeight(pose) / 1.5) < 1e-6, "zoom: %f of %f", halfHeight(moved), halfHeight(pose));
            CHECK(framed(pose, {}) == pose, "no framing changes nothing");
        }
        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = clip;
        s.parts[0].end = 0.2;
        s.parts[0].camera = [](double) { return CameraPose{10, 5, 0, 80, 0}; };
        s.parts[0].framing = {30, 10, 1.25};
        s.output = file(u"framed.mp4");
        s.width = 720;
        s.height = 1280;
        s.bitRate = 40'000'000;
        s.codec = use;
        s.encoder = encoder;
        std::string error;
        CHECK(exportNow(s, quiet).ok, "exports");
        if (auto in = ClipReader::open(s.output, {}, error))
            if (const auto f = in->next()) checkPicture(*f->picture[0], framed({10, 5, 0, 80, 0}, s.parts[0].framing), 0);

        // An ordinary clip, dark on the left and bright on the right.
        const auto halves = file(u"halves.mp4");
        std::thread([&] {
            WriterOptions o;
            o.width = 640, o.height = 360, o.codec = use, o.encoder = encoder, o.sound = false;
            auto w = VideoWriter::open(halves, o, error);
            std::vector<uint8_t> px(640 * 360 * 3 / 2, 128);
            for (size_t i = 0; i < 640 * 360; ++i) px[i] = i % 640 < 320 ? 80 : 200;
            for (int i = 0; w && i < 10; ++i) w->writePicture(px.data(), error);
            CHECK(w && w->finish(error), "%s", error.c_str());
        }).join();
        const auto luma = [](const Picture& p, double x, double y) {
            const uint8_t* row = p.plane(0) + ptrdiff_t(p.height() * y) * p.stride(0);
            return p.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[int(p.width() * x)] >> 8) : double(row[int(p.width() * x)]);
        };
        s.parts[0] = {};
        s.parts[0].clip = halves;
        const auto see = [&](const Framing& f, const std::vector<std::array<double, 3>>& points) {
            s.parts[0].framing = f;
            CHECK(exportNow(s, quiet).ok, "exports");
            auto in = ClipReader::open(s.output, {}, error);
            const auto got = in ? in->next() : std::nullopt;
            for (const auto& [x, y, want] : points) CHECK(got && std::abs(luma(*got->picture[0], x, y) - want) < 6, "at %f, %f: %f, not %f", x, y, got ? luma(*got->picture[0], x, y) : -1, want);
        };
        see({}, {{0.2, 0.5, 80}, {0.8, 0.5, 200}, {0.5, 0.1, 16}});
        see({0, 0, 1, true}, {{0.2, 0.02, 80}, {0.8, 0.98, 200}});
        see({0, 0, 1, true, -1}, {{0.02, 0.02, 80}, {0.98, 0.98, 80}});
        see({0, 0, 1, true, 1}, {{0.02, 0.02, 200}, {0.98, 0.98, 200}});

        // ---- a 360 video, with footage of both kinds and a title ----
        std::printf("360 video\n");
        s.sphere = true;
        s.width = 1920;
        s.height = 960;
        s.sound = true;
        s.parts.resize(2);
        const CameraPose around{40, 0, 0, 90, kWholeSphere};
        s.parts[0] = {};
        s.parts[0].clip = clip;
        s.parts[0].end = 0.2;
        s.parts[1] = {};
        s.parts[1].clip = halves;
        s.parts[1].end = 0.2;
        s.parts[0].camera = s.parts[1].camera = [=](double) { return around; };
        for (VideoCodec codec : {use, VideoCodec::ProRes}) {
            s.codec = codec;
            s.encoder = codec == VideoCodec::ProRes ? "" : encoder;
            s.output = file(codec == VideoCodec::ProRes ? u"round.mov" : u"round.mp4");
            const ExportResult r = exportNow(s, quiet);
            CHECK(r.ok && r.frames == 12, "%d frames %s", int(r.frames), r.error.c_str());
            auto in = ClipReader::open(s.output, {}, error);
            CHECK(in && in->info().projection == Projection::Equirect && in->info().warnings.empty(), "says that it is a 360 video");
            std::ifstream raw(s.output, std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(raw)), {});
            CHECK(bytes.find("<GSpherical:ProjectionType>equirectangular<") != std::string::npos, "and in the older way too");
            for (int n = 0; in; ++n) {
                const auto f = in->next();
                if (!f) break;
                const Picture& p = *f->picture[0];
                if (n == 0) {
                    int compared = 0;
                    double worst = 0;
                    for (int y = 10; y < 950; y += 14)
                        for (int x = 2; x < 1920; x += 14) {
                            const double lon = ((x + 0.5) / 1920 * 360 - 180 + around.yaw) * M_PI / 180, lat = (90 - (y + 0.5) / 960 * 180) * M_PI / 180;
                            double want[3];
                            if (!expected({std::sin(lon) * std::cos(lat), std::cos(lon) * std::cos(lat), std::sin(lat)}, want, 3)) continue;
                            worst = std::max(worst, std::abs(luma(p, (x + 0.5) / 1920, (y + 0.5) / 960) - want[0]));
                            ++compared;
                        }
                    std::printf("  %d points, worst difference %.1f of 255\n", compared, worst);
                    CHECK(compared > 2000 && worst <= 9, "every direction is where it should be");
                }
                if (n == 8) {
                    // The screen is 100 by 67.6 degrees, in the middle.
                    CHECK(std::abs(luma(p, 0.45, 0.5) - 80) < 5 && std::abs(luma(p, 0.55, 0.5) - 200) < 5, "ordinary footage hangs in front");
                    CHECK(std::abs(luma(p, 0.5 - 47.0 / 360, 0.5) - 80) < 5 && luma(p, 0.5 - 53.0 / 360, 0.5) < 20 && luma(p, 0.02, 0.5) < 20 && luma(p, 0.55, 0.25) < 20, "with nothing around it");
                }
            }
        }
    }

    // ---- things that go wrong ----
    {
        ExportSettings s;
        s.parts.resize(1);
        s.parts[0].clip = clip;
        s.width = 640;
        s.height = 360;
        s.codec = use;
        s.encoder = encoder;
        s.output = clip;
        const auto before = std::filesystem::file_size(clip);
        ExportResult r = exportNow(s, quiet);
        CHECK(!r.ok && !r.error.empty() && std::filesystem::file_size(clip) == before, "must refuse to write over the original");

        s.output = file(u"missing-folder") / "x.mp4";
        r = exportNow(s, quiet);
        CHECK(!r.ok && !r.error.empty(), "a folder that is not there must explain itself");

        // An export that is stopped leaves an older file alone and no scraps behind.
        s.output = file(u"stopped.mp4");
        std::ofstream(s.output) << "old";
        r = exportNow(s, [&](int64_t done, int64_t, const std::string&) { if (done == 5) cancel = true; });
        cancel = false;
        CHECK(!r.ok && r.cancelled && r.error.empty(), "stopping");
        CHECK(std::filesystem::file_size(s.output) == 3, "the old file changed");
        CHECK(!std::filesystem::exists(file(u"stopped.mp4.part")), "an unfinished file was left behind");
    }

    // ---- through the object the dialog uses, in 4K ----
    {
        Exporter exporter;
        exporter.setCodec(use);
        exporter.setEncoder(encoder);
        exporter.setSubject({0.2, 30, "16:9", "dialog", true});
        exporter.setParts([&](const QString&) {
            ExportPart part;
            part.clip = clip;
            part.camera = path;
            part.start = 1;
            part.end = 1.2;
            return std::vector{part};
        });
        CHECK(exporter.sizes().first() == QStringLiteral("4K (3840 × 2160)"), "%s", qPrintable(exporter.sizes().first()));
        CHECK(std::abs(exporter.seconds() - 0.2) < 1e-9 && exporter.megabytes() > 0.5, "estimate %f MB", exporter.megabytes());
        const auto out = file(u"dialog.mp4");
        bool ok = false, ended = false;
        QObject::connect(&exporter, &Exporter::finished, [&](bool success) { ok = success; ended = true; });
        exporter.run(QUrl::fromLocalFile(QString::fromStdU16String(out.u16string())));
        CHECK(exporter.running(), "starts");
        CHECK(QTest::qWaitFor([&] { return ended; }, 120000) && ok, "%s", qPrintable(exporter.error()));
        CHECK(exporter.progress() == 1 && !exporter.running() && !exporter.result().isEmpty(), "ends");
        std::string error;
        auto back = ClipReader::open(out, {}, error);
        CHECK(back && back->info().width == 3840 && back->info().height == 2160, "4K");
        if (back)
            if (auto f = back->next()) checkPicture(*f->picture[0], path(1), 1);
        exporter.setCodec(VideoCodec::ProRes);
        CHECK(exporter.suggestedFile().path().endsWith(".mov") && !exporter.hasQuality(), "ProRes goes in a .mov");

        // For YouTube: its own settings over the chosen ones, and a file with the index first.
        exporter.setSound(false);
        exporter.setSize(2);
        exporter.setYoutube(true);
        CHECK(exporter.codec() == VideoCodec::H264 && exporter.sound() && exporter.size() == 0 && exporter.megabits() == 45 && exporter.suffix() == ".mp4", "for YouTube: %f", exporter.megabits());
        exporter.setSubject({0.2, 60, "16:9", "dialog", true});
        CHECK(exporter.megabits() == 68, "more for 60 pictures a second: %f", exporter.megabits());
        exporter.setSize(2);
        const auto upload = file(u"youtube.mp4");
        ended = false;
        exporter.run(QUrl::fromLocalFile(QString::fromStdU16String(upload.u16string())));
        CHECK(QTest::qWaitFor([&] { return ended; }, 120000) && ok, "%s", qPrintable(exporter.error()));
        {
            std::ifstream in(upload, std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(in)), {});
            CHECK(bytes.find("moov") < bytes.find("mdat"), "the index comes first");
            auto made = ClipReader::open(upload, {}, error);
            CHECK(made && made->info().height == 1080 && made->next(), "and it plays");
        }
        exporter.setYoutube(false);
        CHECK(exporter.codec() == VideoCodec::ProRes && !exporter.sound() && exporter.size() == 2 && !exporter.youtube(), "and the person's own come back");
        exporter.setYoutube(true);
        exporter.setHandoff(true);
        CHECK(exporter.handoff() && !exporter.youtube(), "one or the other");
        exporter.setHandoff(false);
        exporter.setSound(true);
        exporter.setSubject({0.2, 30, "9:16", "dialog", true});
        CHECK(exporter.sizes().first() == QStringLiteral("4K (2160 × 3840)"), "%s", qPrintable(exporter.sizes().first()));
        // The project's settings are where an export starts, until the person chooses others.
        exporter.setSubject({0.2, 30, "16:9", "dialog", true, 1080, 25});
        CHECK(exporter.size() == 2 && exporter.rateValues()[exporter.rate()] == 25, "follows the project: %d, %d", exporter.size(), exporter.rate());
        exporter.setSize(0);
        exporter.setSubject({0.3, 30, "16:9", "dialog", true, 1080, 25});
        CHECK(exporter.size() == 0, "keeps what was chosen for this export");
        exporter.matchProject();
        CHECK(exporter.size() == 2, "and goes back to the project's");
        exporter.setSubject({0.3, 30, "16:9", "dialog", true, 2160, 0});
        CHECK(exporter.size() == 0 && exporter.rate() == 0, "the footage's own rate");

        // ---- the queue ----
        std::printf("queue\n");
        Exporter many;
        const auto ends = [&](int count) {
            int seen = 0;
            const auto link = QObject::connect(&many, &Exporter::finished, [&] { ++seen; });
            const bool all = QTest::qWaitFor([&] { return seen >= count && !many.running(); }, 120000);
            QObject::disconnect(link);
            return all;
        };
        const auto state = [&](int i) { return many.queue().value(i).toMap()["state"].toString(); };
        const auto url = [&](const char16_t* name) { return QUrl::fromLocalFile(QString::fromStdU16String(file(name).u16string())); };
        many.setCodec(use);
        many.setEncoder(encoder);
        QStringList asked;
        std::filesystem::path source = clip;
        many.setParts([&](const QString& shape) {
            asked << shape;
            ExportPart part;
            part.clip = source;
            part.end = 0.2;
            return std::vector{part};
        });
        many.setSubject({0.2, 30, "16:9", "many", true, 1080, 0});
        const double one = many.megabytes();
        many.setShape("360", true);
        CHECK(many.shapes() == QStringList{"16:9"}, "no 360 video without 360 footage");
        many.setSubject({0.2, 30, "16:9", "many", true, 1080, 0, true});
        many.setShape("9:16", true);
        many.setShape("360", true);
        CHECK(many.shapes() == QStringList({"16:9", "9:16", "360"}) && many.megabytes() > one * 2.5, "three shapes");
        many.setShape("360", false);
        many.add(url(u"trip.mp4"));
        CHECK(asked == QStringList({"16:9", "9:16"}) && many.waiting() == 2 && !many.running(), "waits until it is started");
        many.setShape("9:16", false);
        source = file(u"gone.mp4");
        many.add(url(u"bad.mp4"));
        source = clip;
        many.add(url(u"trip.mp4"));
        many.add(url(u"trip.mp4"));
        CHECK(many.queue()[4].toMap()["name"] == "trip 2.mp4", "two exports never share a file: %s", qPrintable(many.queue()[4].toMap()["name"].toString()));
        many.remove(4);
        many.start();
        CHECK(many.running() && state(0) == "running" && state(1) == "waiting", "starts with the first");
        CHECK(ends(4) && many.waiting() == 0, "makes all of them");
        CHECK(state(0) == "done" && state(1) == "done" && state(2) == "failed" && state(3) == "done", "one that fails doesn't hold up the rest: %s %s %s %s",
              qPrintable(state(0)), qPrintable(state(1)), qPrintable(state(2)), qPrintable(state(3)));
        CHECK(!many.queue()[2].toMap()["problem"].toString().isEmpty(), "and says why");
        for (const auto& [name, w, h] : {std::tuple{u"trip 16x9.mp4", 1920, 1080}, {u"trip 9x16.mp4", 1080, 1920}, {u"trip.mp4", 1920, 1080}}) {
            auto made = ClipReader::open(file(name), {}, error);
            CHECK(made && made->info().width == w && made->info().height == h, "%d by %d", w, h);
        }
        many.clearFinished();
        CHECK(many.queue().isEmpty(), "the list can be cleared");
        // Stopping keeps the rest for later; removing the one that runs goes on with the next.
        for (const char16_t* name : {u"a.mp4", u"b.mp4", u"c.mp4"}) many.add(url(name));
        many.start();
        many.cancel();
        CHECK(ends(1) && state(0) == "stopped" && many.waiting() == 2 && !std::filesystem::exists(file(u"a.mp4")), "stops, and holds the queue");
        many.again(0);
        many.start();
        many.remove(0);
        CHECK(ends(3) && many.queue().size() == 2 && state(0) == "done" && state(1) == "done", "takes one out and goes on");
        many.add(url(u"d.mp4"));
        many.giveUp();
        CHECK(many.waiting() == 0, "gives up");
    }
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
