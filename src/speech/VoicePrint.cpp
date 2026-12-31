#include "speech/VoicePrint.h"

#include "speech/Microphones.h"
#include "speech/RumbleFilter.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace e360 {
namespace {

constexpr size_t kWindow = size_t(kHearRate * 3 / 2), kHop = size_t(kHearRate * kVoiceStep);  // samples
constexpr size_t kFrame = 400, kShift = 160, kSpectrum = 512, kBands = 80;  // what the model was taught with
constexpr size_t kFrames = 1 + (kWindow - kFrame) / kShift, kBatch = 16;

void transform(std::array<std::complex<double>, kSpectrum>& a) {
    for (size_t i = 1, j = 0; i < kSpectrum; ++i) {
        size_t bit = kSpectrum / 2;
        for (; j & bit; bit /= 2) j ^= bit;
        if (i < (j ^= bit)) std::swap(a[i], a[j]);
    }
    for (size_t length = 2; length <= kSpectrum; length *= 2) {
        const std::complex<double> turn = std::polar(1.0, -2 * 3.14159265358979 / double(length));
        for (size_t i = 0; i < kSpectrum; i += length) {
            std::complex<double> w = 1;
            for (size_t k = 0; k < length / 2; ++k, w *= turn) {
                const auto even = a[i + k], odd = a[i + k + length / 2] * w;
                a[i + k] = even + odd;
                a[i + k + length / 2] = even - odd;
            }
        }
    }
}

// Loudness in 80 bands for every hundredth of a second, as Kaldi works it out, less the average of each band.
class Bands {
public:
    Bands() {
        const auto mel = [](double hertz) { return 1127 * std::log(1 + hertz / 700); };
        const double low = mel(20), step = (mel(kHearRate / 2.0) - low) / (kBands + 1);
        for (size_t b = 0; b < kBands; ++b)
            for (size_t k = 0; k < kSpectrum / 2; ++k) {
                const double at = (mel(double(k) * kHearRate / kSpectrum) - low) / step - double(b), w = std::min(at, 2 - at);
                if (w > 0) m_weights[b].push_back({k, w});
            }
        for (size_t i = 0; i < kFrame; ++i) m_shape[i] = std::pow(0.5 - 0.5 * std::cos(2 * 3.14159265358979 * double(i) / (kFrame - 1)), 0.85);
    }

    void of(const float* samples, float* out) const {
        std::array<double, kBands> sum{};
        std::array<std::complex<double>, kSpectrum> a;
        for (size_t f = 0; f < kFrames; ++f) {
            const float* x = samples + f * kShift;
            double mean = 0;
            for (size_t i = 0; i < kFrame; ++i) mean += x[i];
            mean /= kFrame;
            a.fill(0);
            for (size_t i = 0; i < kFrame; ++i) a[i] = ((x[i] - mean) - 0.97 * (x[i ? i - 1 : 0] - mean)) * m_shape[i];
            transform(a);
            for (size_t b = 0; b < kBands; ++b) {
                double power = 0;
                for (const auto& [k, w] : m_weights[b]) power += w * std::norm(a[k]);
                const double v = std::log(std::max(power, 1.2e-7));
                out[f * kBands + b] = float(v);
                sum[b] += v;
            }
        }
        for (size_t f = 0; f < kFrames; ++f)
            for (size_t b = 0; b < kBands; ++b) out[f * kBands + b] -= float(sum[b] / kFrames);
    }

private:
    std::array<std::vector<std::pair<size_t, double>>, kBands> m_weights;
    std::array<double, kFrame> m_shape{};
};

double dot(const std::vector<double>& a, const std::vector<double>& b) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += a[i] * b[i];
    return sum;
}

// The model's many numbers boiled down to the few in which the voices of this clip differ. Angles between them stay.
void boilDown(const std::vector<std::vector<double>>& prints, VoiceLooks& looks) {
    const size_t size = prints.front().size();
    std::vector<std::vector<double>> spread(size, std::vector<double>(size));
    for (const auto& p : prints)
        for (size_t i = 0; i < size; ++i)
            for (size_t j = 0; j < size; ++j) spread[i][j] += p[i] * p[j];
    std::vector<std::vector<double>> axes(std::min(VoiceLook::kSize, size), std::vector<double>(size));
    uint32_t dice = 1;
    for (auto& axis : axes)
        for (double& v : axis) v = double((dice = dice * 1664525u + 1013904223u) >> 8) / (1 << 23) - 1;
    for (int round = 0; round < 40; ++round)
        for (size_t a = 0; a < axes.size(); ++a) {
            std::vector<double> next(size);
            for (size_t i = 0; i < size; ++i) next[i] = dot(spread[i], axes[a]) + 1e-9 * axes[a][i];
            for (size_t b = 0; b < a; ++b) {
                const double along = dot(next, axes[b]);
                for (size_t i = 0; i < size; ++i) next[i] -= along * axes[b][i];
            }
            const double length = std::sqrt(std::max(dot(next, next), 1e-30));
            for (size_t i = 0; i < size; ++i) axes[a][i] = next[i] / length;
        }
    for (size_t n = 0; n < prints.size(); ++n) {
        std::array<double, VoiceLook::kSize> few{};
        double length = 1e-12;
        for (size_t a = 0; a < axes.size(); ++a) few[a] = dot(prints[n], axes[a]), length += few[a] * few[a];
        for (size_t a = 0; a < few.size(); ++a) looks[n].like[a] = int8_t(std::lround(few[a] / std::sqrt(length) * 127));
    }
}

}  // namespace

std::optional<VoiceLooks> findVoices(const std::filesystem::path& clip, const std::vector<Speech>& speech, const std::filesystem::path& model,
                                     const std::atomic<bool>& cancel, const std::function<void(double)>& progress, std::string& error) try {
    if (!std::filesystem::exists(model)) {
        error = "The file that tells voices apart is missing: tracker/speakers.onnx. Unpack 360Editor again, all of it.";
        return {};
    }
    Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "360Editor");
    env.DisableTelemetryEvents();
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(int(std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u)));
    Ort::Session session(env, model.c_str(), options);
    const Bands bands;

    VoiceLooks looks;
    std::vector<std::vector<double>> prints;
    std::vector<float> batch;
    const auto run = [&] {
        if (batch.empty()) return;
        const std::array<int64_t, 3> shape{int64_t(batch.size() / (kFrames * kBands)), int64_t(kFrames), int64_t(kBands)};
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const Ort::Value in = Ort::Value::CreateTensor(memory, batch.data(), batch.size(), shape.data(), shape.size());
        const char* names[] = {"x"};
        const char* outputs[] = {"embedding"};
        const auto out = session.Run({}, names, &in, 1, outputs, 1);
        const auto size = size_t(out[0].GetTensorTypeAndShapeInfo().GetShape()[1]);
        const float* v = out[0].GetTensorData<float>();
        for (int64_t i = 0; i < shape[0]; ++i, v += size) {
            std::vector<double> print(v, v + size);
            const double length = std::sqrt(std::max(dot(print, print), 1e-30));
            for (double& x : print) x /= length;
            prints.push_back(std::move(print));
        }
        batch.clear();
    };

    // The latest second and a half, both microphones together and each by itself.
    std::array<RumbleFilter, 2> rumble;
    std::array<std::vector<float>, 2> side;
    std::vector<float> both;
    std::array<float, 2> before{};
    size_t given = 0, near = 0;  // samples let go of; the first stretch that may still matter
    const bool done = hearMicrophones(clip, cancel, progress, error, [&](size_t first, const std::vector<std::span<const float>>& microphones) {
        if (first != 0) return;  // another sound track says nothing new about whose voice it is
        for (size_t i = 0; i < microphones[0].size(); ++i) {
            float sum = 0;
            for (size_t c = 0; c < std::min<size_t>(2, microphones.size()); ++c) {
                const float v = rumble[c](microphones[c][i]);
                sum += v;
                side[c].push_back(v - 0.97f * std::exchange(before[c], v));  // where voices are, more than wind
            }
            both.push_back(sum);
            if (both.size() < kWindow) continue;
            const double from = double(given) / kHearRate, to = from + double(kWindow) / kHearRate, middle = (from + to) / 2;
            while (near < speech.size() && speech[near].end <= from) ++near;
            double spoken = 0;
            bool shortOne = false;
            for (size_t s = near; s < speech.size() && speech[s].start < to; ++s) {
                spoken += std::min(to, speech[s].end) - std::max(from, speech[s].start);
                shortOne = shortOne || (speech[s].start <= middle && speech[s].end > middle && speech[s].end - speech[s].start < 1.5);
            }
            if (spoken >= (shortOne ? 0.5 : 0.9)) {
                VoiceLook look;
                look.time = middle;
                if (microphones.size() > 1) {
                    std::array<double, 2> power{1e-9, 1e-9};
                    for (size_t c = 0; c < 2; ++c)
                        for (const float v : side[c]) power[c] += double(v) * v;
                    look.side = int8_t(std::lround(std::clamp(10 * std::log10(power[0] / power[1]), -60.0, 60.0)));
                }
                looks.push_back(look);
                batch.resize(batch.size() + kFrames * kBands);
                bands.of(both.data(), batch.data() + batch.size() - kFrames * kBands);
                if (batch.size() == kBatch * kFrames * kBands) run();
            }
            both.erase(both.begin(), both.begin() + ptrdiff_t(kHop));
            for (auto& s : side)
                if (!s.empty()) s.erase(s.begin(), s.begin() + ptrdiff_t(kHop));
            given += kHop;
        }
    });
    if (!done) return {};
    run();
    if (!prints.empty()) boilDown(prints, looks);
    return looks;
} catch (const std::exception& e) {
    error = std::string("Telling the voices apart stopped because of a fault: ") + e.what();
    return {};
}

}  // namespace e360
