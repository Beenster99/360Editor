#include "clean/WindFilter.h"

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/tx.h>
}

#include <algorithm>
#include <cmath>
#include <new>

namespace e360 {
namespace {

constexpr double kRate = 48000;
constexpr int kBands = 274;  // up to 3200 Hz; above that nothing is changed
constexpr double hertz(int bin) { return bin * kRate / WindFilter::kSize; }
constexpr int binAt(double hz) { return int(hz * WindFilter::kSize / kRate); }

}  // namespace

Spectrum::Spectrum(int size) : m_size(size) {
    m_time = static_cast<float*>(av_malloc(size_t(size + 2) * sizeof(float)));
    m_bins = static_cast<float*>(av_malloc(size_t(size + 2) * sizeof(float)));
    const float one = 1, back = 1.0f / float(size);
    if (!m_time || !m_bins || av_tx_init(&m_forward, &m_run, AV_TX_FLOAT_RDFT, 0, size, &one, 0) < 0 ||
        av_tx_init(&m_backward, &m_runBack, AV_TX_FLOAT_RDFT, 1, size, &back, 0) < 0)
        throw std::bad_alloc();
}

Spectrum::~Spectrum() {
    av_tx_uninit(&m_forward);
    av_tx_uninit(&m_backward);
    av_free(m_time);
    av_free(m_bins);
}

void Spectrum::forward() { m_run(m_forward, m_bins, m_time, sizeof(float)); }
void Spectrum::backward() { m_runBack(m_backward, m_time, m_bins, sizeof(float) * 2); }

WindFilter::WindFilter(double strength)
    : m_strength(strength), m_window(kSize), m_in(size_t(kSize - kHop)), m_sum(kSize), m_power(kBands), m_gain(kBands, 1.0), m_slope(kBands),
      m_fade(kBands), m_log(kBands), m_floor(kBands), m_skip(kSize - kHop) {
    for (int i = 0; i < kSize; ++i) m_window[size_t(i)] = float(std::sin(3.14159265358979 * i / kSize));  // its square is a Hann window
    for (int i = 0; i < kBands; ++i) {
        // Without wind, the world gets louder towards the bottom about this much.
        m_slope[size_t(i)] = std::min(2000 / std::max(hertz(i), 30.0), 6.0);
        m_fade[size_t(i)] = std::clamp((hertz(i) - 1000) / 1000, 0.0, 1.0);
    }
}

void WindFilter::run(const float* samples, size_t count, std::vector<float>& out) {
    m_in.insert(m_in.end(), samples, samples + count);
    size_t at = 0;
    for (; at + kSize <= m_in.size(); at += kHop) {
        for (int i = 0; i < kSize; ++i) m_spectrum->time()[i] = m_in[at + size_t(i)] * m_window[size_t(i)];
        m_spectrum->forward();
        piece();
        m_spectrum->backward();
        for (int i = 0; i < kSize; ++i) m_sum[size_t(i)] += m_spectrum->time()[i] * m_window[size_t(i)] / 2;
        if (m_skip > 0) m_skip -= kHop;
        else out.insert(out.end(), m_sum.begin(), m_sum.begin() + kHop);
        std::copy(m_sum.begin() + kHop, m_sum.end(), m_sum.begin());
        std::fill(m_sum.end() - kHop, m_sum.end(), 0.f);
    }
    m_in.erase(m_in.begin(), m_in.begin() + ptrdiff_t(at));
}

void WindFilter::piece() {
    for (int i = 0; i < kBands; ++i) {
        const float* b = m_spectrum->bin(i);
        const double p = double(b[0]) * b[0] + double(b[1]) * b[1] + 1e-9;
        m_power[size_t(i)] = m_fresh ? p : 0.8 * m_power[size_t(i)] + 0.2 * p;
        m_log[size_t(i)] = std::log(m_power[size_t(i)]);
    }
    m_fresh = false;
    // What lies under the peaks: the middle value of the neighbours.
    std::vector<double> middle(kBands), near;
    for (int i = 0; i < kBands; ++i) {
        near.assign(m_log.begin() + std::max(0, i - 10), m_log.begin() + std::min(kBands, i + 11));
        std::nth_element(near.begin(), near.begin() + ptrdiff_t(near.size() / 2), near.end());
        middle[size_t(i)] = near[near.size() / 2];
    }
    double quiet = 0;
    for (int i = 0; i < kBands; ++i) {
        const int from = std::max(0, i - 4), to = std::min(kBands, i + 5);
        double sum = 0;
        for (int k = from; k < to; ++k) sum += middle[size_t(k)];
        m_floor[size_t(i)] = std::exp(sum / (to - from)) * 1.1;
    }
    constexpr int kFrom = binAt(1500), kTo = binAt(3000);
    for (int i = kFrom; i < kTo; ++i) quiet += m_log[size_t(i)] / (kTo - kFrom);
    quiet = std::exp(quiet);
    for (int i = 0; i < kBands; ++i) {
        const auto k = size_t(i);
        const double peak = std::max(m_power[k] - 4 * m_floor[k], 0.0), rest = std::min(m_floor[k], quiet * m_slope[k]);
        double g = std::clamp(std::sqrt((peak + rest) / m_power[k]), 0.016, 1.0);
        g = (g + (1 - g) * m_fade[k]) * std::clamp((hertz(i) - 20) / 20, 0.0, 1.0);
        m_gain[k] += 0.5 * (g - m_gain[k]);
        const auto by = float(1 + m_strength * (m_gain[k] - 1));
        m_spectrum->bin(i)[0] *= by;
        m_spectrum->bin(i)[1] *= by;
    }
}

}  // namespace e360
