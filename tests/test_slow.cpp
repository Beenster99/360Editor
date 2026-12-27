// The frames made for slow motion: compared with real ones that were left out, and in an export.
#include "export/ExportJob.h"
#include "export/FrameRenderer.h"
#include "render/BetweenPass.h"
#include "render/Layer.h"
#include "slow/ExtraFrames.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QTemporaryDir>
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

constexpr int kWidth = 640, kHeight = 360;
using Luma = std::vector<double>;

static double apart(const Luma& a, const Luma& b) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += std::abs(a[i] - b[i]);
    return sum / double(a.size());
}
static double detail(const Luma& a) {
    double sum = 0;
    for (size_t i = 0; i + 1 < a.size(); ++i) sum += std::abs(a[i + 1] - a[i]);
    return sum / double(a.size());
}

// Always gives the same answer.
struct Fixed : MotionFinder {
    float way[5];
    bool works = true;
    bool find(const uint8_t*, const uint8_t*, QSize size, double, std::vector<float>& ways) override {
        const size_t plane = size_t(size.width()) * size_t(size.height());
        ways.clear();
        for (float v : way) ways.insert(ways.end(), plane, v);
        return works;
    }
    std::string note() const override { return works ? "" : "Not today."; }
};

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 7) return 2;
    const std::filesystem::path models(argv[4]);

    CHECK(BetweenPass::smallSize({3840, 2160}) == QSize(1024, 576) && BetweenPass::smallSize({2160, 3840}) == QSize(576, 1024) &&
              BetweenPass::smallSize({1080, 1080}) == QSize(768, 768) && BetweenPass::smallSize({64, 36}) == QSize(64, 64), "sizes the model takes");

    std::string error;
    QOffscreenSurface surface;  // only used with OpenGL
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    surface.setFormat(format);
    surface.create();
    auto renderer = FrameRenderer::create(kWidth, kHeight, PixelLayout::Nv12, &surface, error);
    auto reader = ClipReader::open(argv[6], {}, error);
    if (!renderer || !reader) return std::printf("%s\n", error.c_str()), 1;
    const auto info = std::make_shared<const ClipInfo>(reader->info());
    const auto motion = Stabilizer::load(argv[6], info->sphere->camera, error);
    if (!motion) return std::printf("%s\n", error.c_str()), 1;
    std::vector<FrameSet> frames;
    while (auto f = reader->next()) frames.push_back(*f);
    StabilizeSettings steady;
    const auto body = [&](size_t i) { return motion->bodyFromView(frames[i].time, steady); };
    const auto draw = [&](const Layer& layer) {
        QByteArray pixels;
        CHECK(renderer->draw(layer, nullptr, {}, {}, pixels, error), "%s", error.c_str());
        Luma l;
        for (int i = 0; i < kWidth * kHeight; ++i) l.push_back(uint8_t(pixels[i]) - 16.0);
        return l;
    };
    const auto layerOf = [&](size_t i, const CameraPose& pose) {
        Layer l;
        l.clip = info;
        l.frames = frames[i];
        l.pose = pose;
        l.bodyFromView = body(i);
        return l;
    };
    const auto between = [&](size_t a, size_t b, double part, std::shared_ptr<MotionFinder> finder) { return InBetween{frames[b], body(b), part, std::move(finder)}; };

    // ---- the drawing, with answers that are known ----
    {
        auto fixed = std::make_shared<Fixed>();
        const CameraPose pose{30, -5, 0, 90, 0};
        Layer l = layerOf(10, pose);
        const Luma before = draw(l), after = draw(layerOf(12, pose));
        for (const float first : {1.f, 0.f}) {
            std::copy_n(std::array<float, 5>{0, 0, 0, 0, first}.data(), 5, fixed->way);
            l.between = between(10, 12, 0.5, fixed);
            const double off = apart(draw(l), first > 0 ? before : after);
            std::printf("nothing moves, all of the %s frame: %.3f off\n", first > 0 ? "first" : "second", off);
            CHECK(off < 0.6, "either frame comes out as it is");
        }
        // Ten pixels of the small picture aside, which here has the same width and is a little higher.
        std::copy_n(std::array<float, 5>{10, 0, 0, 0, 1}.data(), 5, fixed->way);
        l.between = between(10, 12, 0.5, fixed);
        const Luma moved = draw(l);
        double off = 0;
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth - 12; ++x) off += std::abs(moved[size_t(y * kWidth + x)] - before[size_t(y * kWidth + x + 10)]) / kHeight / (kWidth - 12);
        CHECK(off < 0.6, "it looks aside the right way: %.3f off", off);
        fixed->works = false;
        CHECK(apart(draw(l), before) < 0.3, "without an answer the frame before shows");
        l.between.reset();
        CHECK(apart(draw(l), before) == 0, "and it leaves no trace");
    }

    // ---- frames that were left out, made again ----
    auto finder = std::make_shared<ExtraFrames>(models, ExtraFrames::Device::Processor);
    CHECK(finder->device().empty(), "nothing is loaded before it is needed");
    struct { const char* name; CameraPose pose; } views[] = {{"ahead", {0, 0, 0, 90, 0}}, {"to the side", {90, 0, 0, 90, 0}}, {"back, wide", {180, -10, 0, 120, 0.5}}};
    QElapsedTimer clock;
    for (const auto& v : views) {
        double made = 0, mixed = 0, repeated = 0, crisp = 0, real = 0;
        int n = 0;
        qint64 took = 0;
        for (size_t i = 8; i + 2 < frames.size() && n < 6; i += 9, ++n) {
            const Luma truth = draw(layerOf(i + 1, v.pose)), a = draw(layerOf(i, v.pose)), b = draw(layerOf(i + 2, v.pose));
            Layer l = layerOf(i, v.pose);
            l.between = between(i, i + 2, (frames[i + 1].time - frames[i].time) / (frames[i + 2].time - frames[i].time), finder);
            clock.start();
            const Luma m = draw(l);
            took += clock.elapsed();
            Luma both(a.size());
            for (size_t k = 0; k < a.size(); ++k) both[k] = (a[k] + b[k]) / 2;
            made += apart(m, truth), mixed += apart(both, truth), repeated += apart(a, truth), crisp += detail(m), real += detail(truth);
        }
        std::printf("%s: made %.2f off, both on top of one another %.2f, the one before again %.2f; detail %.2f, real %.2f; %.0f ms each\n", v.name, made / n, mixed / n,
                    repeated / n, crisp / n, real / n, double(took) / n);
        CHECK(made < 0.6 * mixed && made < 0.5 * repeated, "%s: much closer to the real frame", v.name);
        CHECK(crisp > 0.85 * real, "%s: as crisp", v.name);
    }
    CHECK(finder->device() == "Processor" && finder->note().empty(), "%s", finder->note().c_str());

#ifdef _WIN32
    // Whatever stands in for a graphics card here has to say the same.
    {
        ExtraFrames card(models, ExtraFrames::Device::Card);
        const QSize size(256, 128);
        std::vector<uint8_t> a(256 * 128 * 4), b(a.size());
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 256; ++x)
                for (int c = 0; c < 3; ++c) {
                    a[size_t((y * 256 + x) * 4 + c)] = uint8_t(128 + 90 * std::sin(x * 0.11 + c) * std::cos(y * 0.13));
                    b[size_t((y * 256 + x) * 4 + c)] = uint8_t(128 + 90 * std::sin((x + 4) * 0.11 + c) * std::cos(y * 0.13));
                }
        std::vector<float> one, two;
        const bool ok = card.find(a.data(), b.data(), size, 0.5, one);
        std::printf("graphics card: %s\n", ok ? "works" : card.note().c_str());
        CHECK(finder->find(a.data(), b.data(), size, 0.5, two), "%s", finder->note().c_str());
        if (ok) {
            double off = 0;
            for (size_t i = 0; i < 256 * 128 * 4; ++i) off = std::max(off, double(std::abs(one[i] - two[i])));
            CHECK(off < 0.5, "the same answer: %.3f pixels off", off);
        }
    }
#endif

    // ---- in an export ----
    QTemporaryDir dir;
    ExportSettings s;
    s.width = 640, s.height = 360, s.sound = false;
    for (VideoCodec codec : {VideoCodec::H265, VideoCodec::H264}) {
        WriterOptions o;
        o.codec = codec;
        s.codec = codec;
        if (VideoWriter::open(std::filesystem::path(dir.path().toStdU16String()) / "probe.mp4", o, error)) break;
        if (codec == VideoCodec::H264) s.encoder = "mpeg4";
    }
    ExportPart part;
    part.clip = argv[6];
    part.camera = [](double) { return CameraPose{90, 0, 0, 90, 0}; };
    part.stabilizer = motion;
    part.stabilize = steady;
    part.start = 0.5, part.end = 1;
    struct Watched {
        ExportResult result;
        std::vector<double> steps;  // how much each frame differs from the one before
    };
    const auto run = [&](const char* name) {
        Watched w;
        s.parts = {part};
        s.output = std::filesystem::path(dir.filePath(name).toStdU16String());
        const std::atomic<bool> cancel = false;
        w.result = runExport(s, &surface, cancel, [](int64_t, int64_t, const std::string&) {});
        CHECK(w.result.ok, "%s", w.result.error.c_str());
        auto back = ClipReader::open(s.output, {}, error);
        Luma last;
        while (back) {
            const auto f = back->next();
            if (!f) break;
            const Picture& p = *f->picture[0];
            Luma l;
            for (int y = 0; y < p.height(); y += 2)
                for (int x = 0; x < p.width(); x += 2) {
                    const uint8_t* row = p.plane(0) + ptrdiff_t(y) * p.stride(0);
                    l.push_back(p.tenBit() ? (reinterpret_cast<const uint16_t*>(row)[x] >> 6) / 4.0 : double(row[x]));
                }
            if (!last.empty()) w.steps.push_back(apart(l, last));
            last = std::move(l);
        }
        return w;
    };
    const auto evenness = [](const std::vector<double>& steps) {  // the smallest step against the usual one
        std::vector<double> sorted = steps;
        std::sort(sorted.begin(), sorted.end());
        return sorted.empty() ? 0 : sorted.front() / std::max(1e-9, sorted[sorted.size() * 3 / 4]);
    };
    const Watched normal = run("normal.mp4");
    part.extraFrames = finder;
    const Watched same = run("same.mp4");
    CHECK(same.steps == normal.steps, "at its own speed nothing changes");
    part.speed = {0.4, 0.4};
    const Watched slow = run("slow.mp4");
    part.extraFrames = nullptr;
    const Watched jerky = run("jerky.mp4");
    std::printf("at 0.4x: %d frames, the smallest step is %.2f of the usual one; %.2f when frames are repeated\n", int(slow.result.frames), evenness(slow.steps), evenness(jerky.steps));
    CHECK(slow.result.frames == jerky.result.frames && slow.result.frames == int64_t(std::lround(0.5 * info->fps / 0.4)), "as long: %d", int(slow.result.frames));
    CHECK(evenness(slow.steps) > 0.5 && evenness(jerky.steps) < 0.3, "every frame moves on");
    part.speed = {1, 0.25};
    part.extraFrames = finder;
    const Watched ramp = run("ramp.mp4");
    CHECK(evenness(ramp.steps) > 0.1, "also while it slows down: %.2f", evenness(ramp.steps));
    // A missing file must not cost the person their export.
    part.speed = {0.5, 0.5};
    part.extraFrames = std::make_shared<ExtraFrames>(std::filesystem::path(dir.path().toStdU16String()));
    const Watched without = run("without.mp4");
    CHECK(without.result.warning.find("extra frames could not be made") != std::string::npos, "it says so: %s", without.result.warning.c_str());

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
