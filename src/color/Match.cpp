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
    std::vector<Rgb> share;  // each channel over the brightness, where that means something
    share.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const Rgb c{float(rgb[i * 3]) / 255, float(rgb[i * 3 + 1]) / 255, float(rgb[i * 3 + 2]) / 255};
        const float y = luma[i] = lumaOf(c);
        if (y > 0.08f && std::max({c[0], c[1], c[2]}) < 0.98f) share.push_back({c[0] / y, c[1] / y, c[2] / y});
    }
    if (n == 0) return out;
    std::sort(luma.begin(), luma.end());
    constexpr float kPart[] = {0.05f, 0.25f, 0.5f, 0.75f, 0.95f};
    for (size_t i = 0; i < 5; ++i) out.luma[i] = luma[std::min(n - 1, size_t(kPart[i] * float(n)))];
    if (share.empty()) return out;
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
    return out;
}

ColorMatch::ColorMatch(const ColorStats& from, const ColorStats& to) {
    // Brightness: the middle goes where it belongs, and contrast changes by at most twice each way from there.
    m_x.front() = 0;
    m_x.back() = 1;
    float last = 0;
    for (size_t i = 0; i < 5; ++i) last = m_x[i + 1] = std::clamp(from.luma[i], last + 0.01f, 0.95f + 0.01f * float(i));
    std::array<float, 7> want{};
    want.back() = 1;
    std::copy(to.luma.begin(), to.luma.end(), want.begin() + 1);
    m_y[3] = want[3];
    const auto step = [&](size_t a, size_t b) {
        return std::clamp((want[b] - want[a]) / (m_x[b] - m_x[a]), 0.5f, 2.0f) * (m_x[b] - m_x[a]);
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
    for (size_t c = 0; c < 3; ++c) m_gain[c] = std::clamp(to.neutral[c] / std::max(0.01f, from.neutral[c]), 0.7f, 1.4f);
    // Little colour in one picture may just be what it shows, so go half way.
    if (from.colourful > 0.02f && to.colourful > 0.02f)
        m_saturation = std::clamp(std::sqrt(to.colourful / from.colourful), 0.7f, 1.5f);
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
