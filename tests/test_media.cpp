// Opens the synthetic clip and checks that directions land on the right pixels, and that seeking works.
#include "media/ClipReader.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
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

// Luma the scene has in direction d (tools/make_test_osv.py: rgb = 0.5 + 0.35 d, BT.709 limited range).
static double expectedLuma(const std::array<double, 3>& d) {
    const double y = 0.5 + 0.35 * (0.2126 * d[0] + 0.7152 * d[1] + 0.0722 * d[2]);
    return 64 + 876 * y;
}

static double lumaAt(const Picture& p, double x, double y) {
    const int ix = int(x), iy = int(y);
    const uint8_t* row = p.plane(0) + ptrdiff_t(iy) * p.stride(0);
    return p.tenBit() ? double(reinterpret_cast<const uint16_t*>(row)[ix] >> 6) : row[ix] * 4.0;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::string error;
    auto r = ClipReader::open(argv[1], {}, error);
    if (!r) {
        std::printf("open failed: %s\n", error.c_str());
        return 1;
    }
    const ClipInfo& info = r->info();
    CHECK(info.projection == Projection::DualFisheye, "projection %d", int(info.projection));
    CHECK(info.sphere && info.sphere->camera == CameraModel::Osmo360II, "camera not recognised");
    CHECK(std::abs(info.duration - 3.0) < 0.1, "duration %f", info.duration);
    CHECK(info.hasAudio, "no sound");

    auto f = r->next();
    if (!f || !info.sphere) return 1;
    CHECK(f->picture[0] && f->picture[1], "a lens is missing");

    // Directions sit midway between grid lines, away from the seam's far edge.
    int hits[2] = {};
    for (int lon = -165; lon <= 165; lon += 30)
        for (int lat = -75; lat <= 75; lat += 30) {
            const double a = lon * std::numbers::pi / 180, b = lat * std::numbers::pi / 180;
            const std::array<double, 3> d{std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), std::sin(b)};
            for (int i = 0; i < 2; ++i) {
                std::array<double, 2> px;
                double theta;
                if (!projectToLens(info.sphere->lens[size_t(i)], d, px, theta) || theta > 1.65) continue;
                ++hits[i];
                const double got = lumaAt(*f->picture[i], px[0], px[1]), want = expectedLuma(d);
                CHECK(std::abs(got - want) < 12, "lens %d lon %d lat %d: %.0f, expected %.0f", i, lon, lat, got, want);
            }
        }
    CHECK(hits[0] >= 30 && hits[1] >= 30, "only %d and %d directions covered", hits[0], hits[1]);

    // Frames come in order and none is lost.
    int n = 1;
    double last = f->time;
    while (auto g = r->next()) {
        CHECK(g->time > last, "time went backwards at frame %d", n);
        last = g->time;
        ++n;
    }
    CHECK(n == 90, "%d frames, expected 90", n);

    for (double t : {1.5, 0.2, 2.9, 0.0, 99.0}) {
        CHECK(r->seek(t, true), "seek to %f", t);
        auto g = r->next();
        const double want = std::min(t, 89 / 30.0);
        CHECK(g && std::abs(g->time - want) <= 0.5 / 30 + 1e-3, "exact seek to %f gave %f", t, g ? g->time : -1.0);
    }
    r->seek(1.5, false);
    auto g = r->next();
    CHECK(g && std::abs(g->time - 1.0) < 1e-3, "quick seek gave %f, expected the keyframe at 1", g ? g->time : -1.0);
    double at;
    for (int i = 0; i < 20; ++i) r->next();
    CHECK(!r->takeAudio(at).empty() && std::abs(at - 1.0) < 0.05, "sound after a seek starts at %f", at);

    CHECK(!ClipReader::open("does-not-exist.osv", {}, error) && !error.empty(), "a missing file must explain itself");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
