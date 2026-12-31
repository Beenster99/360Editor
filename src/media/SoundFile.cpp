#include "media/SoundFile.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace e360 {
namespace {

struct FormatFree { void operator()(AVFormatContext* p) const { avformat_close_input(&p); } };
struct CodecFree { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
struct FrameFree { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct PacketFree { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct SwrFree { void operator()(SwrContext* p) const { swr_free(&p); } };

constexpr double kLongest = 2 * 3600;  // 1.4 GB

using Format = std::unique_ptr<AVFormatContext, FormatFree>;

// Null with `error` set when there is no sound in it that can be played.
Format openSound(const std::filesystem::path& file, int& index, const AVCodec*& decoder, std::string& error) {
    const auto name = file.u8string();
    AVFormatContext* raw = nullptr;
    if (avformat_open_input(&raw, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr) < 0) {
        error = "The sound file could not be opened.";
        return nullptr;
    }
    Format format(raw);
    index = avformat_find_stream_info(raw, nullptr) < 0 ? -1 : av_find_best_stream(raw, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (index >= 0 && decoder) return format;
    error = "There is no sound in this file that can be played.";
    return nullptr;
}

}  // namespace

double SoundFile::secondsOf(const std::filesystem::path& file, std::string& error) {
    int index = -1;
    const AVCodec* decoder = nullptr;
    const Format format = openSound(file, index, decoder, error);
    return format && format->duration > 0 ? double(format->duration) / AV_TIME_BASE : 0;
}

std::shared_ptr<const SoundFile> SoundFile::read(const std::filesystem::path& file, const std::atomic<bool>& cancel, std::string& error) {
    return read(file, nullptr, cancel, error);
}

std::shared_ptr<SoundFile> SoundFile::readClip(const std::filesystem::path& file, const SoundSpan& span, const std::atomic<bool>& cancel, std::string& error) {
    return read(file, &span, cancel, error);
}

void SoundFile::findPeaks() {
    peaks.clear();
    const size_t step = size_t(kRate / kPeaksASecond) * 2;
    for (size_t i = 0; i < samples.size(); i += step) {
        int most = 0;
        for (size_t k = i; k < std::min(i + step, samples.size()); ++k) most = std::max(most, std::abs(int(samples[k])));
        peaks.push_back(uint8_t(std::min(255, most / 128)));
    }
}

std::shared_ptr<SoundFile> SoundFile::read(const std::filesystem::path& file, const SoundSpan* span, const std::atomic<bool>& cancel, std::string& error) {
    int index = -1;
    const AVCodec* decoder = nullptr;
    const Format format = openSound(file, index, decoder, error);
    if (!format) return nullptr;
    AVFormatContext* raw = format.get();
    AVStream* stream = raw->streams[index];
    const std::unique_ptr<AVCodecContext, CodecFree> codec(avcodec_alloc_context3(decoder));
    avcodec_parameters_to_context(codec.get(), stream->codecpar);
    codec->pkt_timebase = stream->time_base;
    if (avcodec_open2(codec.get(), decoder, nullptr) < 0) {
        error = "The sound decoder could not start.";
        return nullptr;
    }
    const auto out = std::make_shared<SoundFile>();
    const double begins = raw->start_time == AV_NOPTS_VALUE ? 0 : double(raw->start_time) / AV_TIME_BASE;
    const int64_t last = span ? std::max<int64_t>(1, std::llround(span->to * kRate)) : 0;
    if (span) {
        out->first = std::llround(span->from * kRate);
        for (unsigned i = 0; i < raw->nb_streams; ++i)
            if (int(i) != index) raw->streams[i]->discard = AVDISCARD_ALL;
        // A little early, because the first piece of compressed sound needs the one before it.
        if (span->from > 0.5) av_seek_frame(raw, index, int64_t((span->from - 0.2 + begins) / av_q2d(stream->time_base)), AVSEEK_FLAG_BACKWARD);
    }
    std::unique_ptr<SwrContext, SwrFree> swr;
    const std::unique_ptr<AVFrame, FrameFree> frame(av_frame_alloc());
    const std::unique_ptr<AVPacket, PacketFree> packet(av_packet_alloc());
    const auto convert = [&](const AVFrame* f) {
        const int room = swr_get_out_samples(swr.get(), f ? f->nb_samples : 0);
        if (room <= 0) return;
        const size_t had = out->samples.size();
        out->samples.resize(had + size_t(room) * 2);
        auto* to = reinterpret_cast<uint8_t*>(out->samples.data() + had);
        const int n = swr_convert(swr.get(), &to, room, f ? const_cast<const uint8_t**>(f->extended_data) : nullptr, f ? f->nb_samples : 0);
        out->samples.resize(had + size_t(std::max(0, n)) * 2);
    };
    bool playable = true;
    const auto receive = [&] {
        while (avcodec_receive_frame(codec.get(), frame.get()) >= 0) {
            if (!swr) {
                SwrContext* made = nullptr;
                AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
                swr_alloc_set_opts2(&made, &stereo, AV_SAMPLE_FMT_S16, kRate, &frame->ch_layout, AVSampleFormat(frame->format), frame->sample_rate, 0, nullptr);
                swr.reset(made);
                playable = made && swr_init(made) >= 0;
            }
            if (playable) {
                const size_t had = out->samples.size();
                const int64_t due = out->first + int64_t(had / 2);
                convert(frame.get());
                if (span && frame->best_effort_timestamp != AV_NOPTS_VALUE) {
                    // Rounding in the time stamps is not a gap.
                    const int64_t off = std::llround((double(frame->best_effort_timestamp) * av_q2d(stream->time_base) - begins) * kRate) - due;
                    const auto place = out->samples.begin() + ptrdiff_t(had);
                    if (off > (had ? kRate / 50 : 0)) out->samples.insert(place, size_t(std::min(off, std::max<int64_t>(0, last - due))) * 2, 0);
                    else if (off < (had ? -kRate / 50 : 0)) out->samples.erase(place, place + std::min(ptrdiff_t(-off * 2), out->samples.end() - place));
                }
            }
            av_frame_unref(frame.get());
        }
    };
    while (playable && !cancel && av_read_frame(raw, packet.get()) >= 0) {
        if (packet->stream_index == index) {
            avcodec_send_packet(codec.get(), packet.get());
            receive();
        }
        av_packet_unref(packet.get());
        if (span && out->first + out->length() >= last) break;
        if (!span && out->seconds() > kLongest) {
            error = "This sound file is longer than two hours. Use a shorter one.";
            return nullptr;
        }
    }
    avcodec_send_packet(codec.get(), nullptr);
    receive();
    if (swr && playable) convert(nullptr);
    if (span && out->first + out->length() > last) out->samples.resize(size_t(std::max<int64_t>(0, last - out->first)) * 2);
    if (cancel || (out->samples.empty() && !span)) {
        error = "No sound could be read from this file.";
        return nullptr;
    }
    out->samples.shrink_to_fit();
    out->findPeaks();
    return out;
}

}  // namespace e360
