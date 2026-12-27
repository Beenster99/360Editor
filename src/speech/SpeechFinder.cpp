#include "speech/SpeechFinder.h"

#include "speech/Microphones.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace e360 {
namespace {

constexpr int kRate = kHearRate, kFrame = 512, kContext = 64;  // fixed by the model

// Takes out the rumble of wind and engine below a voice (Butterworth, 150 Hz, fourth order).
class RumbleFilter {
public:
    float operator()(float x) {
        double v = x;
        for (size_t i = 0; i < 2; ++i) {
            constexpr double q[] = {0.541196, 1.306563};
            const double w = 2 * 3.14159265358979 * 150 / kRate, a = std::sin(w) / (2 * q[i]), c = std::cos(w), n = 1 + a;
            const double b0 = (1 + c) / 2 / n, b1 = -(1 + c) / n, a1 = -2 * c / n, a2 = (1 - a) / n;
            auto& s = m_state[i];
            const double y = b0 * v + s[0];
            s[0] = b1 * v - a1 * y + s[1];
            s[1] = b0 * v - a2 * y;
            v = y;
        }
        return float(v);
    }

private:
    std::array<std::array<double, 2>, 2> m_state{};
};

// One microphone.
class Listener {
public:
    Listener(Ort::Session& model, Loudness* loud) : m_model(&model), m_loud(loud) {}

    void hear(const float* samples, size_t count, Heard& heard) {
        for (size_t i = 0; i < count; ++i) {
            m_input[size_t(kContext + m_filled)] = m_rumble(samples[i]);
            if (++m_filled == kFrame) look(heard);
        }
    }

private:
    void look(Heard& heard) {
        m_filled = 0;
        // Brought to an even loudness, as a quiet microphone would otherwise go unheard. It adapts within seconds.
        float most = 0;
        for (int i = 0; i < kFrame; ++i) most = std::max(most, std::abs(m_input[size_t(kContext + i)]));
        m_loudest = std::max({most, m_loudest * 0.997f, 0.01f});
        std::array<float, kContext + kFrame> even;
        for (size_t i = 0; i < even.size(); ++i) even[i] = m_input[i] * 0.9f / m_loudest;

        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<int64_t, 2> inputShape{1, kContext + kFrame};
        const std::array<int64_t, 3> stateShape{2, 1, 128};
        int64_t rate = kRate;
        Ort::Value in[] = {Ort::Value::CreateTensor(memory, even.data(), even.size(), inputShape.data(), inputShape.size()),
                           Ort::Value::CreateTensor(memory, m_state.data(), m_state.size(), stateShape.data(), stateShape.size()),
                           Ort::Value::CreateTensor(memory, &rate, 1, nullptr, 0)};
        const char* names[] = {"input", "state", "sr"};
        const char* outputs[] = {"output", "stateN"};
        const auto out = m_model->Run({}, names, in, std::size(in), outputs, std::size(outputs));
        const float sure = out[0].GetTensorData<float>()[0];
        std::copy_n(out[1].GetTensorData<float>(), m_state.size(), m_state.begin());
        std::copy_n(m_input.end() - kContext, kContext, m_input.begin());

        const size_t at = size_t((double(m_frames) + 0.5) * kFrame / kRate / kHeardStep);
        if (heard.size() <= at) heard.resize(at + 1);
        if (m_loud) {
            double power = 0;
            for (int i = 0; i < kFrame; ++i) power += double(m_input[size_t(kContext + i)]) * m_input[size_t(kContext + i)];
            if (m_loud->size() <= at) m_loud->resize(at + 1, kSilent);
            (*m_loud)[at] = std::max((*m_loud)[at], float(10 * std::log10(power / kFrame + 1e-9)));
        }
        heard[at] = std::max(heard[at], uint8_t(std::lround(std::clamp(sure, 0.f, 1.f) * 255)));
        ++m_frames;
    }

    Ort::Session* m_model;
    Loudness* m_loud;
    RumbleFilter m_rumble;
    std::array<float, kContext + kFrame> m_input{};
    std::array<float, 256> m_state{};
    float m_loudest = 0;
    int m_filled = 0;
    int64_t m_frames = 0;
};

}  // namespace

std::optional<std::vector<Heard>> findSpeechEach(const std::filesystem::path& clip, std::span<const char> model, const std::atomic<bool>& cancel,
                                                 const std::function<void(double)>& progress, std::string& error, Loudness* loud) try {
    Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "360Editor");
    env.DisableTelemetryEvents();  // nothing about anyone's footage leaves the computer
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);  // it is too small to share out
    Ort::Session session(env, model.data(), model.size(), options);

    std::vector<Heard> heard;
    std::vector<Listener> listeners;
    const bool done = hearMicrophones(clip, cancel, progress, error, [&](size_t first, const std::vector<std::span<const float>>& microphones) {
        while (listeners.size() < first + microphones.size()) listeners.emplace_back(session, loud);
        heard.resize(listeners.size());
        for (size_t c = 0; c < microphones.size(); ++c) {
            // One microphone written to both sides needs hearing only once.
            if (c > 0 && std::equal(microphones[c].begin(), microphones[c].end(), microphones[0].begin())) {
                listeners[first + c] = listeners[first];
                heard[first + c] = heard[first];
                continue;
            }
            listeners[first + c].hear(microphones[c].data(), microphones[c].size(), heard[first + c]);
        }
    });
    if (!done) return {};
    if (std::all_of(heard.begin(), heard.end(), [](const Heard& h) { return h.empty(); })) {
        error = "No sound could be read from this clip.";
        return {};
    }
    return heard;
} catch (const std::exception& e) {
    error = std::string("Listening to the clip stopped because of a fault: ") + e.what();
    return {};
}

Heard surest(const std::vector<Heard>& each) {
    Heard all;
    for (const Heard& h : each) {
        if (all.size() < h.size()) all.resize(h.size());
        for (size_t i = 0; i < h.size(); ++i) all[i] = std::max(all[i], h[i]);
    }
    return all;
}

std::optional<Heard> findSpeech(const std::filesystem::path& clip, std::span<const char> model, const std::atomic<bool>& cancel,
                                const std::function<void(double)>& progress, std::string& error, Loudness* loud) {
    const auto each = findSpeechEach(clip, model, cancel, progress, error, loud);
    if (!each) return {};
    return surest(*each);
}

}  // namespace e360
