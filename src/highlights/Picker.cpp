#include "highlights/Picker.h"

#include "speech/Director.h"

#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr double kLeast = 0.12;      // less is not worth showing
constexpr double kApart = 2;         // seconds between two moments
constexpr double kReach = 3;         // seconds a moment gives way so as not to cut off a sentence
constexpr double kBeforeWords = 0.4, kAfterWords = 0.5;
constexpr double kSensitivity = 0.5; // for speech, the usual one

double upTo(double v, double full) { return std::clamp(v / full, 0.0, 1.0); }
double at(const std::vector<float>& list, size_t k) { return k < list.size() ? double(list[k]) : 0.0; }

double middle(std::vector<float> v) {
    if (v.empty()) return kSilent;
    const auto half = v.begin() + ptrdiff_t(v.size() / 2);
    std::nth_element(v.begin(), half, v.end());
    return *half;
}

// Everyone's worth at every step, to know later whom a moment is about.
double companyAt(const Subject& s, double t) {
    if (t < s.start() - 1 || t > s.end() + 1) return 0;
    const auto next = std::lower_bound(s.points.begin(), s.points.end(), t, [](const auto& p, double v) { return p.time < v; });
    const size_t i = std::min(size_t(next - s.points.begin()), s.points.size() - 1);
    const double kind = s.kind == Kind::Rider ? 1 : s.kind == Kind::Vehicle ? 0 : 0.8;
    // Someone who has been there for a while is no news any more.
    return kind * std::min(1.0, s.sure[i] * 1.2) * std::pow(upTo(s.points[i].size, 25), 0.7) * std::max(0.35, std::exp(-std::max(0.0, t - s.start() - 4) / 25));
}

}  // namespace

std::array<std::vector<double>, kReasonCount> worthOf(const Evidence& clip) {
    const size_t steps = size_t(std::max(0.0, clip.duration) / kMomentStep) + 1;
    std::array<std::vector<double>, kReasonCount> out;
    for (auto& v : out) v.assign(steps, 0.0);
    const auto speech = speechIn(clip.heard, kSensitivity);
    const auto reaches = [](const Speech& w, double t) { return t > w.start - 0.5 && t < w.end + 0.5; };

    std::vector<float> talk;
    for (const Speech& w : speech)
        for (size_t i = size_t(w.start / kHeardStep); i < std::min(clip.loud.size(), size_t(w.end / kHeardStep)); ++i) talk.push_back(clip.loud[i]);
    const double usual = middle(talk);
    // The loudest tenth of a second in each step.
    std::vector<float> loud(steps, kSilent);
    const size_t each = size_t(std::lround(kMomentStep / kHeardStep));
    for (size_t i = 0; i < clip.loud.size() && i / each < steps; ++i) loud[i / each] = std::max(loud[i / each], clip.loud[i]);

    for (size_t k = 0; k < steps; ++k) {
        const double t = double(k) * kMomentStep;
        // A bend taken at speed leans the camera as well. Turning on the spot, as in a car park, doesn't.
        out[size_t(Reason::Bends)][k] = upTo(std::abs(at(clip.turning, k)) - 4, 16) * (0.35 + 0.65 * upTo(at(clip.leaning, k) - 3, 17));
        for (const Subject& s : clip.company) out[size_t(Reason::Company)][k] = std::max(out[size_t(Reason::Company)][k], companyAt(s, t));
        const auto word = std::find_if(speech.begin(), speech.end(), [&](const Speech& w) { return reaches(w, t); });
        if (word != speech.end()) {
            // Something said with feeling is louder than the rest.
            const bool said = t >= word->start && t < word->end;
            out[size_t(Reason::Speech)][k] = said ? 0.5 + 0.5 * upTo(loud[k] - usual - 3, 9) : 0;
        } else if (loud[k] > -55) {
            // A shout, a horn, a splash: far above the half minute around it, and not just the wind getting up.
            const size_t reach = size_t(15 / kMomentStep);
            const double around = middle({loud.begin() + ptrdiff_t(k > reach ? k - reach : 0), loud.begin() + ptrdiff_t(std::min(steps, k + reach))});
            out[size_t(Reason::Sound)][k] = 0.8 * upTo(loud[k] - around - 8, 14);
        }
        // Most of all at the moment it changes, and what comes after is what should be seen.
        const size_t wide = size_t(8 / kMomentStep), late = size_t(2.5 / kMomentStep);
        if (k < late) continue;
        const double now = at(clip.scenery, k - late);
        double most = now;
        for (size_t i = k > late + wide ? k - late - wide : 0; i < std::min(clip.scenery.size(), k - late + wide); ++i) most = std::max(most, at(clip.scenery, i));
        if (now > 0) out[size_t(Reason::Scenery)][k] = 0.7 * upTo(now - 0.05, 0.13) * std::pow(now / most, 3);
    }
    return out;
}

std::vector<Moment> pickMoments(const std::vector<const Evidence*>& clips, const MomentTaste& taste) {
    const double each = std::clamp(taste.each, 2.0, 60.0);
    struct Clip {
        std::array<std::vector<double>, kReasonCount> worth;
        std::vector<Speech> speech;
    };
    std::vector<Clip> all;
    std::vector<Moment> offers;
    for (size_t c = 0; c < clips.size(); ++c) {
        Clip& clip = all.emplace_back(Clip{worthOf(*clips[c]), speechIn(clips[c]->heard, kSensitivity)});
        const double duration = clips[c]->duration, length = std::min(each, duration);
        if (duration < 1) continue;
        const size_t steps = clip.worth[0].size(), wide = std::max(size_t(1), size_t(length / kMomentStep));
        for (size_t k = 0; k + wide <= steps; ++k) {
            Moment m;
            m.clip = int(c);
            m.start = std::min(double(k) * kMomentStep, duration - length);
            m.end = m.start + length;
            double most = 0, sum = 0;
            for (int r = 0; r < kReasonCount; ++r) {
                if (!taste.on[size_t(r)]) continue;
                // Its peak and how much of the time it lasts both count, and best is a peak in the middle.
                double peak = 0, whole = 0;
                for (size_t i = k; i < k + wide; ++i) {
                    const double v = clip.worth[size_t(r)][i], off = std::abs(double(i - k) + 0.5 - double(wide) / 2) / double(wide);
                    peak = std::max(peak, v * (1 - 0.4 * off));
                    whole += v / double(wide);
                }
                const double v = 0.55 * peak + 0.45 * whole;
                sum += v;
                if (v > most) most = v, m.why = Reason(r);
            }
            m.worth = most + 0.3 * (sum - most);
            if (m.worth >= kLeast) offers.push_back(m);
        }
    }
    std::vector<Moment> out;
    std::array<int, kReasonCount> had{};
    double together = 0;
    while (together < taste.together - each / 2 && !offers.empty()) {
        // More of the same counts for less, and so does more from the same minute.
        const auto now = [&](const Moment& m) {
            double v = m.worth * std::pow(0.93, had[size_t(m.why)]);
            for (const Moment& o : out)
                if (o.clip == m.clip) v *= 1 - 0.4 * std::exp(-std::max(0.0, std::max(m.start - o.end, o.start - m.end)) / 20);
            return v;
        };
        size_t best = 0;
        double most = -1;
        for (size_t i = 0; i < offers.size(); ++i)
            if (const double v = now(offers[i]); v > most) best = i, most = v;
        Moment m = offers[best];
        const Evidence& clip = *clips[size_t(m.clip)];
        if (taste.on[size_t(Reason::Speech)]) {
            // Let people finish, and begin with their first word.
            for (const Speech& w : all[size_t(m.clip)].speech) {
                if (w.start < m.start && w.end > m.start && m.start - w.start < kReach) m.start = std::max(0.0, w.start - kBeforeWords);
                if (w.start < m.end && w.end > m.end - kAfterWords && w.end - m.end < kReach) m.end = std::min(clip.duration, w.end + kAfterWords);
            }
            for (const Moment& o : out) {
                if (o.clip != m.clip) continue;
                if (o.end <= m.end && o.end > m.start) m.start = o.end;
                if (o.start >= m.start && o.start < m.end) m.end = o.start;
            }
        }
        if (m.why == Reason::Company) {
            double top = 0;
            for (size_t i = 0; i < clip.company.size(); ++i) {
                double sum = 0;
                for (double t = m.start; t < m.end; t += kMomentStep) sum += companyAt(clip.company[i], t);
                if (sum > top) top = sum, m.company = int(i);
            }
        }
        out.push_back(m);
        ++had[size_t(m.why)];
        together += m.end - m.start;
        std::erase_if(offers, [&](const Moment& o) { return o.clip == m.clip && o.end > m.start - kApart && o.start < m.end + kApart; });
    }
    std::sort(out.begin(), out.end(), [](const Moment& a, const Moment& b) { return a.clip != b.clip ? a.clip < b.clip : a.start < b.start; });
    return out;
}

}  // namespace e360
