#include "render/LensJoin.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace e360 {
namespace {

constexpr int kW = JoinFinder::kWidth, kH = JoinFinder::kHeight, kSteps = JoinFix::kSteps;
constexpr int kPerStep = kW / kSteps;
constexpr double kDeg = std::numbers::pi / 180;

// Candidate shifts run from slightly negative, for calibration error, to about 0.35 m away from the camera.
constexpr double kNearest = 5.0 * kDeg, kFurthest = -0.5 * kDeg;
constexpr double kWindow = 2.4 * kDeg;  // how far from the join pictures are compared, each way

int around(int i, int n) { return (i % n + n) % n; }

}  // namespace

const JoinFix& JoinFinder::update(const uint8_t* strip, bool rowsDown, double reach, double time,
                                  const JoinSettings& settings) {
    // How much of the new answer to take. Anything but the next few pictures of the same scene starts afresh.
    const double passed = time - m_time;
    const bool fresh = m_time < 0 || passed <= 0 || passed > 0.25 || settings != m_settings;
    m_time = time;
    m_settings = settings;
    const auto blend = [&](double seconds) { return fresh ? 1.0 : 1 - std::exp(-passed / seconds); };

    for (int lens = 0; lens < 2; ++lens) {
        m_luma[lens].resize(size_t(kW) * kH);
        m_edge[lens].assign(size_t(kW) * kH, 0);
        m_rgb[lens].assign(size_t(kSteps) * kH * 3, 0);
        for (int y = 0; y < kH; ++y) {
            const uint8_t* in = strip + (size_t(rowsDown ? kH - 1 - y : y) * 2 * kW + size_t(lens) * kW) * 4;
            float* luma = &m_luma[lens][size_t(y) * kW];
            float* rgb = &m_rgb[lens][size_t(y) * kSteps * 3];
            for (int x = 0; x < kW; ++x) {
                luma[x] = float(in[x * 4] * 54 + in[x * 4 + 1] * 183 + in[x * 4 + 2] * 19) / 65280.0f;
                // Step 0 is centred on column 0.
                const int s = ((x + kPerStep / 2) / kPerStep) % kSteps;
                for (int c = 0; c < 3; ++c) rgb[s * 3 + c] += float(in[x * 4 + c]) / (255.0f * kPerStep);
            }
        }
        // Edges across the join line up whatever the brightness, and are what the eye sees breaking.
        for (int y = 2; y < kH - 2; ++y) {
            const float* from = &m_luma[lens][size_t(y - 2) * kW];
            float* out = &m_edge[lens][size_t(y) * kW];
            for (int x = 0; x < kW; ++x)
                out[x] = from[x + 4 * kW] + from[x + 3 * kW] - from[x + kW] - from[x];
        }
    }
    if (settings.align) findShift(reach, blend(0.06));
    else m_shift.fill(0);
    // Brightness must not flicker, and changes slowly in any real scene.
    if (settings.even) findGain(reach, blend(0.5));
    else m_gain.fill({});
    for (int s = 0; s < kSteps; ++s) {
        for (int c = 0; c < 3; ++c) m_fix.step[s][c] = 0.5f * m_gain[size_t(s)][size_t(c)];
        m_fix.step[s][3] = 0.5f * m_shift[size_t(s)];
    }
    return m_fix;
}

void JoinFinder::findShift(double reach, double blend) {
    const double perRow = 2 * reach / kH;
    const int first = int(std::floor(kFurthest / perRow));
    // A shift moves both ends of the window, half each way.
    const int last = int(std::min(kNearest, 2 * (reach - kWindow) - 6 * perRow) / perRow);
    const int count = last - first + 1, half = int(kWindow / perRow), middle = kH / 2;
    if (count < 2) {
        m_shift.fill(0);
        return;
    }

    // How badly the lenses agree for each shift, near 0 where there is nothing to see. A step also looks at its
    // neighbours' columns: a lone 3 degree column holds too little.
    m_cost.assign(size_t(kSteps) * size_t(count), 0);
    std::array<float, kW> apart{}, size{};
    for (int d = 0; d < count; ++d) {
        const int shift = first + d, up = shift >> 1, down = shift - up;
        apart.fill(0);
        size.fill(0);
        for (int y = middle - half; y < middle + half; ++y) {
            const float* a = &m_edge[0][size_t(y - down) * kW];
            const float* b = &m_edge[1][size_t(y + up) * kW];
            for (int x = 0; x < kW; ++x) {
                apart[size_t(x)] += std::abs(a[x] - b[x]);
                size[size_t(x)] += std::abs(a[x]) + std::abs(b[x]);
            }
        }
        for (int s = 0; s < kSteps; ++s) {
            float sumApart = 0, sumSize = 0;
            for (int x = -kPerStep; x < kPerStep; ++x) {
                const auto at = size_t(around(s * kPerStep + x, kW));
                sumApart += apart[at];
                sumSize += size[at];
            }
            m_cost[size_t(s) * size_t(count) + size_t(d)] = sumApart / (sumSize + 0.01f * float(half * 2 * kPerStep));
        }
    }

    // The best path round the ring: agree with the pictures, without jumping about. Costs are per degree.
    const float jump = float(0.25 * perRow / kDeg), far = float(0.004 * perRow / kDeg), stay = float(0.02 * perRow / kDeg);
    constexpr float kMostJump = 0.5f, kMostStay = 0.04f;  // an object's edge is a real jump
    std::vector<float> best(size_t(count), 0), next(static_cast<size_t>(count));
    std::vector<int16_t> came(size_t(2 * kSteps) * size_t(count));
    // Twice round, so that the start has been told about the end.
    for (int n = 0; n < 2 * kSteps; ++n) {
        const int s = n % kSteps;
        int16_t* from = &came[size_t(n) * size_t(count)];
        const auto lowest = std::min_element(best.begin(), best.end());
        const float leap = *lowest + kMostJump;
        const auto leapFrom = int16_t(lowest - best.begin());
        next = best;
        for (int d = 0; d < count; ++d) from[d] = int16_t(d);
        for (int d = 1; d < count; ++d)
            if (next[size_t(d - 1)] + jump < next[size_t(d)]) { next[size_t(d)] = next[size_t(d - 1)] + jump; from[d] = from[d - 1]; }
        for (int d = count - 2; d >= 0; --d)
            if (next[size_t(d + 1)] + jump < next[size_t(d)]) { next[size_t(d)] = next[size_t(d + 1)] + jump; from[d] = from[d + 1]; }
        const float before = m_shift[size_t(s)] / float(perRow) - float(first);
        for (int d = 0; d < count; ++d) {
            const auto i = size_t(d);
            if (leap < next[i]) { next[i] = leap; from[d] = leapFrom; }
            next[i] += m_cost[size_t(s) * size_t(count) + i] + far * float(std::abs(first + d));
            if (blend < 1) next[i] += std::min(stay * std::abs(float(d) - before), kMostStay);
        }
        const float low = *std::min_element(next.begin(), next.end());
        for (float& v : next) v -= low;
        best.swap(next);
    }
    // Walk back from the end; the second time round is the settled one.
    std::array<float, kSteps> found{};
    int d = int(std::min_element(best.begin(), best.end()) - best.begin());
    for (int n = 2 * kSteps - 1; n >= kSteps; --n) {
        const int s = n % kSteps;
        const float* cost = &m_cost[size_t(s) * size_t(count)];
        float part = 0;
        if (d > 0 && d < count - 1) {
            const float a = cost[d - 1], b = cost[d], c = cost[d + 1], bend = a - 2 * b + c;
            if (bend > 1e-6f) part = std::clamp(0.5f * (a - c) / bend, -0.5f, 0.5f);
        }
        found[size_t(s)] = float((first + d + part) * perRow);
        d = came[size_t(n) * size_t(count) + size_t(d)];
    }
    for (int s = 0; s < kSteps; ++s) {
        const auto at = [&](int i) { return found[size_t(around(s + i, kSteps))]; };
        const float smooth = 0.25f * at(-1) + 0.5f * at(0) + 0.25f * at(1);
        m_shift[size_t(s)] += float(blend) * (smooth - m_shift[size_t(s)]);
    }
}

void JoinFinder::findGain(double reach, double blend) {
    const double perRow = 2 * reach / kH;
    const int half = int(kWindow / perRow), middle = kH / 2;
    std::array<std::array<double, 4>, kSteps> ratio{};  // weighted log ratios, then the weight
    for (int s = 0; s < kSteps; ++s) {
        const int shift = int(std::lround(m_shift[size_t(s)] / perRow)), up = shift >> 1, down = shift - up;
        double sum[2][3] = {}, count = 0;
        for (int y = middle - half; y < middle + half; ++y) {
            if (y - down < 0 || y + up >= kH || y + up < 0 || y - down >= kH) continue;
            const float* p[2] = {&m_rgb[0][(size_t(y - down) * kSteps + size_t(s)) * 3],
                                 &m_rgb[1][(size_t(y + up) * kSteps + size_t(s)) * 3]};
            // Clipped highlights and noise in the dark say nothing about the ratio.
            const auto [low, high] = std::minmax({p[0][0], p[0][1], p[0][2], p[1][0], p[1][1], p[1][2]});
            if (low < 0.03f || high > 0.97f) continue;
            for (int l = 0; l < 2; ++l)
                for (int c = 0; c < 3; ++c) sum[l][c] += double(p[l][c]);
            ++count;
        }
        if (count < half / 4.0) continue;
        double worst = 0;
        std::array<double, 3> log{};
        for (size_t c = 0; c < 3; ++c) {
            log[c] = std::log(sum[0][c] / sum[1][c]);
            worst = std::max(worst, std::abs(log[c]));
        }
        // More than that is one lens seeing something the other can't, such as the sun's glare or a finger.
        if (worst > 0.7) continue;
        const double weight = count / (2.0 * half);
        for (size_t c = 0; c < 3; ++c) ratio[size_t(s)][c] = log[c] * weight;
        ratio[size_t(s)][3] = weight;
    }
    std::array<double, 4> all{};
    for (const auto& r : ratio)
        for (size_t i = 0; i < 4; ++i) all[i] += r[i] / kSteps;
    // Glare changes gently round the join. Where little can be measured, fall back on the average.
    constexpr double kSpread = 15.0 / 360 * kSteps, kTrust = 0.05;
    for (int s = 0; s < kSteps; ++s) {
        std::array<double, 4> near{};
        double total = 0;
        for (int i = -int(3 * kSpread); i <= int(3 * kSpread); ++i) {
            const double w = std::exp(-0.5 * i * i / (kSpread * kSpread));
            total += w;
            for (size_t k = 0; k < 4; ++k) near[k] += w * ratio[size_t(around(s + i, kSteps))][k];
        }
        for (size_t c = 0; c < 3; ++c) {
            const double fallback = all[3] > 0.01 ? all[c] / all[3] : 0;
            const double want = (near[c] / total + kTrust * fallback) / (near[3] / total + kTrust);
            float& gain = m_gain[size_t(s)][c];
            gain += float(blend * (want - double(gain)));
        }
    }
}

}  // namespace e360
