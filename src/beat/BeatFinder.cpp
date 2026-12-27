#include "beat/BeatFinder.h"

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/tx.h>
#include <libswresample/swresample.h>
}
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <thread>

namespace e360 {
namespace {

// All fixed by the model, which must get exactly the picture of the sound it was trained on.
constexpr int kRate = 22050, kWindow = 1024, kHop = 441, kBins = kWindow / 2 + 1, kPitches = 128;
constexpr int kFramesASecond = kRate / kHop;
constexpr int kChunk = 1500, kBorder = 6;  // what it says about the first and last frames of a chunk is not used

struct SwrFree { void operator()(SwrContext* p) const { swr_free(&p); } };
struct TxFree { void operator()(AVTXContext* p) const { av_tx_uninit(&p); } };
struct AvFree { void operator()(void* p) const { av_free(p); } };

std::vector<int16_t> toMono(const SoundFile& sound, const std::atomic<bool>& cancel) {
    const AVChannelLayout from = AV_CHANNEL_LAYOUT_STEREO, to = AV_CHANNEL_LAYOUT_MONO;
    SwrContext* made = nullptr;
    swr_alloc_set_opts2(&made, &to, AV_SAMPLE_FMT_S16, kRate, &from, AV_SAMPLE_FMT_S16, SoundFile::kRate, 0, nullptr);
    const std::unique_ptr<SwrContext, SwrFree> swr(made);
    if (!made || swr_init(made) < 0) throw std::runtime_error("the sound could not be converted");
    std::vector<int16_t> out;
    out.reserve(size_t(sound.length() * kRate / SoundFile::kRate + 64));
    constexpr int kStep = 1 << 16;
    std::vector<int16_t> part(kStep);
    auto* room = reinterpret_cast<uint8_t*>(part.data());
    int n = 0;
    for (int64_t i = 0; i < sound.length() && !cancel; i += kStep) {
        const auto* in = reinterpret_cast<const uint8_t*>(sound.samples.data() + i * 2);
        n = swr_convert(made, &room, kStep, &in, int(std::min<int64_t>(kStep, sound.length() - i)));
        if (n > 0) out.insert(out.end(), part.begin(), part.begin() + n);
    }
    while (!cancel && (n = swr_convert(made, &room, kStep, nullptr, 0)) > 0) out.insert(out.end(), part.begin(), part.begin() + n);
    return out;
}

// How loud each of 128 pitches is, a fiftieth of a second at a time.
class Spectrum {
public:
    explicit Spectrum(const std::vector<int16_t>& sound)
        : m_sound(sound), m_in(static_cast<float*>(av_malloc(kWindow * sizeof(float)))),
          m_out(static_cast<AVComplexFloat*>(av_malloc(kBins * sizeof(AVComplexFloat)))) {
        AVTXContext* made = nullptr;
        const float scale = 1;
        if (!m_in || !m_out || av_tx_init(&made, &m_transform, AV_TX_FLOAT_RDFT, 0, kWindow, &scale, 0) < 0) throw std::runtime_error("no Fourier transform");
        m_tx.reset(made);
        for (int i = 0; i < kWindow; ++i) m_shape[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / kWindow));
        // Slaney's scale of pitches: even steps up to 1000 Hz, and even ratios above.
        const auto pitchOf = [](double hz) { return hz < 1000 ? hz * 3 / 200 : 15 + std::log(hz / 1000) * 27 / std::log(6.4); };
        const auto hzOf = [](double pitch) { return pitch < 15 ? pitch * 200 / 3 : 1000 * std::exp((pitch - 15) * std::log(6.4) / 27); };
        const double low = pitchOf(30), high = pitchOf(11000);
        std::array<double, kPitches + 2> at;
        for (int i = 0; i < kPitches + 2; ++i) at[size_t(i)] = hzOf(low + (high - low) * i / (kPitches + 1));
        for (int p = 0; p < kPitches; ++p) {
            const double a = at[size_t(p)], b = at[size_t(p + 1)], c = at[size_t(p + 2)];
            for (int k = 0; k < kBins; ++k) {
                const double hz = double(k) * kRate / kWindow, share = std::min((hz - a) / (b - a), (c - hz) / (c - b));
                if (share > 0) m_shares.push_back({p, k, float(share)});
            }
        }
    }

    int64_t frames() const { return m_sound.empty() ? 0 : 1 + int64_t(m_sound.size()) / kHop; }

    void frame(int64_t index, float* to) {
        const int64_t count = int64_t(m_sound.size());
        for (int i = 0; i < kWindow; ++i) {
            // Mirrored at both ends.
            int64_t at = std::abs(index * kHop - kWindow / 2 + i);
            if (at >= count) at = std::max<int64_t>(0, 2 * count - 2 - at);
            m_in.get()[i] = m_shape[size_t(i)] * float(m_sound[size_t(std::min(at, count - 1))]) / 32768;
        }
        m_transform(m_tx.get(), m_out.get(), m_in.get(), sizeof(float));
        std::array<float, kBins> level;
        for (int k = 0; k < kBins; ++k) level[size_t(k)] = std::hypot(m_out.get()[k].re, m_out.get()[k].im) / 32;  // the root of the window
        std::fill_n(to, kPitches, 0.f);
        for (const Share& s : m_shares) to[s.pitch] += level[size_t(s.bin)] * s.share;
        for (int p = 0; p < kPitches; ++p) to[p] = std::log1p(1000 * to[p]);
    }

private:
    struct Share { int pitch, bin; float share; };
    const std::vector<int16_t>& m_sound;
    std::array<float, kWindow> m_shape;
    std::vector<Share> m_shares;
    std::unique_ptr<float, AvFree> m_in;
    std::unique_ptr<AVComplexFloat, AvFree> m_out;
    std::unique_ptr<AVTXContext, TxFree> m_tx;
    av_tx_fn m_transform = nullptr;
};

double median(std::vector<double> v) {
    if (v.empty()) return 0;
    const auto mid = v.begin() + int64_t(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

// The usual time between beats around beat `i`.
double usualGap(const std::vector<double>& times, size_t i) {
    std::vector<double> gaps;
    for (size_t k = i > 6 ? i - 6 : 1; k <= std::min(times.size() - 1, i + 6); ++k)
        if (k > 0) gaps.push_back(times[k] - times[k - 1]);
    return median(std::move(gaps));
}

struct Peak { double time; float sure; };

std::vector<Peak> peaks(std::span<const float> v) {
    std::vector<Peak> out;
    const auto n = int64_t(v.size());
    for (int64_t i = 0; i < n; ++i) {
        const float x = v[size_t(i)];
        if (x <= 0) continue;
        bool top = true;
        for (int64_t k = std::max<int64_t>(0, i - 3); k <= std::min(n - 1, i + 3) && top; ++k) top = k < i ? v[size_t(k)] < x : v[size_t(k)] <= x;
        if (!top) continue;
        // The top lies between frames, as its neighbours show.
        double off = 0;
        if (i > 0 && i + 1 < n) {
            const double a = v[size_t(i - 1)], b = v[size_t(i + 1)], bend = a - 2.0 * x + b;
            if (bend < 0) off = std::clamp((a - b) / (2 * bend), -0.5, 0.5);
        }
        out.push_back({(double(i) + off) / kFramesASecond, x});
    }
    return out;
}

}  // namespace

double Beats::tempo() const {
    if (times.size() < 3) return 0;
    std::vector<double> gaps;
    for (size_t i = 1; i < times.size(); ++i) gaps.push_back(times[i] - times[i - 1]);
    // The middle half on average, as single gaps are only known to a few thousandths of a second.
    std::sort(gaps.begin(), gaps.end());
    double sum = 0;
    const size_t a = gaps.size() / 4, b = std::max(a + 1, gaps.size() - gaps.size() / 4);
    for (size_t i = a; i < b; ++i) sum += gaps[i];
    return 60 * double(b - a) / sum;
}

std::vector<double> Beats::bars() const {
    std::vector<double> out;
    for (size_t i = 0; i < times.size(); ++i)
        if (first[i]) out.push_back(times[i]);
    return out;
}

Beats Beats::counted(int rate, int shift) const {
    Beats out;
    if (times.empty()) return out;
    const auto n = int64_t(times.size());
    std::vector<uint8_t> starts(times.size());
    for (int64_t i = 0; i < n; ++i)
        if (first[size_t(i)] && i + shift >= 0 && i + shift < n) starts[size_t(i + shift)] = 1;
    // The beats before the first bar are counted back from it.
    const auto one = std::find(starts.begin(), starts.end(), 1);
    int64_t since = one == starts.end() ? 0 : one - starts.begin();
    since = since % 2;  // so that it is even where the first bar begins
    for (int64_t i = 0; i < n; ++i) {
        since = starts[size_t(i)] ? 0 : i == 0 ? since : since + 1;
        if (rate < 0 && since % 2) continue;
        out.times.push_back(times[size_t(i)]);
        out.first.push_back(starts[size_t(i)]);
        if (rate > 0 && i + 1 < n) {
            out.times.push_back((times[size_t(i)] + times[size_t(i + 1)]) / 2);
            out.first.push_back(0);
        }
    }
    return out;
}

Beats readBeats(std::span<const float> beat, std::span<const float> downbeat) {
    std::vector<Peak> found = peaks(beat);
    Beats out;
    // Of two that are much too close together, the surer one is the beat.
    for (bool again = true; again && found.size() > 4;) {
        again = false;
        std::vector<double> times;
        for (const Peak& p : found) times.push_back(p.time);
        for (size_t i = 1; i < found.size(); ++i) {
            if (times[i] - times[i - 1] > 0.6 * usualGap(times, i)) continue;
            found.erase(found.begin() + int64_t(found[i].sure < found[i - 1].sure ? i : i - 1));
            again = true;
            break;
        }
    }
    std::vector<double> times;
    for (const Peak& p : found) times.push_back(p.time);
    for (size_t i = 0; i < times.size(); ++i) {
        if (i > 0) {
            // Where a few are missing in an even row, they are put back.
            const double gap = times[i] - times[i - 1], usual = usualGap(times, i), fits = usual > 0 ? gap / usual : 1;
            const int steps = int(std::lround(fits));
            if (steps >= 2 && steps <= 8 && std::abs(fits - steps) < 0.25)
                for (int k = 1; k < steps; ++k) out.times.push_back(times[i - 1] + gap * k / steps);
        }
        out.times.push_back(times[i]);
    }
    out.first.assign(out.times.size(), 0);
    if (out.times.size() < 2) return out;

    std::vector<size_t> bars;
    for (const Peak& p : peaks(downbeat)) {
        const auto after = std::lower_bound(out.times.begin(), out.times.end(), p.time);
        size_t i = size_t(after - out.times.begin());
        if (i == out.times.size() || (i > 0 && p.time - out.times[i - 1] < out.times[i] - p.time)) --i;
        if (std::abs(out.times[i] - p.time) > 0.1) continue;
        if (bars.empty() || i >= bars.back() + 2) bars.push_back(i);
    }
    // How many beats most bars have.
    std::map<size_t, int> counts;
    for (size_t i = 1; i < bars.size(); ++i) ++counts[bars[i] - bars[i - 1]];
    size_t size = 4;
    int most = 0;
    for (const auto& [beats, times] : counts)
        if (beats <= 7 && times > most) size = beats, most = times;
    if (bars.empty()) bars.push_back(0);
    for (size_t i = bars.front() % size; i < bars.front(); i += size) out.first[i] = 1;
    for (size_t b = 0; b < bars.size(); ++b) {
        const size_t end = b + 1 < bars.size() ? bars[b + 1] : out.times.size();
        // A bar that was missed gets its place, but never leaves a single beat over.
        for (size_t i = bars[b]; i < end; i += size)
            if (i == bars[b] || end - i > 1) out.first[i] = 1;
    }
    return out;
}

std::optional<Beats> findBeats(const SoundFile& sound, std::span<const char> model, const std::atomic<bool>& cancel,
                               const std::function<void(double)>& progress, std::string& error) try {
    Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "360Editor");
    env.DisableTelemetryEvents();  // nothing about anyone's music leaves the computer
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(int(std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u)));  // the preview may be playing
    Ort::Session session(env, model.data(), model.size(), options);

    const std::vector<int16_t> mono = toMono(sound, cancel);
    Spectrum spectrum(mono);
    const int64_t frames = spectrum.frames();
    std::vector<float> beat(size_t(frames), -1000.f), downbeat = beat, in(size_t(kChunk) * kPitches);
    const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    // Chunks overlap by the borders. The last one is moved back to be a full one.
    for (int64_t done = 0; done < frames && !cancel;) {
        const int64_t start = std::max<int64_t>(-kBorder, std::min(done - kBorder, frames + kBorder - kChunk));
        std::fill(in.begin(), in.end(), 0.f);
        for (int64_t i = std::max<int64_t>(0, start); i < std::min(frames, start + kChunk) && !cancel; ++i) spectrum.frame(i, &in[size_t((i - start) * kPitches)]);
        if (cancel) break;
        const std::array<int64_t, 3> shape{1, kChunk, kPitches};
        const Ort::Value input = Ort::Value::CreateTensor(memory, in.data(), in.size(), shape.data(), shape.size());
        const char* names[] = {"spect"};
        const char* outputs[] = {"beat", "downbeat"};
        const auto out = session.Run({}, names, &input, 1, outputs, 2);
        const float *b = out[0].GetTensorData<float>(), *d = out[1].GetTensorData<float>();
        const int64_t end = std::min(frames, start + kChunk - kBorder);
        for (int64_t i = done; i < end; ++i) beat[size_t(i)] = b[i - start], downbeat[size_t(i)] = d[i - start];
        done = end;
        progress(double(done) / double(frames));
    }
    if (cancel) return {};
    Beats beats = readBeats(beat, downbeat);
    if (beats.times.size() < 8) {
        error = "No steady beat could be heard in this file.";
        return {};
    }
    return beats;
} catch (const std::exception& e) {
    error = std::string("Listening for the beat stopped because of a fault: ") + e.what();
    return {};
}

}  // namespace e360
