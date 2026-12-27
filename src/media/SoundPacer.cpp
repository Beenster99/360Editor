#include "media/SoundPacer.h"

namespace e360 {
namespace {

constexpr int kRate = 48000;
constexpr int64_t kPiece = 720;   // 15 ms; every piece fades into the next one over its whole length
constexpr int64_t kSearch = 480;  // a piece may be taken from up to 10 ms away

}  // namespace

// Where near `place` the sound looks most like what follows the last piece.
int64_t SoundPacer::bestNear(int64_t place) const {
    const int64_t end = m_first + int64_t(m_in.size() / 2);
    const auto likeness = [&](int64_t p, int64_t step) {
        double both = 0, own = 1;
        const int16_t *a = at(m_follows), *b = at(p);
        for (int64_t i = 0; i < kPiece; i += step) {
            const double x = a[i * 2] + a[i * 2 + 1], y = b[i * 2] + b[i * 2 + 1];
            both += x * y;
            own += y * y;
        }
        return both / std::sqrt(own);
    };
    const auto search = [&](int64_t from, int64_t to, int64_t step) {
        int64_t best = (from + to) / 2;  // in silence, any place fits
        double most = likeness(best, step) + 1;
        for (int64_t p = std::max(from, m_first); p <= std::min(to, end - kPiece); p += step)
            if (const double v = likeness(p, step); v > most) most = v, best = p;
        return best;
    };
    const int64_t rough = search(place - kSearch, place + kSearch, 6);
    return search(rough - 5, rough + 5, 1);
}

std::vector<int16_t> SoundPacer::pace(std::vector<int16_t> samples, double& time, bool last) {
    if (!samples.empty()) {
        const auto place = int64_t(std::llround(time * kRate));
        if (!m_started) {
            m_started = true;
            m_first = place;
            m_begin = m_pace.watched(time);
        }
        // Keep to the clip's time when some of its sound is missing or comes twice. Rounding is not a gap.
        const int64_t gap = place - (m_first + int64_t(m_in.size() / 2));
        if (gap > kRate / 50) m_in.resize(m_in.size() + size_t(std::min<int64_t>(gap, 10 * kRate)) * 2);
        if (gap < -kRate / 50) samples.erase(samples.begin(), samples.begin() + ptrdiff_t(std::min(-gap * 2, int64_t(samples.size()))));
        m_in.insert(m_in.end(), samples.begin(), samples.end());
    }
    std::vector<int16_t> out;
    time = m_begin + double(m_made) / kRate;
    if (!m_started) return out;
    if (last) m_in.resize(m_in.size() + size_t(kSearch + 2 * kPiece) * 2);
    const int64_t end = m_first + int64_t(m_in.size() / 2);
    for (;;) {
        const int64_t place = std::max(m_first, int64_t(std::llround(m_pace.clip(m_begin + double(m_made) / kRate) * kRate)));
        if (std::max(place + kSearch, m_follows) + 2 * kPiece > end) break;
        const int64_t next = m_follows < 0 ? place : bestNear(place);
        const int16_t *b = at(next), *a = m_follows < 0 ? b : at(m_follows);
        for (int64_t i = 0; i < kPiece; ++i) {
            const double w = (i + 0.5) / double(kPiece);
            for (int64_t c = 0; c < 2; ++c) out.push_back(int16_t(std::lround(a[i * 2 + c] * (1 - w) + b[i * 2 + c] * w)));
        }
        m_follows = next + kPiece;
        m_made += kPiece;
    }
    // Keep only what may still be looked at.
    const int64_t place = int64_t(m_pace.clip(m_begin + double(m_made) / kRate) * kRate);
    const int64_t old = std::min({place - kSearch, m_follows < 0 ? place : m_follows, end}) - m_first;
    if (old > kRate) {
        m_in.erase(m_in.begin(), m_in.begin() + ptrdiff_t(old * 2));
        m_first += old;
    }
    return out;
}

}  // namespace e360
