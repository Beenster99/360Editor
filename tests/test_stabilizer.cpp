// Checks the stabiliser against known camera movements, then against the synthetic clip with motion data.
#include "media/ClipReader.h"
#include "media/Stabilizer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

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

using V = std::array<double, 3>;
using Q = Stabilizer::Attitude;
constexpr double kRad = std::numbers::pi / 180;

static Q mul(const Q& a, const Q& b) {
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
static Q turn(int axis, double deg) {
    Q q{std::cos(deg * kRad / 2)};
    (axis == 0 ? q.x : axis == 1 ? q.y : q.z) = std::sin(deg * kRad / 2);
    return q;
}
static V rotate(const Q& q, const V& v) {
    const Q r = mul(mul(q, {0, v[0], v[1], v[2]}), {q.w, -q.x, -q.y, -q.z});
    return {r.x, r.y, r.z};
}
static V apply(const Rotation& m, const V& v) {
    return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
            m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
}
static double angle(const V& a, const V& b) {
    return std::acos(std::clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0, 1.0)) / kRad;
}

template <class F>
static std::shared_ptr<const Stabilizer> made(F pose, double seconds = 10) {
    std::vector<double> times;
    std::vector<Q> poses;
    for (int i = 0; i <= seconds * 50; ++i) {
        times.push_back(i / 50.0);
        poses.push_back(pose(i / 50.0));
    }
    return Stabilizer::fromAttitudes(times, poses);
}

// The largest tilt of the view's up from true up, and its largest turn between two frames.
template <class F>
static std::pair<double, double> tiltAndStep(const Stabilizer& s, F pose, const StabilizeSettings& set, double seconds = 10) {
    double tilt = 0, step = 0;
    V before{};
    for (int i = 0; i <= seconds * 50; ++i) {
        const double t = i / 50.0;
        const Rotation r = s.bodyFromView(t, set);
        tilt = std::max(tilt, angle(rotate(pose(t), apply(r, {0, 0, 1})), {0, 0, 1}));
        const V ahead = rotate(pose(t), apply(r, {0, 1, 0}));
        if (i) step = std::max(step, angle(ahead, before));
        before = ahead;
    }
    return {tilt, step};
}

static double lumaAt(const Picture& p, double x, double y) {
    const uint8_t* row = p.plane(0) + ptrdiff_t(int(y)) * p.stride(0);
    return p.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[int(x)] >> 6) : row[int(x)] * 4.0;
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const StabilizeSettings off{false, false, false}, both{}, level{false, true}, steady{true, false}, lock{false, true, true};

    // Hand-held: a steady 20 degrees a second pan, tipped, with 3 degrees of shake.
    const auto held = [](double t) {
        const double s = 3 * std::sin(2 * std::numbers::pi * 4 * t);
        return mul(turn(2, 20 * t + s), mul(turn(0, 15 + s), turn(1, 10 - s)));
    };
    const auto s = made(held);
    CHECK(s->bodyFromView(3, off) == kNoRotation, "switched off must change nothing");
    auto [tilt, step] = tiltAndStep(*s, held, both);
    CHECK(tilt < 0.01, "level: tilted by %.2f", tilt);
    CHECK(step < 0.6, "steady: a jump of %.2f degrees in a frame, the pan is 0.4", step);
    std::tie(tilt, step) = tiltAndStep(*s, held, level);
    CHECK(tilt < 0.01 && step > 1, "level only: tilt %.2f, step %.2f (shake in heading should stay)", tilt, step);
    std::tie(tilt, step) = tiltAndStep(*s, held, steady);
    CHECK(tilt > 10 && step < 0.6, "steady only: tilt %.2f, step %.2f", tilt, step);
    std::tie(tilt, step) = tiltAndStep(*s, held, lock);
    CHECK(tilt < 0.01 && step < 0.01, "locked: tilt %.2f, step %.2f", tilt, step);

    // Tipping back until the lens looks straight up, and past it, must not spin the view.
    const auto tip = [](double t) { return turn(0, 12 * t); };
    std::tie(tilt, step) = tiltAndStep(*made(tip), tip, level);
    CHECK(tilt < 0.01 && step < 0.3, "looking up: tilt %.2f, step %.2f", tilt, step);
    // Upside down on a mount, and lens up: still level, still no jumps.
    for (const Q& mount : {turn(1, 180), turn(0, 90), turn(0, -90), turn(1, 90)}) {
        const auto pose = [&](double t) { return mul(mul(turn(2, 20 * t), mount), turn(0, 5 * std::sin(6 * t))); };
        std::tie(tilt, step) = tiltAndStep(*made(pose), pose, both);
        CHECK(tilt < 0.01 && step < 0.6, "mounted: tilt %.2f, step %.2f", tilt, step);
    }

    // The clip: the metadata must be read the right way round, at the right time, without the drone mount.
    std::string error;
    auto reader = ClipReader::open(argv[2], {}, error);
    if (!reader) {
        std::printf("open failed: %s\n", error.c_str());
        return 1;
    }
    const auto& sphere = *reader->info().sphere;
    const auto clip = Stabilizer::load(argv[2], sphere.camera, error);
    if (!clip) {
        std::printf("no stabiliser: %s\n", error.c_str());
        return 1;
    }
    for (const auto& n : clip->notes()) std::printf("%s\n", n.c_str());
    // The same movement as attitude() in make_test_osv.py, half a sensor readout after the frame's time.
    const auto truth = [](double t) {
        t += 0.5 * 4219e-9 * 3840;
        const auto wave = [t](double hz) { return 2 * std::numbers::pi * hz * t; };
        return mul(turn(2, (0.7 * t + 0.05 * std::sin(wave(4))) / kRad),
                   mul(turn(0, (0.35 + 0.05 * std::sin(wave(5))) / kRad),
                       turn(1, (0.3 * std::sin(wave(0.5)) + 0.04 * std::cos(wave(6))) / kRad)));
    };
    const auto exact = [&](double t) { return rotate(truth(t), apply(clip->bodyFromView(t, lock), {0, 1, 0})); };
    double drift = 0;
    for (int i = 1; i < 58; ++i) drift = std::max(drift, angle(exact(i / 30.0), exact(1 / 30.0)));
    std::printf("locked view moves by at most %.3f degrees\n", drift);
    CHECK(drift < 0.15, "locked view drifts by %.2f degrees", drift);

    int seen = 0;
    double worst = 0;
    while (auto f = reader->next()) {
        const Rotation r = clip->bodyFromView(f->time, lock);
        for (int lon = -165; lon <= 165; lon += 30)
            for (int lat = -45; lat <= 45; lat += 30) {
                const double a = lon * kRad, b = lat * kRad;
                const V d{std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), std::sin(b)};
                for (size_t i = 0; i < 2; ++i) {
                    std::array<double, 2> px;
                    double theta;
                    if (!projectToLens(sphere.lens[i], apply(r, d), px, theta) || theta > 1.6) continue;
                    ++seen;
                    // Luma changes by 306 across 90 degrees, so 12 is a few degrees.
                    const double want = 64 + 876 * (0.5 + 0.35 * (0.2126 * d[0] + 0.7152 * d[1] + 0.0722 * d[2]));
                    worst = std::max(worst, std::abs(lumaAt(*f->picture[i], px[0], px[1]) - want));
                }
            }
    }
    CHECK(seen > 2000 && worst < 20, "%d points, the worst off by %.0f of 1023", seen, worst);

    CHECK(!Stabilizer::load(argv[1], CameraModel::Osmo360II, error) && !error.empty(), "a clip without motion must say so");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
