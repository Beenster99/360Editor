// Looks, LUTs and colour matching: the maths, the settings in a project, and that preview and export both show them.
#include "app/Player.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "project/Project.h"

#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>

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

static float luma(const Rgb& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }
static float apart(const Rgb& a, const Rgb& b) {
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}
static Rgb grey(float v) { return {v, v, v}; }

static void checkLooks() {
    CHECK(!bakeLook({}), "no settings must leave the picture alone");
    LookSettings one;
    one.exposure = 1;
    CHECK(std::abs(std::pow(applyLook(one, grey(0.4f))[0] / 0.4f, 2.4f) - 2) < 0.01, "a stop is twice the light");
    one = {};
    one.temperature = 0.5;
    const Rgb warm = applyLook(one, grey(0.5f));
    CHECK(warm[0] > 0.52f && warm[2] < 0.48f && std::abs(luma(warm) - 0.5f) < 0.02f, "warm grey %f %f %f", warm[0], warm[1], warm[2]);
    one = {};
    one.saturation = -1;
    const Rgb flat = applyLook(one, {0.8f, 0.3f, 0.2f});
    CHECK(apart(flat, grey(flat[0])) < 1e-4f, "no saturation is grey");
    one = {};
    one.shadows = 1;
    CHECK(applyLook(one, grey(0.2f))[0] > 0.25f && applyLook(one, grey(0.9f))[0] < 0.91f, "shadows leave bright parts alone");
    one = {};
    one.highlights = -1;
    CHECK(applyLook(one, grey(0.8f))[0] < 0.74f && applyLook(one, grey(0.15f))[0] > 0.13f, "highlights leave dark parts alone");

    // At every extreme: black to white never turns back on itself, stays in range, and white isn't tinted.
    std::vector<LookSettings> all;
    for (double v : {-1.0, 1.0})
        for (double LookSettings::*field : {&LookSettings::contrast, &LookSettings::highlights, &LookSettings::shadows,
                                            &LookSettings::temperature, &LookSettings::tint, &LookSettings::saturation}) {
            all.emplace_back().*field = v;
        }
    for (double v : {-3.0, 3.0}) all.emplace_back().exposure = v;
    for (const Filter& f : filters()) all.emplace_back().filter = f.id;
    all.emplace_back().fromLog = true;
    for (const LookSettings& s : all) {
        float before = -1;
        for (int i = 0; i <= 200; ++i) {
            const Rgb c = applyLook(s, grey(float(i) / 200));
            CHECK(luma(c) >= before - (s.fromLog ? 0.002f : 1e-4f), "turns back at %d (%s, exposure %f)", i, s.filter.c_str(), s.exposure);
            CHECK(*std::min_element(c.begin(), c.end()) >= 0 && *std::max_element(c.begin(), c.end()) <= 1.0001f, "out of range at %d", i);
            before = luma(c);
        }
        if (s.filter.empty()) CHECK(apart(applyLook(s, grey(1)), grey(applyLook(s, grey(1))[1])) < 0.02f, "white was tinted");
        // The table must say what the maths says.
        const auto cube = bakeLook(s);
        float worst = 0;
        for (int i = 0; i < 4000; ++i) {
            const Rgb c{float(i % 17) / 16, float(i * 7 % 23) / 22, float(i * 5 % 29) / 28};
            worst = std::max(worst, apart(cube->at(c), applyLook(s, c)));
        }
        CHECK(worst < 0.045f, "the table is off by %f (%s)", worst, s.filter.c_str());
    }
    // D-Log M's own middle grey, 0.4, is dark on a normal screen, and its black is above zero.
    LookSettings log;
    log.fromLog = true;
    const float middle = applyLook(log, grey(0.4f))[1];
    CHECK(middle > 0.3f && middle < 0.45f, "D-Log M grey became %f", middle);
}

static void write(const QString& file, const QByteArray& text) {
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size()) std::abort();
}

static void checkLuts(const QString& folder) {
    QString error;
    // Swaps red and blue. Written the untidy way real files are.
    QByteArray swap = "TITLE \"Swap\"\r\n# a note\r\nLUT_3D_SIZE 2\r\nDOMAIN_MIN 0 0 0\r\nDOMAIN_MAX 1 1 1\r\n\r\n";
    for (int i = 0; i < 8; ++i) swap += QByteArray::number(i >> 2) + "  " + QByteArray::number(i >> 1 & 1) + "\t" + QByteArray::number(i & 1) + ".0e0\r\n";
    write(folder + "/swap é.cube", swap);
    const auto cube = loadCube(folder + "/swap é.cube", error);
    CHECK(cube && apart(cube->at({0.9f, 0.4f, 0.1f}), {0.1f, 0.4f, 0.9f}) < 1e-5f, "%s", qPrintable(error));
    write(folder + "/curve.cube", "LUT_1D_SIZE 3\n0 0 0\n0.8 0.5 0.2\n1 1 1\n");
    const auto curve = loadCube(folder + "/curve.cube", error);
    CHECK(curve && apart(curve->at({0.5f, 0.5f, 0.5f}), {0.8f, 0.5f, 0.2f}) < 1e-4f, "%s", qPrintable(error));
    for (const QByteArray& bad : {QByteArray("LUT_3D_SIZE 2\n0 0 0\n"), QByteArray("hello"), QByteArray(), QByteArray("LUT_3D_SIZE 2\n0 zero 0\n"),
                                  QByteArray("LUT_3D_SIZE 1\n0 0 0\n"), QByteArray("LUT_3D_SIZE -3\n"), QByteArray("LUT_1D_SIZE 2\nDOMAIN_MAX 0 0 0\n0 0 0\n1 1 1\n")}) {
        write(folder + "/bad.cube", bad);
        error.clear();
        CHECK(!loadCube(folder + "/bad.cube", error) && !error.isEmpty(), "a bad LUT must explain itself: %s", bad.constData());
    }
    CHECK(!loadCube(folder + "/none.cube", error), "a missing LUT");
}

// A made-up scene as RGB bytes, seen by a camera that changes it the given way.
static std::vector<uint8_t> scene(int seed, const LookSettings& camera) {
    std::vector<uint8_t> out;
    for (int i = 0; i < 6000; ++i) {
        const float a = float(i * 37 % 101) / 100, b = float((i + seed) * 53 % 97) / 96, c = float(i * 11 % 89) / 88;
        const float light = 0.12f + 0.7f * a, colour = i % 3 ? 0.03f : 0.2f;  // mostly nearly grey, as real scenes are
        const Rgb v = applyLook(camera, {light + colour * (b - 0.5f), light, light + colour * (c - 0.5f)});
        for (float x : v) out.push_back(uint8_t(std::clamp(x, 0.0f, 1.0f) * 255 + 0.5f));
    }
    return out;
}

static void checkMatch() {
    LookSettings other;
    other.exposure = 0.7;
    other.temperature = 0.4;
    other.contrast = 0.4;
    // The other camera also points at different things.
    const auto from = measureColor(scene(0, {})), to = measureColor(scene(31, other));
    const ColorMatch match(from, to);
    float before = 0, after = 0;
    for (float v = 0.15f; v < 0.8f; v += 0.05f) {
        before = std::max(before, apart(grey(v), applyLook(other, grey(v))));
        after = std::max(after, apart(match.apply(grey(v)), applyLook(other, grey(v))));
    }
    std::printf("match: greys were %.3f apart, now %.3f\n", before, after);
    CHECK(before > 0.12f && after < 0.035f, "greys must meet");
    const ColorMatch same(from, from);
    for (const Rgb& c : {Rgb{0.2f, 0.5f, 0.7f}, Rgb{0.9f, 0.4f, 0.1f}, grey(0.6f)}) CHECK(apart(same.apply(c), c) < 0.01f, "matching a clip to itself");
    // Pictures with nothing in them must not give nonsense.
    const std::vector<uint8_t> black(300, 0), white(300, 255);
    for (const auto& m : {ColorMatch(measureColor(black), to), ColorMatch(from, measureColor(white)), ColorMatch(measureColor({}), measureColor({}))})
        for (float v : {0.0f, 0.5f, 1.0f})
            for (float x : m.apply(grey(v))) CHECK(std::isfinite(x) && x >= 0 && x < 3, "%f", x);
}

static QColor centre(QQuickWindow& w) { return w.grabWindow().pixelColor(w.width() / 2 + 40, w.height() / 2 + 40); }

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    QTemporaryDir dir;
    checkLooks();
    checkLuts(dir.path());
    checkMatch();

    // ---- in a project, on screen and in an export ----
    QQuickWindow window;
    window.resize(640, 360);
    auto* view = new SphereView(window.contentItem());
    view->setSize({640, 360});
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;
    Player player;
    player.setView(view);
    Project project(&player);
    Colors colors(&player, &project);
    project.open(QUrl::fromLocalFile(argv[1]));
    CHECK(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && view->shown(); }, 20000), "clip opens");
    if (!player.loaded()) return 1;
    const QColor plain = centre(window);
    CHECK(!colors.any() && !colors.fromLog(), "a new clip starts untouched");

    colors.chooseLut(QUrl::fromLocalFile(dir.path() + "/swap é.cube"));
    QColor now = centre(window);
    CHECK(std::abs(now.red() - plain.blue()) < 4 && std::abs(now.blue() - plain.red()) < 4 && std::abs(now.green() - plain.green()) < 4,
          "the LUT shows: %d %d %d", now.red(), now.green(), now.blue());
    CHECK(colors.lut() == "swap é" && colors.lutProblem().isEmpty(), "%s", qPrintable(colors.lut()));
    colors.chooseLut(QUrl::fromLocalFile(dir.path() + "/bad.cube"));
    CHECK(colors.lut() == "swap é" && !colors.lutProblem().isEmpty(), "a bad LUT leaves the good one");
    colors.set("exposure", 0.5);
    now = centre(window);

    Exporter exporter;
    std::string encoder;
    for (VideoCodec codec : {VideoCodec::H265, VideoCodec::H264}) {
        WriterOptions o;
        o.codec = codec;
        std::string error;
        if (VideoWriter::open(std::filesystem::path(dir.path().toStdU16String()) / "probe.mp4", o, error)) encoder = "real", exporter.setCodec(codec);
    }
    if (encoder.empty()) exporter.setEncoder("mpeg4");
    exporter.setSubject({0.1, player.fps(), "16:9", "out", true});
    exporter.setParts([&] {
        ExportPart part;
        part.clip = argv[1];
        part.camera = project.camera();
        part.look = bakeLook(colors.lookOf(project.here().settings, false));
        part.end = 0.1;
        return std::vector{part};
    });
    exporter.setSize(2);
    bool ended = false, ok = false;
    QObject::connect(&exporter, &Exporter::finished, [&](bool success) { ok = success; ended = true; });
    exporter.run(QUrl::fromLocalFile(dir.path() + "/out.mp4"));
    CHECK(QTest::qWaitFor([&] { return ended; }, 60000) && ok, "%s", qPrintable(exporter.error()));
    std::string error;
    if (auto back = ClipReader::open(std::filesystem::path((dir.path() + "/out.mp4").toStdU16String()), {}, error)) {
        const auto f = back->next();
        const Picture& p = *f->picture[0];
        const int x = p.width() / 2 + 40 * p.width() / 640, y = p.height() / 2 + 40 * p.height() / 360;
        const double shown = 16 + 219 * (0.2126 * now.redF() + 0.7152 * now.greenF() + 0.0722 * now.blueF());
        const double code = p.tenBit() ? (reinterpret_cast<const uint16_t*>(p.plane(0) + ptrdiff_t(y) * p.stride(0))[x] >> 6) / 4.0
                                       : p.plane(0)[ptrdiff_t(y) * p.stride(0) + x];
        std::printf("export: brightness %.1f, on screen %.1f\n", code, shown);
        CHECK(std::abs(code - shown) < 4, "the export must look like the preview");
    } else CHECK(false, "%s", error.c_str());

    // Saved, undone, and back again.
    CHECK(project.saveAs(QUrl::fromLocalFile(dir.path() + "/p.360project")), "saves");
    colors.reset();
    CHECK(!colors.any() && std::abs(centre(window).red() - plain.red()) < 3, "reset");
    project.undo();
    CHECK(colors.lut() == "swap é" && colors.look().exposure == 0.5, "one undo brings everything back");
    colors.reset();
    project.open(QUrl::fromLocalFile(dir.path() + "/p.360project"));
    CHECK(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && view->shown(); }, 20000), "project opens");
    CHECK(colors.lut() == "swap é" && colors.look().exposure == 0.5, "the project remembers");
    colors.reset();

    // Matching: to a picture that is the view itself but warmer and brighter.
    QImage goal = window.grabWindow().convertToFormat(QImage::Format_RGB888);
    LookSettings change;
    change.exposure = 0.4;
    change.temperature = 0.3;
    for (int y = 0; y < goal.height(); ++y)
        for (int x = 0; x < goal.width(); ++x) {
            const QColor c = goal.pixelColor(x, y);
            const Rgb v = applyLook(change, {c.redF(), c.greenF(), c.blueF()});
            goal.setPixelColor(x, y, QColor::fromRgbF(v[0], v[1], v[2]));
        }
    CHECK(goal.save(dir.path() + "/goal.png"), "goal");
    const QColor wanted = goal.pixelColor(goal.width() / 2 + 40, goal.height() / 2 + 40), before = centre(window);
    colors.matchTo(QUrl::fromLocalFile(dir.path() + "/goal.png"));
    CHECK(colors.matching(), "starts");
    CHECK(QTest::qWaitFor([&] { return !colors.matching(); }, 20000) && colors.matchProblem().isEmpty(), "%s", qPrintable(colors.matchProblem()));
    now = centre(window);
    std::printf("match on screen: %d %d %d, wanted %d %d %d, was %d %d %d\n", now.red(), now.green(), now.blue(), wanted.red(), wanted.green(),
                wanted.blue(), before.red(), before.green(), before.blue());
    CHECK(colors.matchedTo() == "goal.png" && std::abs(now.green() - wanted.green()) < 14 && now.red() - before.red() > 8, "the view moves towards the picture");
    colors.matchTo(QUrl::fromLocalFile(argv[1]));
    CHECK(QTest::qWaitFor([&] { return !colors.matching(); }, 30000) && colors.matchProblem().isEmpty(), "a 360 clip can be matched too");
    colors.matchTo(QUrl::fromLocalFile(dir.path() + "/bad.cube"));
    CHECK(QTest::qWaitFor([&] { return !colors.matching(); }, 20000) && !colors.matchProblem().isEmpty(), "a file that can't be read explains itself");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
