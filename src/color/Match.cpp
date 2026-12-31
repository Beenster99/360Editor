#include "color/Match.h"

#include <algorithm>
#include <cmath>

namespace e360 {
namespace {
float lumaOf(const Rgb& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }
}  // namespace

ColorStats measureColor(std::span<const uint8_t> rgb) {
    ColorStats out;
    const size_t n = rgb.size() / 3;
    std::vector<float> luma(n);
    std::vector<Rgb> all(n), share;  // each channel over the brightness, where that means something
    share.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const Rgb c{float(rgb[i * 3]) / 255, float(rgb[i * 3 + 1]) / 255, float(rgb[i * 3 + 2]) / 255};
        const float y = luma[i] = lumaOf(c);
        all[i] = y > 0 ? Rgb{c[0] / y, c[1] / y, c[2] / y} : Rgb{1, 1, 1};
        if (y > 0.08f && std::max({c[0], c[1], c[2]}) < 0.98f) share.push_back(all[i]);
    }
    if (n == 0) return out;
    const std::vector<float> bright = luma;
    std::sort(luma.begin(), luma.end());
    constexpr float kPart[] = {0.05f, 0.25f, 0.5f, 0.75f, 0.95f};
    for (size_t i = 0; i < 5; ++i) out.luma[i] = luma[std::min(n - 1, size_t(kPart[i] * float(n)))];
    if (share.empty()) {
        out.shows[6] = out.shows[13] = out.shows[20] = 1.0f / 3;  // all black, or all white
        return out;
    }
    // Things nearly grey tell the white balance; a blue sky or a lawn must not. Look round pure grey first,
    // then round what that gave.
    for (int round = 0; round < 3; ++round) {
        Rgb sum{};
        float total = 1e-3f * float(share.size());
        for (size_t c = 0; c < 3; ++c) sum[c] = total * out.neutral[c];
        for (const Rgb& s : share) {
            float away = 0;
            for (size_t c = 0; c < 3; ++c) away += (s[c] - out.neutral[c]) * (s[c] - out.neutral[c]);
            const float w = std::exp(-away / (0.2f * 0.2f));
            total += w;
            for (size_t c = 0; c < 3; ++c) sum[c] += w * s[c];
        }
        for (size_t c = 0; c < 3; ++c) out.neutral[c] = sum[c] / total;
    }
    double sum = 0;
    for (const Rgb& s : share) {
        float away = 0;
        for (size_t c = 0; c < 3; ++c) away += (s[c] - out.neutral[c]) * (s[c] - out.neutral[c]);
        sum += double(std::sqrt(away));
    }
    out.colourful = float(sum / double(share.size()));

    // Thirds by order of brightness, hues as seen beside what is grey, strength beside the average: exposure, contrast,
    // white balance and saturation leave all of these nearly as they were.
    const float third = luma[n / 3], twoThirds = luma[n * 2 / 3];
    for (size_t i = 0; i < n; ++i) {
        Rgb s = all[i];
        for (size_t c = 0; c < 3; ++c) s[c] /= std::max(0.01f, out.neutral[c]);
        const float x = s[0] - (s[1] + s[2]) / 2, y = (s[1] - s[2]) * 0.866f, strength = std::hypot(x, y);
        const float coloured = std::clamp(strength / std::max(0.05f, out.colourful) - 0.4f, 0.0f, 1.0f);
        float* row = &out.shows[7 * size_t((bright[i] > third) + (bright[i] > twoThirds))];
        row[6] += 1 - coloured;
        if (coloured == 0) continue;
        // Shared between the two nearest hues, so that a small shift makes a small difference.
        const float hue = (std::atan2(y, x) / 6.2831853f + 1) * 6, low = std::floor(hue);
        row[size_t(low) % 6] += coloured * (1 - (hue - low));
        row[(size_t(low) + 1) % 6] += coloured * (hue - low);
    }
    for (float& s : out.shows) s /= float(n);
    return out;
}

float alike(const ColorStats& a, const ColorStats& b) {
    if (a.shows == decltype(a.shows){} || b.shows == decltype(b.shows){}) return 1;  // measured by an older version, which always matched in full
    float shared = 0;
    for (size_t i = 0; i < a.shows.size(); ++i) shared += std::min(a.shows[i], b.shows[i]);
    return shared;
}

ColorMatch::ColorMatch(const ColorStats& from, const ColorStats& to) {
    // How far the pictures may be trusted to differ by camera only. Two views of one scene share 0.8 or more, different
    // scenes mostly under 0.7. With nothing in common there is still a small step towards the other clip.
    const float part = std::clamp((alike(from, to) - 0.7f) / 0.16f, 0.0f, 1.0f), trust = part * part * (3 - 2 * part);
    const auto within = [&](float value, float small, float large) {
        return std::lerp(std::clamp(value, 1 / small, small), std::clamp(value, 1 / large, large), trust);
    };
    // Brightness: the middle goes where it belongs, and contrast changes by at most twice each way from there.
    m_x.front() = 0;
    m_x.back() = 1;
    float last = 0;
    for (size_t i = 0; i < 5; ++i) last = m_x[i + 1] = std::clamp(from.luma[i], last + 0.01f, 0.95f + 0.01f * float(i));
    std::array<float, 7> want{};
    want.back() = 1;
    std::copy(to.luma.begin(), to.luma.end(), want.begin() + 1);
    const float shift = want[3] - m_x[3];
    m_y[3] = m_x[3] + std::lerp(std::clamp(shift, -0.04f, 0.04f), shift, trust);
    const auto step = [&](size_t a, size_t b) {
        // Black and white themselves stay where they are if they can.
        const float far = m_x[b] - m_x[a], target = b == 6 ? 1 - m_y[a] : a == 0 ? m_y[b] : want[b] - want[a];
        return within(target / far, b == 6 || a == 0 ? 2.0f : 1.1f, 2) * far;
    };
    for (size_t i = 4; i < 7; ++i) m_y[i] = m_y[i - 1] + step(i - 1, i);
    for (size_t i = 3; i-- > 0;) m_y[i] = m_y[i + 1] - step(i, i + 1);
    for (float& y : m_y) y = std::clamp(y, 0.0f, 1.0f);
    // A smooth curve through the points that never turns back (Fritsch and Carlson).
    std::array<float, 6> d{};
    for (size_t i = 0; i < 6; ++i) d[i] = (m_y[i + 1] - m_y[i]) / (m_x[i + 1] - m_x[i]);
    m_slope.front() = d.front();
    m_slope.back() = d.back();
    for (size_t i = 1; i < 6; ++i) m_slope[i] = d[i - 1] + d[i] > 0 ? 2 * d[i - 1] * d[i] / (d[i - 1] + d[i]) : 0;

    m_grey = from.neutral;
    for (size_t c = 0; c < 3; ++c) {
        const float gain = std::max(0.01f, to.neutral[c]) / std::max(0.01f, from.neutral[c]);
        m_gain[c] = within(std::pow(gain, std::lerp(0.3f, 1.0f, trust)), 1.04f, 1.4f);
    }
    // Little colour in one picture may just be what it shows, so go half way.
    if (from.colourful > 0.02f && to.colourful > 0.02f)
        m_saturation = within(std::sqrt(to.colourful / from.colourful), 1.08f, 1.5f);
}

float ColorMatch::tone(float x) const {
    size_t i = 0;
    while (i < 5 && x > m_x[i + 1]) ++i;
    const float h = m_x[i + 1] - m_x[i], t = std::clamp((x - m_x[i]) / h, 0.0f, 1.0f), t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * m_y[i] + (t3 - 2 * t2 + t) * h * m_slope[i] + (3 * t2 - 2 * t3) * m_y[i + 1] +
           (t3 - t2) * h * m_slope[i + 1];
}

Rgb ColorMatch::apply(const Rgb& colour) const {
    const float y = lumaOf(colour), to = tone(y);
    if (y < 1e-4f) return {to, to, to};
    // Clipped white stays white.
    const float top = std::max({colour[0], colour[1], colour[2]}), tint = 1 - std::clamp((top - 0.9f) / 0.1f, 0.0f, 1.0f);
    Rgb out{};
    for (size_t c = 0; c < 3; ++c) {
        const float grey = m_grey[c], away = colour[c] / y - grey;
        out[c] = std::max(0.0f, to * std::lerp(colour[c] / y, (grey + away * m_saturation) * m_gain[c], tint));
    }
    return out;
}

}  // namespace e360
