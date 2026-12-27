#include "color/Look.h"

#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

// Light adds up and multiplies in linear terms; the table and the screen work in coded ones. A plain power is
// close enough to the screen, and makes a change of exposure a simple factor that a table holds exactly.
constexpr float kGamma = 2.4f;

float lumaOf(const Rgb& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

Rgb mix(const Rgb& a, const Rgb& b, float t) { return {std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t), std::lerp(a[2], b[2], t)}; }

void limit(Rgb& c) {
    for (float& v : c) v = std::clamp(v, 0.0f, 1.0f);
}

// Bends what would be brighter than white back below it, so skies keep some shape. `most` becomes 1.
float shoulder(float v, float most) {
    constexpr float kFrom = 0.75f;
    if (most <= 1.0f || v <= kFrom) return v;
    const float over = (v - kFrom) / (1 - kFrom), top = (most - kFrom) / (1 - kFrom);
    // Reinhard's curve: slope 1 where it starts, and 1 at `top`.
    return kFrom + (1 - kFrom) * over * (1 + over / (top * top)) / (1 + over);
}

void scaleTo(Rgb& c, float from, float to) {
    if (from < 1e-4f) return;
    for (float& v : c) v *= to / from;
}

void expose(Rgb& c, float stops) {
    const float gain = std::exp2(stops / kGamma);
    for (float& v : c) v = shoulder(v * gain, gain);
}

// White balance. The gains keep the brightness of grey.
void balance(Rgb& c, float warm, float pink) {
    if (warm == 0 && pink == 0) return;
    Rgb gain{std::exp2(0.7f * warm + 0.2f * pink), std::exp2(-0.4f * pink), std::exp2(-0.9f * warm + 0.2f * pink)};
    const float y = lumaOf(gain);
    // Fades out at white: a clipped sky has no colour to correct.
    const float keep = std::clamp((std::max({c[0], c[1], c[2]}) - 0.9f) / 0.1f, 0.0f, 1.0f);
    for (size_t i = 0; i < 3; ++i) c[i] *= std::lerp(std::pow(gain[i] / y, 1 / kGamma), 1.0f, keep);
    limit(c);
}

void contrast(Rgb& c, float amount) {
    constexpr float kMiddle = 0.45f;
    for (float& v : c) {
        v = std::clamp(v, 0.0f, 1.0f);
        v += 1.8f * amount * v * (1 - v) * (v - kMiddle);
    }
}

void lightAndDark(Rgb& c, float highlights, float shadows) {
    const float y = std::clamp(lumaOf(c), 0.0f, 1.0f), d = 1 - y;
    scaleTo(c, y, y * (1 + 0.8f * shadows * d * d * d) + 0.8f * highlights * y * y * d);
    limit(c);
}

void saturate(Rgb& c, float factor) {
    const float y = lumaOf(c);
    for (float& v : c) v = y + (v - y) * factor;
    limit(c);
}

struct Recipe {
    Filter filter;
    float contrast, saturation, warm, fade;
    Rgb dark, light;  // added to shadows and highlights
};

const std::vector<Recipe>& recipes() {
    static const std::vector<Recipe> all = {
        {{"vivid", "Vivid"}, 0.35f, 1.3f, 0, 0, {}, {}},
        {{"warm", "Golden"}, 0.1f, 1.08f, 0.35f, 0, {}, {0.03f, 0.01f, -0.04f}},
        {{"cool", "Crisp"}, 0.2f, 1.0f, -0.28f, 0, {-0.01f, 0, 0.03f}, {}},
        {{"cinema", "Cinema"}, 0.3f, 1.05f, 0, 0.02f, {-0.05f, 0.012f, 0.05f}, {0.06f, 0.01f, -0.06f}},
        {{"faded", "Faded"}, -0.2f, 0.75f, 0.05f, 0.09f, {}, {}},
        {{"vintage", "Vintage"}, 0.05f, 0.65f, 0.3f, 0.06f, {0.03f, 0, 0.02f}, {0.03f, 0.01f, -0.07f}},
        {{"mono", "Black and white"}, 0.3f, 0, 0, 0, {}, {}},
    };
    return all;
}

Rgb filtered(Rgb c, const Recipe& r) {
    balance(c, r.warm, 0);
    contrast(c, r.contrast);
    saturate(c, r.saturation);
    const float y = lumaOf(c);
    for (size_t i = 0; i < 3; ++i) {
        // Black and white stay where they are; the tints sit between them.
        c[i] += 4 * y * (1 - y) * ((1 - y) * r.dark[i] + y * r.light[i]);
        c[i] = r.fade + c[i] * (1 - 1.4f * r.fade);
    }
    limit(c);
    return c;
}

}  // namespace

const std::vector<Filter>& filters() {
    static const std::vector<Filter> all = [] {
        std::vector<Filter> out;
        for (const Recipe& r : recipes()) out.push_back(r.filter);
        return out;
    }();
    return all;
}

namespace {

// Everything after the camera's profile.
Rgb apply(const LookSettings& s, const std::optional<ColorMatch>& match, Rgb c) {
    if (match) c = mix(c, match->apply(c), float(s.matchAmount));
    if (s.lut) {
        limit(c);
        c = mix(c, s.lut->at(c), float(s.lutAmount));
    }
    if (s.exposure != 0) expose(c, float(s.exposure));
    limit(c);
    balance(c, float(s.temperature), float(s.tint));
    if (s.highlights != 0 || s.shadows != 0) lightAndDark(c, float(s.highlights), float(s.shadows));
    if (s.contrast != 0) contrast(c, float(s.contrast));
    if (s.saturation != 0) saturate(c, 1 + float(s.saturation));
    for (const Recipe& r : recipes())
        if (s.filter == r.filter.id) c = mix(c, filtered(c, r), float(s.filterAmount));
    return c;
}

std::optional<ColorMatch> matchOf(const LookSettings& s) {
    if (!s.match || s.matchAmount == 0) return {};
    return ColorMatch(s.match->from, s.match->to);
}

}  // namespace

Rgb applyLook(const LookSettings& s, Rgb colour) { return apply(s, matchOf(s), toNormal(s.filmed, colour)); }

std::shared_ptr<const Cube> bakeLook(const LookSettings& s) {
    LookSettings does = s;  // without what has no effect
    if (s.matchAmount == 0) does.match.reset();
    if (s.lutAmount == 0) does.lut.reset();
    if (s.filterAmount == 0) does.filter.clear();
    does.matchAmount = does.lutAmount = does.filterAmount = 1;
    if (does == LookSettings{}) return nullptr;
    const auto match = matchOf(s);
    auto cube = std::make_shared<Cube>();
    // As fine as the finest table that goes in, within reason: DJI's own LUTs have 33 points a side.
    const auto normal = profileCube(s.filmed);
    cube->size = (s.lut && s.lut->size > 33) || (normal && normal->size > 33) ? 65 : 33;
    const int n = cube->size;
    cube->rgb.reserve(size_t(n * n * n));
    const float step = 1 / float(n - 1);
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const Rgb c{float(r) * step, float(g) * step, float(b) * step};
                cube->rgb.push_back(apply(s, match, !normal ? c : normal->size == n ? normal->rgb[cube->rgb.size()] : normal->at(c)));
            }
    return cube;
}

}  // namespace e360
