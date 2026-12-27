#include "color/Profile.h"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace e360 {
namespace {

using Matrix = std::array<float, 9>;
// From each camera's own primaries to BT.709's, all with a D65 white. Worked out from the makers' published primaries.
constexpr Matrix kBt2020{1.660491f, -0.587641f, -0.07285f, -0.12455f, 1.1329f, -0.008349f, -0.018151f, -0.100579f, 1.11873f};
constexpr Matrix kDGamut{1.674842f, -0.579967f, -0.094927f, -0.098125f, 1.334046f, -0.235877f, -0.041009f, -0.243022f, 1.283755f};
constexpr Matrix kSGamut3Cine{1.626947f, -0.540139f, -0.086809f, -0.178516f, 1.417941f, -0.239425f, -0.044436f, -0.19592f, 1.240356f};
constexpr Matrix kVGamut{1.806574f, -0.695698f, -0.110879f, -0.170089f, 1.305955f, -0.135865f, -0.025206f, -0.154468f, 1.179674f};
constexpr Matrix kCinemaGamut{1.923861f, -0.798761f, -0.125101f, -0.204311f, 1.495899f, -0.291588f, -0.023685f, -0.420127f, 1.443812f};

const Matrix& matrixOf(ColorProfile p) {
    switch (p) {
        case ColorProfile::DLog: return kDGamut;
        case ColorProfile::SLog3: return kSGamut3Cine;
        case ColorProfile::VLog: return kVGamut;
        case ColorProfile::CLog3: return kCinemaGamut;
        default: return kBt2020;  // HDR, Apple Log, F-Gamut and N-Gamut
    }
}

float ten(float x) { return std::pow(10.0f, x); }

// PQ holds the light of a screen, which has more contrast than the scene (BT.2408: a grey card is 26 nits, white paper 203).
float sceneOf(float nits) { return std::pow(nits / 203, 1 / 1.2f); }
constexpr float kPqPeak = 1000;  // the brightest that PQ footage is taken to reach; above this the picture is white

// What a screen is given for this much light, before bright parts are held back (BT.709).
float coded(float light) { return light < 0.018f ? 4.5f * light : 1.099f * std::pow(light, 0.45f) - 0.099f; }

}  // namespace

const std::vector<ProfileName>& profiles() {
    static const std::vector<ProfileName> all{
        {ColorProfile::Normal, "normal", QT_TRANSLATE_NOOP("e360::Colors", "Normal colour")},
        {ColorProfile::Hlg, "hlg", QT_TRANSLATE_NOOP("e360::Colors", "HDR (HLG)")},
        {ColorProfile::Pq, "pq", QT_TRANSLATE_NOOP("e360::Colors", "HDR (HDR10, PQ)")},
        {ColorProfile::DLogM, "dlogm", QT_TRANSLATE_NOOP("e360::Colors", "DJI D-Log M")},
        {ColorProfile::DLog, "dlog", QT_TRANSLATE_NOOP("e360::Colors", "DJI D-Log")},
        {ColorProfile::AppleLog, "applelog", QT_TRANSLATE_NOOP("e360::Colors", "Apple Log")},
        {ColorProfile::CLog3, "clog3", QT_TRANSLATE_NOOP("e360::Colors", "Canon Log 3")},
        {ColorProfile::FLog2, "flog2", QT_TRANSLATE_NOOP("e360::Colors", "Fujifilm F-Log2")},
        {ColorProfile::NLog, "nlog", QT_TRANSLATE_NOOP("e360::Colors", "Nikon N-Log")},
        {ColorProfile::VLog, "vlog", QT_TRANSLATE_NOOP("e360::Colors", "Panasonic V-Log")},
        {ColorProfile::SLog3, "slog3", QT_TRANSLATE_NOOP("e360::Colors", "Sony S-Log3")},
    };
    return all;
}

float lightOf(const Filmed& filmed, float v) {
    // Most makers define their curve for the number in the file, as a share of the highest one. Decoding a picture of
    // limited range has stretched those numbers.
    const float x = filmed.fullRange ? v : (v * 876 + 64) / 1023;
    switch (filmed.profile) {
        case ColorProfile::Hlg: {
            // White paper sits at 75 % (BT.2408).
            constexpr float a = 0.17883277f, b = 0.28466892f, c = 0.55991073f, kWhite = 0.26496256f;
            return (v <= 0.5f ? v * v / 3 : (std::exp((v - c) / a) + b) / 12) / kWhite;
        }
        case ColorProfile::Pq: {
            constexpr float m1 = 0.1593017578125f, m2 = 78.84375f, c1 = 0.8359375f, c2 = 18.8515625f, c3 = 18.6875f;
            const float p = std::pow(std::max(v, 0.0f), 1 / m2);
            return sceneOf(std::min(kPqPeak, 10000 * std::pow(std::max(p - c1, 0.0f) / (c2 - c3 * p), 1 / m1)));
        }
        case ColorProfile::DLog: return x <= 0.14f ? (x - 0.0929f) / 6.025f : (ten(3.89616f * x - 2.27752f) - 0.0108f) / 0.9892f;
        case ColorProfile::AppleLog: {
            constexpr float r0 = -0.05641088f, rt = 0.01f, sigma = 47.28711236f, beta = 0.00964052f, gamma = 0.08550479f, delta = 0.69336945f;
            if (v >= sigma * (rt - r0) * (rt - r0)) return std::exp2((v - delta) / gamma) - beta;
            return std::sqrt(std::max(v, 0.0f) / sigma) + r0;
        }
        case ColorProfile::CLog3:
            return 0.9f * (x < 0.097465473f ? -(ten((0.12783901f - x) / 0.36726845f) - 1) / 14.98325f
                           : x <= 0.15277891f ? (x - 0.12512219f) / 1.9754798f
                                              : (ten((x - 0.12240537f) / 0.36726845f) - 1) / 14.98325f);
        case ColorProfile::FLog2: return x < 0.100686685f ? (x - 0.092864f) / 8.799461f : (ten((x - 0.384316f) / 0.245281f) - 0.064829f) / 5.555556f;
        case ColorProfile::NLog: {
            if (x >= 452.0f / 1023) return std::exp((x - 619.0f / 1023) / (150.0f / 1023));
            const float r = x / (650.0f / 1023);
            return r * r * r - 0.0075f;
        }
        case ColorProfile::SLog3:
            return x >= 171.2102946929f / 1023 ? ten((x * 1023 - 420) / 261.5f) * 0.19f - 0.01f : (x * 1023 - 95) * 0.01125f / (171.2102946929f - 95);
        case ColorProfile::VLog: return x < 0.181f ? (x - 0.125f) / 5.6f : ten((x - 0.598206f) / 0.241514f) - 0.00873f;
        case ColorProfile::Normal:
        case ColorProfile::DLogM: break;
    }
    return v;
}

Rgb toNormal(const Filmed& filmed, const Rgb& in) {
    if (filmed.profile == ColorProfile::Normal) return in;
    if (filmed.profile == ColorProfile::DLogM) return dlogmCube()->at(in);
    const Rgb light{lightOf(filmed, in[0]), lightOf(filmed, in[1]), lightOf(filmed, in[2])};
    const Matrix& m = matrixOf(filmed.profile);
    Rgb c{};
    for (size_t i = 0; i < 3; ++i) c[i] = m[i * 3] * light[0] + m[i * 3 + 1] * light[1] + m[i * 3 + 2] * light[2];
    // A colour that BT.709 can't show loses some of its strength, not its brightness.
    const float grey = std::max(0.0f, 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]), least = std::min({c[0], c[1], c[2]});
    if (least < 0) {
        const float keep = grey / (grey - least);
        for (float& v : c) v = grey + (v - grey) * keep;
    }
    // Skies and lamps go far past white. They are pressed together above this, so that the brightest the camera could hold is white.
    constexpr float kFrom = 0.6f;
    const float top = (coded(lightOf(filmed, 1)) - kFrom) / (1 - kFrom);
    for (float& v : c) {
        v = coded(std::max(0.0f, v));
        const float over = (v - kFrom) / (1 - kFrom);
        if (over > 0) v = std::min(1.0f, kFrom + (1 - kFrom) * over * (1 + over / (top * top)) / (1 + over));
    }
    return c;
}

std::shared_ptr<const Cube> profileCube(const Filmed& filmed) {
    if (filmed.profile == ColorProfile::Normal) return nullptr;
    static std::mutex lock;
    static Filmed last;
    static std::shared_ptr<const Cube> kept;
    const std::lock_guard hold(lock);
    if (kept && last == filmed) return kept;
    auto cube = std::make_shared<Cube>();
    // These curves are steep, so they need the finer table. DJI's own for D-Log M has 33 points a side.
    const int n = cube->size = filmed.profile == ColorProfile::DLogM ? 33 : 65;
    const float step = 1 / float(n - 1);
    cube->rgb.reserve(size_t(n * n * n));
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) cube->rgb.push_back(toNormal(filmed, {float(r) * step, float(g) * step, float(b) * step}));
    last = filmed;
    kept = cube;
    return cube;
}

}  // namespace e360
