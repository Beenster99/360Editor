#include "clean/SoundCleaner.h"

#include "clean/WindFilter.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <utility>

namespace e360 {
namespace {

constexpr int kRate = 48000;

// DPDFNet: hears a hundredth of a second at a time and gives back only the voice in it.
struct VoiceModel {
    static constexpr int kSize = 960, kHop = kSize / 2, kBins = kHop + 1;
    static constexpr int kLate = 4 * kHop;  // it looks this far ahead
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "360Editor"};
    Ort::Session session{nullptr};
    std::vector<float> begin;  // its memory before the first sound

    explicit VoiceModel(const std::filesystem::path& file) {
        env.DisableTelemetryEvents();
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(1);
        options.SetInterOpNumThreads(1);
        options.AddConfigEntry("session.set_denormal_as_zero", "1");
        session = Ort::Session(env, file.c_str(), options);
        const Ort::AllocatorWithDefaultOptions memory;
        const auto meta = session.GetModelMetadata();
        const auto text = [&](const char* key) {
            const auto value = meta.LookupCustomMetadataMapAllocated(key, memory);
            if (!value) throw std::runtime_error(std::string("no ") + key);
            return std::string(value.get());
        };
        if (text("n_fft") != "960" || text("hop_length") != "480") throw std::runtime_error("another kind of model");
        begin.resize(size_t(std::stoi(text("state_size"))));
        const auto put = [&](const char* key, size_t at) {
            std::istringstream in(text(key));
            for (std::string number; std::getline(in, number, ',') && at < begin.size(); ++at) begin[at] = std::stof(number);
        };
        put("erb_norm_init", 0);
        put("spec_norm_init", size_t(std::stoi(text("erb_norm_state_size"))));
    }
};

std::mutex modelMutex;
std::filesystem::path modelFile;
std::shared_ptr<VoiceModel> model;

std::shared_ptr<VoiceModel> voiceModel() {
    std::lock_guard lock(modelMutex);
    if (!model && !modelFile.empty()) try {
        model = std::make_shared<VoiceModel>(modelFile);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "voices can't be told from noise: %s\n", e.what());
        modelFile.clear();
    }
    return model;
}

// The voice in one channel.
class VoiceFinder {
public:
    explicit VoiceFinder(std::shared_ptr<VoiceModel> m) : m_model(std::move(m)), m_state(m_model->begin), m_next(m_state.size()) {
        for (int i = 0; i < VoiceModel::kSize; ++i) {
            const double s = std::sin(3.14159265358979 * (i + 0.5) / VoiceModel::kSize);
            m_window[size_t(i)] = float(std::sin(3.14159265358979 / 2 * s * s));
        }
    }
    // Takes and gives kHop samples. What comes out belongs kHop + kLate samples earlier.
    void run(const float* in, float* out) {
        constexpr int kHop = VoiceModel::kHop, kSize = VoiceModel::kSize;
        std::copy(m_in.begin() + kHop, m_in.end(), m_in.begin());
        std::copy(in, in + kHop, m_in.begin() + kHop);
        for (int i = 0; i < kSize; ++i) m_spectrum->time()[i] = m_in[size_t(i)] * m_window[size_t(i)];
        m_spectrum->forward();
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<int64_t, 4> shape{1, 1, VoiceModel::kBins, 2};
        const std::array<int64_t, 1> stateShape{int64_t(m_state.size())};
        const auto tensor = [&](float* data, size_t count, const auto& s) { return Ort::Value::CreateTensor(memory, data, count, s.data(), s.size()); };
        const Ort::Value inputs[] = {tensor(m_spectrum->bin(0), size_t(VoiceModel::kBins) * 2, shape), tensor(m_state.data(), m_state.size(), stateShape)};
        Ort::Value outputs[] = {tensor(m_found.data(), m_found.size(), shape), tensor(m_next.data(), m_next.size(), stateShape)};
        const char *names[] = {"spec", "state_in"}, *results[] = {"spec_e", "state_out"};
        try {
            m_model->session.Run(Ort::RunOptions{nullptr}, names, inputs, 2, results, outputs, 2);
            std::swap(m_state, m_next);
        } catch (const Ort::Exception&) {
            m_found.fill(0);  // no voice, rather than no program
        }
        std::copy(m_found.begin(), m_found.end(), m_spectrum->bin(0));
        m_spectrum->backward();
        for (int i = 0; i < kHop; ++i) {
            out[i] = m_tail[size_t(i)] + m_spectrum->time()[i] * m_window[size_t(i)];
            m_tail[size_t(i)] = m_spectrum->time()[i + kHop] * m_window[size_t(i + kHop)];
        }
    }

private:
    std::shared_ptr<VoiceModel> m_model;
    std::vector<float> m_state, m_next;
    std::shared_ptr<Spectrum> m_spectrum = std::make_shared<Spectrum>(VoiceModel::kSize);  // copies take turns with it
    std::array<float, VoiceModel::kSize> m_window{}, m_in{};
    std::array<float, VoiceModel::kHop> m_tail{};
    std::array<float, size_t(VoiceModel::kBins) * 2> m_found{};
};

// One channel from start to end: the voice is set apart, the rest is cleaned or made softer, and both are put together.
class Channel {
public:
    Channel(const SoundCleaning& how, const std::shared_ptr<VoiceModel>& m) : m_rest(m ? 1 - how.others : 1) {
        if (m) m_finder.emplace(m);
        if (how.wind > 0 && m_rest > 0) m_wind.emplace(how.wind);
        m_early = m ? VoiceModel::kHop + VoiceModel::kLate : 0;
    }
    // kHop samples.
    void run(const float* in, std::vector<float>& out) {
        constexpr int kHop = VoiceModel::kHop;
        m_in.insert(m_in.end(), in, in + kHop);
        std::array<float, kHop> voice{};
        if (m_finder) m_finder->run(in, voice.data());
        int from = 0;
        if (m_early > 0) {
            from = std::min(kHop, m_early);
            m_early -= from;
        }
        const auto count = size_t(kHop - from);
        m_voice.insert(m_voice.end(), voice.begin() + from, voice.end());
        for (size_t i = 0; i < count; ++i) m_in[i] -= voice[size_t(from) + i];
        if (m_wind) m_wind->run(m_in.data(), count, m_others);
        else m_others.insert(m_others.end(), m_in.begin(), m_in.begin() + ptrdiff_t(count));
        m_in.erase(m_in.begin(), m_in.begin() + ptrdiff_t(count));
        const size_t ready = std::min(m_others.size(), m_voice.size());
        for (size_t i = 0; i < ready; ++i) out.push_back(m_voice[i] + float(m_rest) * m_others[i]);
        m_others.erase(m_others.begin(), m_others.begin() + ptrdiff_t(ready));
        m_voice.erase(m_voice.begin(), m_voice.begin() + ptrdiff_t(ready));
    }

private:
    double m_rest;
    std::optional<VoiceFinder> m_finder;
    std::optional<WindFilter> m_wind;
    int m_early;
    std::vector<float> m_in, m_voice, m_others;
};

}  // namespace

void setVoiceModel(std::filesystem::path file) {
    std::lock_guard lock(modelMutex);
    if (file == modelFile) return;
    modelFile = std::move(file);
    model.reset();
}

struct SoundCleaner::Impl {
    static constexpr size_t kHop = VoiceModel::kHop;
    SoundCleaning how;
    std::mutex mutex;  // guards everything below
    std::condition_variable wake;
    std::vector<int16_t> in, out;
    int64_t first = 0;  // the clip's sample number of the first sample
    int64_t came = 0;   // samples that went in, without the silence after the end
    int64_t made = 0;   // samples that came out
    bool finished = false, working = false, quit = false;
    std::thread thread;

    size_t waiting() const { return in.size() / 2; }

    void run() {
        const auto voices = voiceModel();
        std::optional<Channel> channel[2];
        channel[0].emplace(how, voices);
        std::vector<int16_t> block;
        std::vector<float> done[2];
        std::unique_lock lock(mutex);
        for (;;) {
            working = false;
            wake.notify_all();
            wake.wait(lock, [&] { return quit || waiting() >= kHop; });
            if (quit) return;
            working = true;
            block.assign(in.begin(), in.begin() + kHop * 2);
            in.erase(in.begin(), in.begin() + kHop * 2);
            lock.unlock();
            std::array<float, kHop> side[2];
            for (size_t i = 0; i < kHop; ++i)
                for (size_t c = 0; c < 2; ++c) side[c][i] = float(block[i * 2 + c]) / 32768;
            // Most microphones are written to both sides. Until the two differ, one is enough work.
            if (!channel[1] && side[0] != side[1]) channel[1] = channel[0];
            for (size_t c = 0; c < 2; ++c) {
                done[c].clear();
                if (channel[c]) channel[c]->run(side[c].data(), done[c]);
            }
            const auto& right = channel[1] ? done[1] : done[0];
            lock.lock();
            for (size_t i = 0; i < done[0].size() && made < came; ++i, ++made) {
                out.push_back(whole(done[0][i]));
                out.push_back(whole(right[i]));
            }
        }
    }
    static int16_t whole(float v) { return int16_t(std::clamp(std::lround(v * 32768), -32768L, 32767L)); }
};

SoundCleaner::SoundCleaner(const SoundCleaning& how) : d(std::make_unique<Impl>()) {
    static_assert(kDelay * kRate > VoiceModel::kHop * 2 + VoiceModel::kLate + WindFilter::kLate + WindFilter::kHop);
    d->how = {std::clamp(how.wind, 0.0, 1.0), std::clamp(how.others, 0.0, 1.0)};
    d->thread = std::thread([this] { d->run(); });
}

SoundCleaner::~SoundCleaner() {
    {
        std::lock_guard lock(d->mutex);
        d->quit = true;
    }
    d->wake.notify_all();
    d->thread.join();
}

void SoundCleaner::push(const std::vector<int16_t>& samples, double time) {
    if (samples.empty()) return;
    std::lock_guard lock(d->mutex);
    if (d->finished) return;
    const auto place = int64_t(std::llround(time * kRate));
    if (d->came == 0) d->first = place;
    // Keep to the clip's time when some of its sound is missing or comes twice. Rounding is not a gap.
    const int64_t gap = place - (d->first + d->came), count = int64_t(samples.size() / 2);
    if (gap > kRate / 50) {
        const int64_t silence = std::min<int64_t>(gap, 10 * kRate);
        d->in.resize(d->in.size() + size_t(silence) * 2);
        d->came += silence;
    }
    const int64_t skip = gap < -kRate / 50 ? std::min(-gap, count) : 0;
    d->in.insert(d->in.end(), samples.begin() + ptrdiff_t(skip * 2), samples.end());
    d->came += count - skip;
    d->wake.notify_all();
}

void SoundCleaner::finish() {
    std::lock_guard lock(d->mutex);
    if (std::exchange(d->finished, true) || d->came == 0) return;
    d->in.resize(d->in.size() + size_t(kDelay * kRate) * 2);  // pushes out the rest
    d->wake.notify_all();
}

std::vector<int16_t> SoundCleaner::take(double& time, double behind) {
    std::unique_lock lock(d->mutex);
    d->wake.wait(lock, [&] { return double(d->waiting()) <= std::max(behind * kRate, double(Impl::kHop - 1)) && (behind > 0 || !d->working); });
    time = double(d->first + d->made - int64_t(d->out.size() / 2)) / kRate;
    return std::exchange(d->out, {});
}

}  // namespace e360
