// Looks, LUTs and colour matching: the maths, the settings in a project, and that preview and export both show them.
#include "app/Player.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "export/VideoWriter.h"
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
    for (const ProfileName& p : profiles())
        for (bool full : {false, true})
            if (p.profile != ColorProfile::Normal) all.emplace_back().filmed = {p.profile, full};
    for (const LookSettings& s : all) {
        float before = -1;
        for (int i = 0; i <= 200; ++i) {
            const Rgb c = applyLook(s, grey(float(i) / 200));
            CHECK(luma(c) >= before - (s.filmed.profile == ColorProfile::DLogM ? 0.002f : 1e-4f), "turns back at %d (%s, exposure %f)", i, s.filter.c_str(), s.exposure);
            CHECK(*std::min_element(c.begin(), c.end()) >= 0 && *std::max_element(c.begin(), c.end()) <= 1.0001f, "out of range at %d", i);
            before = luma(c);
        }
        if (s.filter.empty()) CHECK(apart(applyLook(s, grey(1)), grey(applyLook(s, grey(1))[1])) < 0.02f, "white was tinted");
        // The table must say what the maths says. checkProfiles does it for log and HDR, where most numbers stand for no real colour.
        if (s.filmed.profile != ColorProfile::Normal && s.filmed.profile != ColorProfile::DLogM) continue;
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
    log.filmed.profile = ColorProfile::DLogM;
    const float middle = applyLook(log, grey(0.4f))[1];
    CHECK(middle > 0.3f && middle < 0.45f, "D-Log M grey became %f", middle);
}

// HDR and log footage.
static void checkProfiles() {
    // How a grey card and white paper are recorded, from the makers' own documents.
    const struct { ColorProfile profile; float grey, white; } published[] = {
        {ColorProfile::Hlg, 0.38f, 0.75f}, {ColorProfile::Pq, 0.38f, 0.58f}, {ColorProfile::DLog, 0.3988f, 0}, {ColorProfile::AppleLog, 0.4883f, 0},
        {ColorProfile::CLog3, 351.0f / 1023, 0}, {ColorProfile::FLog2, 400.0f / 1023, 0}, {ColorProfile::NLog, 372.0f / 1023, 0},
        {ColorProfile::SLog3, 420.0f / 1023, 0}, {ColorProfile::VLog, 433.0f / 1023, 0},
    };
    CHECK(std::size(published) + 2 == profiles().size(), "a profile without a check");
    for (const auto& p : published) {
        const Filmed f{p.profile, true};
        const float card = lightOf(f, p.grey);
        CHECK(std::abs(card - 0.18f) < 0.004f, "profile %d: a grey card is %f", int(p.profile), card);
        if (p.white > 0) CHECK(std::abs(lightOf(f, p.white) - 1) < 0.01f, "profile %d: white is %f", int(p.profile), lightOf(f, p.white));
        for (bool full : {false, true}) {
            LookSettings s;
            s.filmed = {p.profile, full};
            const auto recorded = [&](float light) {
                float low = 0, high = 1;
                for (int i = 0; i < 25; ++i) (lightOf(s.filmed, (low + high) / 2) < light ? low : high) = (low + high) / 2;
                return low;
            };
            const auto shown = [&](float light) { return applyLook(s, grey(recorded(light)))[1]; };
            CHECK(std::abs(shown(0.18f) - 0.409f) < 0.005f && shown(1) > 0.78f && shown(1) < 0.84f && shown(0) < 0.01f && applyLook(s, grey(1))[1] > 0.99f,
                  "profile %d shows black %f, grey %f, white %f", int(p.profile), shown(0), shown(0.18f), shown(1));
            const auto cube = bakeLook(s);
            float sum = 0;
            for (int i = 0; i < 4000; ++i) {
                const float bright = std::array{0.05f, 0.3f, 1.0f, 3.0f}[size_t(i % 4)];
                Rgb c{float(i % 17) / 16, float(i * 7 % 23) / 22, float(i * 5 % 29) / 28};
                for (float& v : c) v = recorded((0.15f + 0.7f * v) * bright);
                sum += apart(cube->at(c), applyLook(s, c));
            }
            CHECK(sum / 4000 < 0.006f, "profile %d: the table is off by %f", int(p.profile), sum / 4000);
        }
    }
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

// A place made of a few materials, each a share of the picture and lit unevenly.
struct Material { Rgb colour; int share; };
static std::vector<uint8_t> place(std::initializer_list<Material> materials, const LookSettings& camera) {
    std::vector<uint8_t> out;
    int seed = 0;
    for (const Material& m : materials)
        for (int i = 0; i < m.share * 50; ++i) {
            const float light = 0.7f + 0.5f * float(++seed * 37 % 101) / 100;
            Rgb c = m.colour;
            for (float& v : c) v = std::min(1.0f, v * light);
            c = applyLook(camera, c);
            for (float v : c) out.push_back(uint8_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f));
        }
    return out;
}

// What a scene is made of must not be taken for the look of the camera.
static void checkScenes() {
    const Material sky{{0.35f, 0.58f, 0.88f}, 45}, sand{{0.78f, 0.7f, 0.58f}, 30}, dune{{0.4f, 0.42f, 0.24f}, 25};
    const Material road{{0.33f, 0.34f, 0.37f}, 50}, trees{{0.2f, 0.32f, 0.12f}, 30}, cloud{{0.8f, 0.84f, 0.9f}, 20};
    const auto beach = measureColor(place({sky, sand, dune}, {})), street = measureColor(place({road, trees, cloud}, {}));
    for (const auto& m : {ColorMatch(street, beach), ColorMatch(beach, street)})
        for (const Rgb& c : {road.colour, trees.colour, cloud.colour, sky.colour, sand.colour, grey(0.5f)})
            CHECK(apart(m.apply(c), c) < 0.08f, "%f %f %f became %f %f %f", c[0], c[1], c[2], m.apply(c)[0], m.apply(c)[1], m.apply(c)[2]);
    CHECK(ColorMatch(street, beach).apply(grey(1))[1] > 0.99f && ColorMatch(beach, street).apply(grey(1))[1] > 0.95f, "white stays white");
    // The same street from another camera, which stands a little further along, still matches in full.
    LookSettings other;
    other.exposure = 0.6, other.temperature = 0.4, other.saturation = 0.2;
    const auto again = measureColor(place({{road.colour, 45}, {trees.colour, 33}, {cloud.colour, 22}}, other));
    std::printf("scenes: another camera %.2f alike, another place %.2f\n", alike(street, again), alike(street, beach));
    CHECK(alike(street, again) > 0.8f && alike(street, beach) < 0.6f, "told apart");
    const Rgb wanted = applyLook(other, road.colour), got = ColorMatch(street, again).apply(road.colour);
    CHECK(apart(road.colour, wanted) > 0.08f && apart(got, wanted) < 0.045f, "the road is %f off, was %f", apart(got, wanted), apart(road.colour, wanted));
    // Projects from before scenes were compared look as they did.
    auto oldFrom = street, oldTo = beach;
    oldFrom.shows = oldTo.shows = {};
    CHECK(apart(ColorMatch(oldFrom, oldTo).apply(road.colour), road.colour) > 0.15f, "older matches stay");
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

// A short flat clip of made-up things, filmed by a camera that changes colours the given way.
static void film(const QString& file, int seed, const LookSettings& camera) {
    WriterOptions o;
    o.width = 640, o.height = 360, o.fps = {10, 1}, o.sound = false, o.bitRate = 20'000'000;
    o.encoder = "mpeg4";
    std::string error;
    auto w = VideoWriter::open(std::filesystem::path(file.toStdU16String()), o, error);
    if (!w) std::printf("%s\n", error.c_str()), std::exit(1);
    const std::vector<uint8_t> rgb = scene(seed, camera);
    std::vector<uint8_t> nv12(640 * 360 * 3 / 2);
    for (int y = 0; y < 360; ++y)
        for (int x = 0; x < 640; ++x) {
            const size_t i = size_t(y / 8 * 80 + x / 8) * 3;
            const Rgb c{float(rgb[i]) / 255, float(rgb[i + 1]) / 255, float(rgb[i + 2]) / 255};
            nv12[size_t(y * 640 + x)] = uint8_t(16.5f + 219 * luma(c));
            uint8_t* uv = &nv12[size_t(640 * 360 + y / 2 * 640 + x / 2 * 2)];
            uv[0] = uint8_t(128.5f + 224 * (c[2] - luma(c)) / 1.8556f);
            uv[1] = uint8_t(128.5f + 224 * (c[0] - luma(c)) / 1.5748f);
        }
    for (int i = 0; i < 10; ++i) CHECK(w->writePicture(nv12.data(), error), "%s", error.c_str());
    CHECK(w->finish(error), "%s", error.c_str());
}

// Several cameras in one project, made to look like one of them.
static void checkEvening(const QString& folder, QQuickWindow& window, SphereView* view) {
    LookSettings warm, dark;
    warm.temperature = 0.5, warm.exposure = 0.4;
    dark.temperature = -0.3, dark.exposure = -0.7, dark.contrast = -0.3;
    film(folder + "/one.mp4", 0, {});
    film(folder + "/two.mp4", 31, warm);
    film(folder + "/three.mp4", 57, dark);
    write(folder + "/broken.mp4", "not a video");
    Player player;
    player.setView(view);
    Project project(&player);
    Colors colors(&player, &project);
    const auto settle = [&] { return QTest::qWaitFor([&] { return player.loaded() && !player.loading() && view->shown() && view->shown()->clip == player.clip(); }, 20000); };
    const auto url = [&](const char* name) { return QUrl::fromLocalFile(folder + "/" + name); };
    project.openAll({url("one.mp4"), url("two.mp4"), url("three.mp4"), url("broken.mp4")});
    CHECK(settle() && QTest::qWaitFor([&] {
        for (const auto& m : project.media())
            if (m.toMap()["length"].toDouble() <= 0 && m.toMap()["problem"].toString().isEmpty()) return false;
        return project.mediaCount() == 4;
    }, 20000), "%d clips open", project.mediaCount());
    while (project.sectionCount() > 0) project.removeSection(0);
    for (int i : {0, 1, 1}) project.addToTimeline(i);
    CHECK(project.sectionCount() == 3 && colors.clipCount() == 4 && colors.reference() == 0, "%d sections", project.sectionCount());

    const auto stats = [&](int clip) {
        project.lookAt(clip);
        CHECK(settle(), "clip %d shows", clip);
        QTest::qWait(50);
        const QImage i = window.grabWindow().convertToFormat(QImage::Format_RGB888);
        std::vector<uint8_t> rgb;
        for (int y = 0; y < i.height(); ++y) rgb.insert(rgb.end(), i.constScanLine(y), i.constScanLine(y) + i.width() * 3);
        return measureColor(rgb);
    };
    const auto away = [](const ColorStats& a, const ColorStats& b) {
        float most = std::abs(a.luma[2] - b.luma[2]);
        for (size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(a.neutral[c] - b.neutral[c]));
        return most;
    };
    const ColorStats lead = stats(0);
    const float two = away(stats(1), lead), three = away(stats(2), lead);
    const auto even = [&](bool grade) {
        colors.evenOut(grade);
        CHECK(colors.evening(), "starts");
        CHECK(QTest::qWaitFor([&] { return !colors.evening(); }, 30000), "ends");
    };
    even(true);
    std::printf("evening out: %.3f and %.3f away from the first clip, now %.3f and %.3f\n", two, three, away(stats(1), lead), away(stats(2), lead));
    CHECK(two > 0.1f && three > 0.07f && away(stats(1), lead) < 0.03f && away(stats(2), lead) < 0.03f && away(stats(0), lead) < 0.005f, "the clips meet");
    const auto matched = [&](int clip) { return colors.clips()[clip].toMap()["matchedTo"].toString(); };
    CHECK(matched(0).isEmpty() && matched(1) == "one.mp4" && matched(2) == "one.mp4", "each says so");
    CHECK(matched(3).isEmpty() && !colors.clips()[3].toMap()["problem"].toString().isEmpty(), "and one that can't be read says why");
    const auto section = [&](size_t i) { return project.state().sections[i].settings; };
    CHECK(!section(0).contains("color.match") && section(1) == section(2) && section(1).contains("color.match"), "every section of a clip gets it");

    colors.setStrength(1, 0.4);
    CHECK(section(2)["color.matchAmount"].toDouble() == 0.4 && !section(0).contains("color.matchAmount"), "a strength for the whole clip");
    for (int i = 0; i < 2; ++i) project.undo(), settle();
    CHECK(matched(1).isEmpty() && matched(2).isEmpty(), "one undo takes all matches back");
    for (int i = 0; i < 2; ++i) project.redo(), settle();

    // The reference's grade goes along when asked for, over what the others had, but not their strength.
    project.backToTimeline(0);
    CHECK(settle() && project.sectionIndex() == 0, "to the first section");
    CHECK(!colors.referenceGraded(), "nothing to give yet");
    colors.set("filter", "vivid");
    CHECK(colors.referenceGraded(), "now there is");
    even(false);
    CHECK(!section(1).contains("color.filter"), "only when asked");
    even(true);
    CHECK(section(1)["color.filter"] == "vivid" && section(1)["color.matchAmount"].toDouble() == 0.4, "the grade goes along, the strength stays: %s, %f", qPrintable(section(1)["color.filter"].toString()), section(1)["color.matchAmount"].toDouble());
    colors.removeMatch(1);
    CHECK(matched(1).isEmpty() && matched(2) == "one.mp4" && !section(2).contains("color.matchAmount"), "one can go");

    // Another clip leads: it is taken as it was filmed, not as it was matched.
    colors.setReference(2);
    even(false);
    CHECK(matched(0) == "three.mp4" && matched(1) == "three.mp4" && matched(2).isEmpty(), "the third clip leads");
    CHECK(colors.reference() == 2, "and stays chosen");
    colors.removeAllMatches();
    CHECK(matched(0).isEmpty() && matched(1).isEmpty(), "all can go");
    colors.evenOut(false);
    colors.stopEvening();
    QTest::qWait(500);
    CHECK(!colors.evening() && matched(0).isEmpty(), "stopping changes nothing");
    player.setView(nullptr);
}

// A clip says how it was filmed; the person can say otherwise.
static void checkFilmed(const QString& folder, QQuickWindow& window, SphereView* view) {
    film(folder + "/plain.mp4", 0, {});
    QFile f(folder + "/plain.mp4");
    CHECK(f.open(QIODevice::ReadOnly), "opens");
    QByteArray bytes = f.readAll();
    const qsizetype tag = bytes.indexOf("colrnclx");
    CHECK(tag > 0, "the file says what its colours are");
    if (tag < 0) return;
    bytes[tag + 9] = 9, bytes[tag + 11] = 18;  // BT.2020 and HLG
    write(folder + "/hdr.mp4", bytes);
    Player player;
    player.setView(view);
    Project project(&player);
    Colors colors(&player, &project);
    const auto settle = [&] { return QTest::qWaitFor([&] { return player.loaded() && !player.loading() && view->shown() && view->shown()->clip == player.clip(); }, 20000); };
    project.openAll({QUrl::fromLocalFile(folder + "/plain.mp4"), QUrl::fromLocalFile(folder + "/hdr.mp4")});
    CHECK(settle() && QTest::qWaitFor([&] { return project.media()[1].toMap()["length"].toDouble() > 0; }, 20000), "both open");
    while (project.sectionCount() > 0) project.removeSection(0);
    for (int i : {0, 1, 1}) project.addToTimeline(i);
    project.lookAt(0);
    CHECK(settle() && colors.profile() == "normal" && !colors.profileFound(), "an ordinary clip");
    project.backToTimeline(1);
    CHECK(settle() && colors.profile() == "hlg" && colors.profileFound(), "HDR is recognised, got %s", qPrintable(colors.profile()));
    const QColor turned = centre(window);
    colors.setProfile("normal");
    CHECK(colors.profile() == "normal" && !colors.any(), "shown as recorded");
    const QColor recorded = centre(window);
    LookSettings hlg;
    hlg.filmed.profile = ColorProfile::Hlg;
    const Rgb wanted = applyLook(hlg, {recorded.redF(), recorded.greenF(), recorded.blueF()});
    CHECK(std::abs(turned.redF() - wanted[0]) < 0.03f && std::abs(turned.greenF() - wanted[1]) < 0.03f && std::abs(turned.blueF() - wanted[2]) < 0.03f,
          "HDR shows as %f %f %f, wanted %f %f %f", turned.redF(), turned.greenF(), turned.blueF(), wanted[0], wanted[1], wanted[2]);
    const auto profileOf = [&](size_t i) { return project.state().sections[i].settings["color.profile"].toString(); };
    colors.setProfile("slog3");
    CHECK(profileOf(0).isEmpty() && profileOf(1) == "slog3" && profileOf(2) == "slog3", "for the whole clip");
    colors.evenOut(false);
    CHECK(QTest::qWaitFor([&] { return !colors.evening(); }, 30000) && profileOf(0).isEmpty() && profileOf(1) == "slog3", "each clip keeps its own");
    CHECK(project.state().sections[1].settings.contains("color.match"), "matched");
    colors.setProfile("hlg");
    CHECK(!project.state().sections[1].settings.contains("color.match"), "a match for other colours goes");
    CHECK(colors.lookOf({{"color.fromLog", true}}, {}).filmed.profile == ColorProfile::DLogM, "older projects still open");
    CHECK(colors.lookOf({{"color.fromLog", false}}, {ColorProfile::DLogM}).filmed.profile == ColorProfile::Normal, "also those that turned it off");
    player.setView(nullptr);
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    QTemporaryDir dir;
    checkLooks();
    checkProfiles();
    checkLuts(dir.path());
    checkMatch();
    checkScenes();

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
    project.openAsVideo(QUrl::fromLocalFile(argv[1]));
    CHECK(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && view->shown(); }, 20000), "clip opens");
    if (!player.loaded()) return 1;
    const QColor plain = centre(window);
    CHECK(!colors.any() && colors.profile() == "normal", "a new clip starts untouched");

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
    exporter.setParts([&](const QString&) {
        ExportPart part;
        part.clip = argv[1];
        part.camera = project.camera();
        part.look = bakeLook(colors.lookOf(project.here().settings, {}));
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
    player.setView(nullptr);
    checkEvening(dir.path(), window, view);
    checkFilmed(dir.path(), window, view);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
