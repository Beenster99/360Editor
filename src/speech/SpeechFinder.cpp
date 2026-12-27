#include "speech/SpeechFinder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <stdexcept>

namespace e360 {
namespace {

constexpr int kRate = 16000, kFrame = 512, kContext = 64;  // fixed by the model
constexpr int kMostChannels = 4;

struct FormatFree { void operator()(AVFormatContext* p) const { avformat_close_input(&p); } };
struct CodecFree { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
struct FrameFree { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct PacketFree { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct SwrFree { void operator()(SwrContext* p) const { swr_free(&p); } };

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
    void skip(int64_t samples, Heard& heard) {
        const float silence = 0;
        for (; samples > 0; --samples) hear(&silence, 1, heard);
    }
    int64_t heardSamples() const { return m_frames * kFrame + m_filled; }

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

// One sound track of the file, which may hold several microphones.
struct Track {
    int index = 0;
    double timeBase = 0;
    std::unique_ptr<AVCodecContext, CodecFree> codec;
    std::unique_ptr<SwrContext, SwrFree> swr;
    std::vector<Listener> microphones;
    std::vector<std::vector<float>> samples;
};

}  // namespace

std::optional<Heard> findSpeech(const std::filesystem::path& clip, std::span<const char> model, const std::atomic<bool>& cancel,
                                const std::function<void(double)>& progress, std::string& error, Loudness* loud) try {
    Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "360Editor");
    env.DisableTelemetryEvents();  // nothing about anyone's footage leaves the computer
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);  // it is too small to share out
    Ort::Session session(env, model.data(), model.size(), options);

    const auto name = clip.u8string();
    AVFormatContext* raw = nullptr;
    if (avformat_open_input(&raw, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr) < 0) {
        error = "The clip could not be opened.";
        return {};
    }
    const std::unique_ptr<AVFormatContext, FormatFree> format(raw);
    avformat_find_stream_info(raw, nullptr);
    const double start = raw->start_time == AV_NOPTS_VALUE ? 0 : double(raw->start_time) / AV_TIME_BASE;  // as ClipReader does
    const double length = raw->duration > 0 ? double(raw->duration) / AV_TIME_BASE : 0;
    std::vector<Track> tracks;
    for (unsigned i = 0; i < raw->nb_streams; ++i) {
        AVStream* s = raw->streams[i];
        s->discard = AVDISCARD_ALL;  // skips the pictures without reading them
        if (s->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) continue;
        const AVCodec* decoder = avcodec_find_decoder(s->codecpar->codec_id);
        if (!decoder) continue;
        Track t;
        t.index = int(i);
        t.timeBase = av_q2d(s->time_base);
        t.codec.reset(avcodec_alloc_context3(decoder));
        avcodec_parameters_to_context(t.codec.get(), s->codecpar);
        t.codec->pkt_timebase = s->time_base;
        if (avcodec_open2(t.codec.get(), decoder, nullptr) < 0) continue;
        s->discard = AVDISCARD_DEFAULT;
        tracks.push_back(std::move(t));
    }
    if (tracks.empty()) {
        error = "This clip has no sound to listen to.";
        return {};
    }

    Heard heard;
    const std::unique_ptr<AVFrame, FrameFree> frame(av_frame_alloc());
    const std::unique_ptr<AVPacket, PacketFree> packet(av_packet_alloc());
    const auto listen = [&](Track& t) {
        while (avcodec_receive_frame(t.codec.get(), frame.get()) >= 0) {
            const int channels = frame->ch_layout.nb_channels;
            if (!t.swr) {
                SwrContext* made = nullptr;
                swr_alloc_set_opts2(&made, &frame->ch_layout, AV_SAMPLE_FMT_FLTP, kRate, &frame->ch_layout, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr);
                t.swr.reset(made);
                if (!made || swr_init(made) < 0) throw std::runtime_error("the sound could not be converted");
                t.samples.resize(size_t(channels));
                for (int c = 0; c < std::min(channels, kMostChannels); ++c) t.microphones.emplace_back(session, loud);
            }
            if (channels != int(t.samples.size())) { av_frame_unref(frame.get()); continue; }
            // Each sample goes where its time says, whatever is missing before it.
            if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
                const double time = double(frame->best_effort_timestamp) * t.timeBase - start;
                const auto missing = int64_t(time * kRate) - t.microphones[0].heardSamples();
                if (missing > kRate / 20 && time < length + 1)
                    for (Listener& m : t.microphones) m.skip(missing, heard);
            }
            const int room = swr_get_out_samples(t.swr.get(), frame->nb_samples);
            std::vector<uint8_t*> to;
            for (auto& s : t.samples) {
                s.resize(size_t(std::max(1, room)));
                to.push_back(reinterpret_cast<uint8_t*>(s.data()));
            }
            const int n = swr_convert(t.swr.get(), to.data(), room, const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
            for (size_t c = 0; n > 0 && c < t.microphones.size(); ++c) {
                // One microphone written to both sides needs hearing only once.
                if (c > 0 && std::equal(t.samples[c].begin(), t.samples[c].begin() + n, t.samples[0].begin())) {
                    t.microphones[c] = t.microphones[0];
                    continue;
                }
                t.microphones[c].hear(t.samples[c].data(), size_t(n), heard);
            }
            av_frame_unref(frame.get());
        }
    };
    double told = 0;
    while (!cancel && av_read_frame(raw, packet.get()) >= 0) {
        for (Track& t : tracks) {
            if (packet->stream_index != t.index) continue;
            if (packet->pts != AV_NOPTS_VALUE && length > 0)
                if (const double now = std::clamp((double(packet->pts) * t.timeBase - start) / length, 0.0, 1.0); now > told + 0.005) progress(told = now);
            avcodec_send_packet(t.codec.get(), packet.get());
            listen(t);
        }
        av_packet_unref(packet.get());
    }
    if (cancel) return {};
    for (Track& t : tracks) {
        avcodec_send_packet(t.codec.get(), nullptr);
        listen(t);
    }
    if (heard.empty()) {
        error = "No sound could be read from this clip.";
        return {};
    }
    return heard;
} catch (const std::exception& e) {
    error = std::string("Listening to the clip stopped because of a fault: ") + e.what();
    return {};
}

}  // namespace e360
