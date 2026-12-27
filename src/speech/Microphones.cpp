#include "speech/Microphones.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <memory>
#include <stdexcept>

namespace e360 {
namespace {

constexpr int kMostChannels = 4;  // of one track

struct FormatFree { void operator()(AVFormatContext* p) const { avformat_close_input(&p); } };
struct CodecFree { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
struct FrameFree { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct PacketFree { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct SwrFree { void operator()(SwrContext* p) const { swr_free(&p); } };

// One sound track of the file, which may hold several microphones.
struct Track {
    int index = 0;
    double timeBase = 0;
    std::unique_ptr<AVCodecContext, CodecFree> codec;
    std::unique_ptr<SwrContext, SwrFree> swr;
    std::vector<std::vector<float>> samples;
    int64_t given = 0;
};

}  // namespace

bool hearMicrophones(const std::filesystem::path& clip, const std::atomic<bool>& cancel, const std::function<void(double)>& progress,
                     std::string& error, const HearSamples& give) {
    const auto name = clip.u8string();
    AVFormatContext* raw = nullptr;
    if (avformat_open_input(&raw, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr) < 0) {
        error = "The clip could not be opened.";
        return false;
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
        error = kNoSound;
        return false;
    }

    const std::unique_ptr<AVFrame, FrameFree> frame(av_frame_alloc());
    const std::unique_ptr<AVPacket, PacketFree> packet(av_packet_alloc());
    const std::vector<float> silence(kHearRate);
    std::vector<std::span<const float>> pieces;
    const auto listen = [&](Track& t) {
        const size_t first = size_t(&t - tracks.data()) * kMostChannels;
        while (avcodec_receive_frame(t.codec.get(), frame.get()) >= 0) {
            const int channels = frame->ch_layout.nb_channels;
            if (!t.swr) {
                SwrContext* made = nullptr;
                swr_alloc_set_opts2(&made, &frame->ch_layout, AV_SAMPLE_FMT_FLTP, kHearRate, &frame->ch_layout, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr);
                t.swr.reset(made);
                if (!made || swr_init(made) < 0) throw std::runtime_error("the sound could not be converted");
                t.samples.resize(size_t(channels));
            }
            if (channels != int(t.samples.size())) { av_frame_unref(frame.get()); continue; }
            const size_t heard = size_t(std::min(channels, kMostChannels));
            // Each sample goes where its time says, whatever is missing before it.
            if (frame->best_effort_timestamp != AV_NOPTS_VALUE) {
                const double time = double(frame->best_effort_timestamp) * t.timeBase - start;
                auto missing = int64_t(time * kHearRate) - t.given;
                if (missing > kHearRate / 20 && time < length + 1)
                    for (; missing > 0; missing -= int64_t(silence.size())) {
                        pieces.assign(heard, std::span(silence).first(size_t(std::min<int64_t>(missing, int64_t(silence.size())))));
                        t.given += int64_t(pieces[0].size());
                        give(first, pieces);
                    }
            }
            const int room = swr_get_out_samples(t.swr.get(), frame->nb_samples);
            std::vector<uint8_t*> to;
            for (auto& s : t.samples) {
                s.resize(size_t(std::max(1, room)));
                to.push_back(reinterpret_cast<uint8_t*>(s.data()));
            }
            const int n = swr_convert(t.swr.get(), to.data(), room, const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
            if (n > 0) {
                pieces.clear();
                for (size_t c = 0; c < heard; ++c) pieces.push_back(std::span<const float>(t.samples[c]).first(size_t(n)));
                t.given += n;
                give(first, pieces);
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
    for (Track& t : tracks) {
        if (cancel) return false;
        avcodec_send_packet(t.codec.get(), nullptr);
        listen(t);
    }
    return !cancel;
}

}  // namespace e360
