// Effects: what each does to a picture, that size and time change nothing they shouldn't, and that the preview, a
// transition and an export all show them.
#include "app/Session.h"
#include "export/FrameRenderer.h"
#include "render/Layer.h"

#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>

extern "C" {
#include <libavutil/frame.h>
}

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

// Brightness, 0 to 219, rows from the top.
struct Luma {
    int w = 0, h = 0;
    std::vector<double> v;
    double at(int x, int y) const { return v[size_t(y) * size_t(w) + size_t(x)]; }
    double mean(QRect r) const {
        double sum = 0;
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x <= r.right(); ++x) sum += at(x, y);
        return sum / r.width() / r.height();
    }
    double mean() const { return mean({0, 0, w, h}); }
    // How much neighbours differ: fine detail.
    double detail(QRect r) const {
        double sum = 0;
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x < r.right(); ++x) sum += std::abs(at(x + 1, y) - at(x, y));
        return sum / r.width() / r.height();
    }
    double detail() const { return detail({0, 0, w, h}); }
};
static double apart(const Luma& a, const Luma& b, QRect r) {
    double sum = 0;
    for (int y = r.top(); y <= r.bottom(); ++y)
        for (int x = r.left(); x <= r.right(); ++x) sum += std::abs(a.at(x, y) - b.at(x, y));
    return sum / r.width() / r.height();
}
static double apart(const Luma& a, const Luma& b) { return apart(a, b, {0, 0, a.w, a.h}); }
static Luma halved(const Luma& a) {
    Luma b{a.w / 2, a.h / 2, {}};
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) b.v.push_back(a.mean({x * 2, y * 2, 2, 2}));
    return b;
}
static Luma ofImage(const QImage& i) {
    Luma l{i.width(), i.height(), {}};
    for (int y = 0; y < l.h; ++y)
        for (int x = 0; x < l.w; ++x) {
            const QColor c = i.pixelColor(x, y);
            l.v.push_back(219 * (0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF()));
        }
    return l;
}

struct Drawer {
    std::unique_ptr<FrameRenderer> renderer;
    int w, h;
    Drawer(int width, int height, QOffscreenSurface* s) : w(width), h(height) {
        std::string error;
        renderer = FrameRenderer::create(w, h, PixelLayout::Nv12, s, error);
        if (!renderer) std::printf("%s\n", error.c_str()), std::exit(1);
    }
    Luma operator()(const Layer& own, const Layer* other = nullptr, const Mix& mix = {}) {
        QByteArray pixels;
        std::string error;
        CHECK(renderer->draw(own, other, mix, {}, pixels, error), "%s", error.c_str());
        Luma l{w, h, {}};
        for (int i = 0; i < w * h; ++i) l.v.push_back(uint8_t(pixels[i]) - 16.0);
        return l;
    }
};

static EffectSettings with(std::initializer_list<std::pair<Effect, double>> list) {
    EffectSettings s;
    for (const auto& [e, a] : list) s.amount[size_t(e)] = a;
    return s;
}

// An ordinary picture with a sky, bright lamps, and patterns from fine to coarse.
static std::shared_ptr<const Picture> made(int w, int h) {
    AVFrame* f = av_frame_alloc();
    f->format = AV_PIX_FMT_NV12;
    f->width = w;
    f->height = h;
    f->color_range = AVCOL_RANGE_MPEG;
    f->colorspace = AVCOL_SPC_BT709;
    if (av_frame_get_buffer(f, 0) < 0) std::abort();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double u = double(x) / w, v = double(y) / h;
            double light = 0.35 + 0.15 * v + 0.12 * std::sin(u * (60 + 300 * v)) * std::sin(v * 90);
            for (double at : {0.2, 0.5, 0.85})
                if (std::hypot((u - at) * w, (v - at * 0.8) * h) < 0.05 * h) light = 1;
            f->data[0][y * f->linesize[0] + x] = uint8_t(16 + 219 * light + 0.5);
        }
    for (int y = 0; y < h / 2; ++y) std::fill_n(f->data[1] + y * f->linesize[1], w, uint8_t(128));
    return std::make_shared<Picture>(f);
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    std::string error;
    Layer plain;
    {
        ClipInfo info;
        info.width = 1920;
        info.height = 1080;
        plain.clip = std::make_shared<ClipInfo>(info);
        plain.frames.picture[0] = made(1920, 1080);
    }
    const auto layer = [&](EffectSettings s, double time = 0) {
        Layer l = plain;
        l.effects = s;
        l.frames.time = time;
        return l;
    };
    QOffscreenSurface surface;  // only used with OpenGL
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    surface.setFormat(format);
    surface.create();
    Drawer draw(640, 360, &surface), large(1280, 720, &surface);
    const Luma as = draw(plain);
    const QRect all(0, 0, 640, 360), middle(270, 150, 100, 60), corner(0, 0, 60, 40);
    std::printf("plain: mean %.1f, detail %.2f\n", as.mean(), as.detail());

    // A trace of any effect must leave the picture where it was, the right way up.
    for (int e = 0; e < kEffectCount; ++e) {
        if (Effect(e) == Effect::Pixelate) continue;  // has blocks from the start
        const Luma l = draw(layer(with({{Effect(e), 0.01}})));
        CHECK(apart(l, as) < 1.2, "a trace of %s changes the picture by %.2f", kEffectNames[size_t(e)], apart(l, as));
    }

    double detail = as.detail();
    for (double a : {0.2, 0.5, 1.0}) {
        const Luma l = draw(layer(with({{Effect::Blur, a}})));
        std::printf("blur %.1f: mean %.1f, detail %.2f\n", a, l.mean(), l.detail());
        CHECK(l.detail() < detail * 0.9 && std::abs(l.mean() - as.mean()) < 3, "blur %.1f", a);
        detail = l.detail();
    }
    // Moving the slider must never make the picture jump, also where the work moves to a smaller copy.
    double jump = 0;
    Luma last = as;
    for (double a = 0.02; a <= 1; a += 0.02) {
        const Luma l = draw(layer(with({{Effect::Blur, a}})));
        if (a > 0.15) jump = std::max(jump, apart(l, last));
        last = l;
    }
    std::printf("blur: largest step %.2f\n", jump);
    CHECK(jump < 1.2, "the blur jumps by %.2f", jump);

    // A preview is smaller than an export. (Grain finer than a preview's pixels can't be the same.)
    for (int e = 0; e < kEffectCount; ++e) {
        if (Effect(e) == Effect::Grain || Effect(e) == Effect::Sharpen) continue;
        const Layer l = layer(with({{Effect(e), 0.6}}));
        const Luma s = draw(l), b = halved(large(l));
        CHECK(apart(s, b, {8, 8, 624, 344}) < 2.5, "%s differs by %.2f between sizes", kEffectNames[size_t(e)], apart(s, b));
    }

    Luma l = draw(layer(with({{Effect::SoftEdges, 0.6}})));
    CHECK(apart(l, as, middle) < 0.6 && l.detail({0, 0, 60, 360}) < as.detail({0, 0, 60, 360}) * 0.7, "soft edges leave the middle: %.2f", apart(l, as, middle));
    l = draw(layer(with({{Effect::Sharpen, 0.6}})));
    CHECK(l.detail() > as.detail() * 1.1 && std::abs(l.mean() - as.mean()) < 3, "sharpen: %.2f", l.detail());
    l = draw(layer(with({{Effect::Glow, 0.8}})));
    const QRect beside(342, 138, 8, 12);  // of the lamp in the middle
    CHECK(l.mean(beside) > as.mean(beside) + 6, "glow adds light: %.1f to %.1f", as.mean(beside), l.mean(beside));
    for (size_t i = 0; i < l.v.size(); ++i)
        if (l.v[i] < as.v[i] - 2) { CHECK(false, "glow made something darker"); break; }
    l = draw(layer(with({{Effect::Vignette, 1}})));
    CHECK(l.mean(corner) < as.mean(corner) * 0.4 && apart(l, as, middle) < 0.6, "vignette: corner %.1f of %.1f", l.mean(corner), as.mean(corner));
    l = draw(layer(with({{Effect::Fringe, 1}})));
    CHECK(apart(l, as, middle) < 1 && apart(l, as) > 0.3, "fringe: %.2f in the middle, %.2f in all", apart(l, as, middle), apart(l, as));
    l = draw(layer(with({{Effect::Pixelate, 1}})));
    {
        // Blocks of 0.08 of the height, 28.8 pixels, with the middle of the picture on a corner.
        const double block = 28.8;
        double inside = 0;
        for (int i = 1; i < 27; ++i) inside = std::max(inside, std::abs(l.at(320 + i, 190) - l.at(320 + 14, 190)));
        CHECK(inside < 1.5, "a block is one colour: %.2f", inside);
        CHECK(std::abs(l.at(334, 194) - as.mean({320, 180, int(block), int(block)})) < 6, "and that of what it covers");
    }
    const EffectSettings grain = with({{Effect::Grain, 0.6}});
    const Luma g = draw(layer(grain, 1)), again = draw(layer(grain, 1)), later = draw(layer(grain, 1.5));
    std::printf("grain: %.2f from the plain picture\n", apart(g, as));
    CHECK(apart(g, again) == 0 && apart(g, later) > 1, "grain belongs to its moment");
    CHECK(apart(g, as) > 2 && apart(g, as) < 15 && std::abs(g.mean() - as.mean()) < 1.5, "grain leaves brightness alone: %.1f", g.mean());

    // Two sections at once, each with its own. Half way through a wipe, each side is what it would be alone.
    Layer one = layer(with({{Effect::Blur, 0.5}, {Effect::Vignette, 1}})), two = layer(with({{Effect::Pixelate, 0.6}}));
    two.clip = std::make_shared<ClipInfo>(*plain.clip);
    const Luma left = draw(two), right = draw(one);
    const Mix wipe = mixAt({}, {Blend::Wipe, 0.5}, 5, 0);
    l = draw(one, &two, wipe);
    CHECK(apart(l, left, {0, 0, 319, 360}) < 0.2 && apart(l, right, {321, 0, 319, 360}) < 0.2, "a wipe keeps effects apart: %.2f, %.2f",
          apart(l, left, {0, 0, 319, 360}), apart(l, right, {321, 0, 319, 360}));
    // Every transition starts with the old picture and ends with the new one, and its middle is the same seen from both sides of the cut.
    for (int kind = int(Blend::Dissolve); kind < kBlendCount; ++kind) {
        const Blend b = Blend(kind);
        if (!showsBoth(b)) continue;
        const Luma start = draw(one, &two, mixAt({}, {b, 0.5}, 5, 0.4999)), before = draw(one, &two, mixAt({}, {b, 0.5}, 5, 1e-9)),
                   after = draw(two, &one, mixAt({b, 0.5}, {}, 0, 5)), end = draw(two, &one, mixAt({b, 0.5}, {}, 0.4999, 5));
        CHECK(apart(start, right) < 0.6 && apart(end, left) < 0.6, "%s: starts %.2f from the old picture and ends %.2f from the new one", kBlendNames[kind], apart(start, right), apart(end, left));
        CHECK(apart(before, after) < 0.3, "%s: %.2f apart at the cut", kBlendNames[kind], apart(before, after));
        CHECK(apart(before, right) > 0.5 && apart(before, left) > 0.5, "%s: something of both in the middle", kBlendNames[kind]);
    }
    // Which way things go. Half way through a push, the right half of the new picture is on the left when it goes right.
    const auto half = [&](Blend b) { return draw(one, &two, mixAt({}, {b, 0.5}, 5, 0)); };
    const auto shifted = [](const Luma& a, QRect at, const Luma& b, QPoint from) {
        double sum = 0;
        int n = 0;
        for (int y = 4; y < at.height() - 4; y += 3)
            for (int x = 4; x < at.width() - 4; x += 3) sum += std::abs(a.at(at.x() + x, at.y() + y) - b.at(from.x() + x, from.y() + y)), ++n;
        return sum / n;
    };
    l = half(Blend::PushRight);
    CHECK(shifted(l, {0, 0, 320, 360}, left, {320, 0}) < 0.5 && shifted(l, {320, 0, 320, 360}, right, {0, 0}) < 0.5, "a push to the right moves both");
    l = half(Blend::PushUp);
    CHECK(shifted(l, {0, 180, 640, 180}, left, {0, 0}) < 0.5 && shifted(l, {0, 0, 640, 180}, right, {0, 180}) < 0.5, "a push upwards moves both");
    l = half(Blend::SlideLeft);
    CHECK(shifted(l, {320, 0, 320, 360}, left, {0, 0}) < 0.5 && shifted(l, {0, 0, 320, 360}, right, {0, 0}) < 0.5, "a slide leaves the old one where it is");
    l = half(Blend::WipeDown);
    CHECK(apart(l, left, {0, 0, 640, 179}) < 0.2 && apart(l, right, {0, 181, 640, 179}) < 0.2, "a wipe downwards starts at the top");
    l = half(Blend::Box);
    CHECK(apart(l, left, {162, 92, 316, 176}) < 0.2 && apart(l, right, {0, 0, 640, 88}) < 0.2 && apart(l, right, {0, 92, 158, 176}) < 0.2, "a box grows out of the middle");

    // One with and one without.
    Layer bare = plain;
    bare.clip = two.clip;
    l = draw(one, &bare, wipe);
    CHECK(apart(l, as, {0, 0, 319, 360}) < 0.2 && apart(l, right, {321, 0, 319, 360}) < 0.2, "also when only one has them");
    CHECK(apart(draw(plain), as) == 0, "and nothing is left behind");

    // ---- in a project, on screen and in an export ----
    QQuickWindow window;
    window.resize(640, 360);
    auto* view = new SphereView(window.contentItem());
    view->setSize({640, 360});
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;
    Session session;
    Project& project = session.project;
    session.player.setView(view);
    project.openAsVideo(QUrl::fromLocalFile(argv[1]));
    const auto ready = [&] { return QTest::qWaitFor([&] { return session.player.loaded() && !session.player.loading() && view->shown() && view->shown()->clip == session.player.clip(); }, 20000); };
    CHECK(ready(), "clip opens");
    CHECK(!view->effects().any(), "a new clip has none");
    project.setSetting("effect.vignette", 1.0);
    project.setSetting("effect.pixelate", 0.5);
    project.setSetting("effect.glow", "nonsense");
    CHECK(view->effects() == with({{Effect::Vignette, 1}, {Effect::Pixelate, 0.5}}), "the preview has the project's effects");
    const auto screen = [&] {
        QImage i = window.grabWindow();
        return ofImage(i.size() == QSize(640, 360) ? i : i.scaled(640, 360, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    };
    screen();
    QTest::qWait(300);  // the lens join settles
    const Luma shown = screen();
    Layer same;
    same.clip = view->shown()->clip;
    same.frames = view->shown()->frames;
    same.pose = view->pose();
    same.bodyFromView = view->bodyFromView();
    same.join = view->join();
    same.effects = view->effects();
    // The player may keep its pictures on another graphics device; only this process's own memory can go to the export's.
    if (auto reader = ClipReader::open(argv[1], {}, error)) {
        const auto first = reader->next();
        if (std::abs(first->time - same.frames.time) < 1e-6) {
            same.clip = std::make_shared<ClipInfo>(reader->info());
            same.frames = *first;
            const Luma exported = draw(same);
            std::printf("preview and export: %.2f apart\n", apart(shown, exported));
            CHECK(apart(shown, exported) < 2, "the export must look like the preview");
        } else CHECK(false, "the first pictures differ");
    } else CHECK(false, "%s", error.c_str());

    // A second section without effects, then the whole timeline as a file.
    QTemporaryDir dir;
    project.clearSettings("effect.pixelate");
    CHECK(view->effects() == with({{Effect::Vignette, 1}}), "one effect comes off");
    project.setTrimEnd(1);
    project.goTo(0.5);
    CHECK(ready() && QTest::qWaitFor([&] { return std::abs(session.player.position() - 0.5) < 0.05; }, 5000), "goes to the middle");
    project.split();
    CHECK(project.sectionCount() == 2, "two sections");
    CHECK(ready(), "arrives");
    project.clearSettings("effect.");
    CHECK(!view->effects().any(), "only this one is cleared");
    project.goTo(0);
    CHECK(ready() && QTest::qWaitFor([&] { return view->effects().any(); }, 5000), "the first section still has its effect");
    Exporter& exporter = session.exporter;
    bool real = false;
    for (VideoCodec codec : {VideoCodec::H265, VideoCodec::H264}) {
        WriterOptions o;
        o.codec = codec;
        if (!real && VideoWriter::open(std::filesystem::path(dir.path().toStdU16String()) / "probe.mp4", o, error)) real = true, exporter.setCodec(codec);
    }
    if (!real) exporter.setEncoder("mpeg4");
    exporter.setSize(2);
    bool ended = false, ok = false;
    QObject::connect(&exporter, &Exporter::finished, [&](bool success) { ok = success; ended = true; });
    exporter.run(QUrl::fromLocalFile(dir.path() + "/out.mp4"));
    CHECK(QTest::qWaitFor([&] { return ended; }, 60000) && ok, "%s", qPrintable(exporter.error()));
    if (auto back = ClipReader::open(std::filesystem::path((dir.path() + "/out.mp4").toStdU16String()), {}, error)) {
        double start = -1, end = -1;
        while (const auto f = back->next()) {
            const Picture& p = *f->picture[0];
            double sum = 0;
            for (int y = 0; y < 40; ++y)
                for (int x = 0; x < 40; ++x)
                    sum += p.tenBit() ? (reinterpret_cast<const uint16_t*>(p.plane(0) + ptrdiff_t(y) * p.stride(0))[x] >> 6) / 4.0 : p.plane(0)[ptrdiff_t(y) * p.stride(0) + x];
            if (start < 0) start = sum / 1600 - 16;
            end = sum / 1600 - 16;
        }
        std::printf("export: corner %.1f in the first section, %.1f in the second\n", start, end);
        CHECK(start < 0.4 * end && end > 10, "each section keeps its own effects in the export");
    } else CHECK(false, "%s", error.c_str());

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
