#include "export/VideoWriter.h"

#include "export/SphereTag.h"
#include "media/ClipReader.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/spherical.h>
}

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <utility>

namespace e360 {
namespace {

struct CodecFree { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
struct FrameFree { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct PacketFree { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct OutputFree {
    void operator()(AVFormatContext* p) const {
        if (p->pb) avio_closep(&p->pb);
        avformat_free_context(p);
    }
};
using CodecPtr = std::unique_ptr<AVCodecContext, CodecFree>;
using FramePtr = std::unique_ptr<AVFrame, FrameFree>;

constexpr int kAacFrame = 1024;
constexpr int kTicks = 60000;  // in a second, for pictures with times of their own. Fits every usual frame rate.

std::string avError(int code) {
    char text[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, text, sizeof text);
    return text;
}

std::string writeError(int code) {
    if (code == AVERROR(ENOSPC)) return "The disk is full.";
    return "The file could not be written: " + avError(code) + ".";
}

struct Candidate {
    const char* encoder;
    const char* label;
    std::vector<std::pair<const char*, const char*>> options;
    int bFrames;
};

// Best first. Each one that this PC lacks fails to open within a moment.
std::vector<Candidate> candidates(VideoCodec codec) {
    if (codec == VideoCodec::ProRes) return {{"prores_ks", "the processor", {{"profile", "hq"}, {"vendor", "apl0"}}, 0}};
    // Windows' own encoder makes only 8 bits.
    if (codec == VideoCodec::H265Ten)
        return {{"hevc_nvenc", "NVIDIA graphics card", {{"preset", "p5"}, {"tune", "hq"}, {"rc", "vbr"}, {"spatial-aq", "1"}, {"profile", "main10"}}, 0},
                {"hevc_amf", "AMD graphics card", {{"usage", "transcoding"}, {"quality", "quality"}, {"rc", "vbr_peak"}, {"profile", "main10"}, {"bitdepth", "10"}}, 0},
                {"hevc_qsv", "Intel graphics", {{"preset", "slow"}, {"profile", "main10"}}, 0}};
    const bool h264 = codec == VideoCodec::H264;
    std::vector<std::pair<const char*, const char*>> nvidia{{"preset", "p5"}, {"tune", "hq"}, {"rc", "vbr"}, {"spatial-aq", "1"}};
    if (h264) nvidia.push_back({"profile", "high"});
    return {
        // Older NVIDIA cards refuse B-frames in H.265.
        {h264 ? "h264_nvenc" : "hevc_nvenc", "NVIDIA graphics card", nvidia, h264 ? 2 : 0},
        {h264 ? "h264_amf" : "hevc_amf", "AMD graphics card", {{"usage", "transcoding"}, {"quality", "quality"}, {"rc", "vbr_peak"}}, 0},
        {h264 ? "h264_qsv" : "hevc_qsv", "Intel graphics", {{"preset", "slow"}}, 0},
        {h264 ? "h264_mf" : "hevc_mf", "graphics card, through Windows", {{"hw_encoding", "1"}, {"rate_control", "pc_vbr"}}, 0},
        {h264 ? "h264_mf" : "hevc_mf", "Windows, without the graphics card (slow)", {{"rate_control", "pc_vbr"}}, 0},
    };
}

}  // namespace

const char* fileSuffix(VideoCodec codec) { return codec == VideoCodec::ProRes ? ".mov" : ".mp4"; }

PixelLayout layoutFor(VideoCodec codec) {
    return codec == VideoCodec::ProRes ? PixelLayout::P210 : codec == VideoCodec::H265Ten ? PixelLayout::P010 : PixelLayout::Nv12;
}

int64_t pictureBytes(PixelLayout layout, int width, int height) {
    const int64_t luma = int64_t(width) * height;
    return layout == PixelLayout::Nv12 ? luma * 3 / 2 : layout == PixelLayout::P010 ? luma * 3 : luma * 4;
}

Rate exactRate(double fps) {
    for (int whole : {24, 25, 30, 48, 50, 60, 100, 120}) {
        if (std::abs(fps - whole) < 0.005) return {whole, 1};
        if (std::abs(fps - whole / 1.001) < 0.005) return {whole * 1000, 1001};
    }
    const AVRational r = av_d2q(fps, 100000);
    return r.num > 0 && r.den > 0 ? Rate{r.num, r.den} : Rate{};
}

struct VideoWriter::Impl {
    std::unique_ptr<AVFormatContext, OutputFree> output;
    CodecPtr video, audio;
    AVStream* videoStream = nullptr;
    AVStream* audioStream = nullptr;
    std::unique_ptr<AVPacket, PacketFree> packet{av_packet_alloc()};
    std::vector<int16_t> pending;  // sound short of a whole AAC frame
    int64_t pictures = 0, samples = 0;
    PixelLayout layout = PixelLayout::Nv12;
    int64_t lasts = 0;  // each picture, in ticks; 0 when they are simply counted
    std::string name;
    std::filesystem::path file;
    bool sphere = false;

    CodecPtr openVideo(const WriterOptions& o, const Candidate& c) {
        const AVCodec* codec = avcodec_find_encoder_by_name(c.encoder);
        if (!codec) return nullptr;
        CodecPtr ctx(avcodec_alloc_context3(codec));
        ctx->width = o.width;
        ctx->height = o.height;
        ctx->pix_fmt = layout == PixelLayout::P210   ? AV_PIX_FMT_YUV422P10LE
                       : layout == PixelLayout::P010 ? AV_PIX_FMT_P010LE
                                                     : AV_PIX_FMT_NV12;
        ctx->time_base = o.ownTimes ? AVRational{1, kTicks} : AVRational{o.fps.den, o.fps.num};
        ctx->framerate = {o.fps.num, o.fps.den};
        ctx->sample_aspect_ratio = {1, 1};
        if (o.codec == VideoCodec::ProRes) {  // sets its own size, and works on parts of a picture side by side
            ctx->thread_count = 0;
            ctx->thread_type = FF_THREAD_SLICE;
            ctx->field_order = AV_FIELD_PROGRESSIVE;
        } else {
            ctx->bit_rate = o.bitRate;
            ctx->rc_max_rate = o.bitRate * 3 / 2;
            ctx->rc_buffer_size = int(std::min<int64_t>(o.bitRate * 2, INT32_MAX));
        }
        // A keyframe every second keeps scrubbing quick in other editors.
        ctx->gop_size = std::max(1, int(std::lround(o.fps.value() * (o.ownTimes || o.web ? 0.5 : 1))));
        ctx->max_b_frames = o.ownTimes ? 0 : c.bFrames;
        ctx->color_range = AVCOL_RANGE_MPEG;
        ctx->colorspace = AVCOL_SPC_BT709;
        ctx->color_primaries = AVCOL_PRI_BT709;
        ctx->color_trc = AVCOL_TRC_BT709;
        ctx->chroma_sample_location = AVCHROMA_LOC_LEFT;
        if (codec->id == AV_CODEC_ID_H264) ctx->profile = AV_PROFILE_H264_HIGH;
        if (codec->id == AV_CODEC_ID_MPEG4) ctx->pix_fmt = AV_PIX_FMT_YUV420P;  // the tests' encoder takes nothing else
        if (output->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        for (const auto& [key, value] : c.options) av_opt_set(ctx->priv_data, key, value, 0);
        if (avcodec_open2(ctx.get(), codec, nullptr) < 0) return nullptr;
        return ctx;
    }

    // Editors expect plain samples beside ProRes.
    CodecPtr openAudio(bool plain, bool web) {
        const AVCodec* codec = avcodec_find_encoder(plain ? AV_CODEC_ID_PCM_S16LE : AV_CODEC_ID_AAC);
        if (!codec) return nullptr;
        CodecPtr ctx(avcodec_alloc_context3(codec));
        ctx->sample_rate = ClipReader::kAudioRate;
        ctx->sample_fmt = plain ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_FLTP;
        ctx->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
        ctx->time_base = {1, ClipReader::kAudioRate};
        if (!plain) ctx->bit_rate = web ? 384000 : 256000;
        if (output->oformat->flags & AVFMT_GLOBALHEADER) ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(ctx.get(), codec, nullptr) < 0) return nullptr;
        return ctx;
    }

    AVStream* addStream(AVCodecContext* ctx) {
        AVStream* s = avformat_new_stream(output.get(), nullptr);
        avcodec_parameters_from_context(s->codecpar, ctx);
        s->time_base = ctx->time_base;
        return s;
    }

    // Hands a frame (or, for nullptr, the end) to an encoder and writes whatever comes out.
    bool encode(AVCodecContext* ctx, AVStream* stream, const AVFrame* frame, std::string& error) {
        int r = avcodec_send_frame(ctx, frame);
        if (r < 0) {
            error = "The encoder stopped: " + avError(r) + ".";
            return false;
        }
        while ((r = avcodec_receive_packet(ctx, packet.get())) >= 0) {
            if (ctx == video.get() && packet->duration == 0) packet->duration = std::max<int64_t>(1, lasts);
            av_packet_rescale_ts(packet.get(), ctx->time_base, stream->time_base);
            packet->stream_index = stream->index;
            if (const int w = av_interleaved_write_frame(output.get(), packet.get()); w < 0) {
                error = writeError(w);
                return false;
            }
        }
        if (r != AVERROR(EAGAIN) && r != AVERROR_EOF) {
            error = "The encoder stopped: " + avError(r) + ".";
            return false;
        }
        return true;
    }

    bool encodeSound(const int16_t* in, int frames, std::string& error) {
        FramePtr f(av_frame_alloc());
        f->format = audio->sample_fmt;
        f->ch_layout = audio->ch_layout;
        f->sample_rate = audio->sample_rate;
        f->nb_samples = frames;
        if (av_frame_get_buffer(f.get(), 0) < 0) return false;
        if (audio->sample_fmt == AV_SAMPLE_FMT_S16) std::memcpy(f->data[0], in, size_t(frames) * 4);
        else for (int c = 0; c < 2; ++c) {
            auto* out = reinterpret_cast<float*>(f->extended_data[c]);
            for (int i = 0; i < frames; ++i) out[i] = float(in[i * 2 + c]) / 32768.0f;
        }
        f->pts = samples;
        samples += frames;
        return encode(audio.get(), audioStream, f.get(), error);
    }
};

VideoWriter::VideoWriter() : d(std::make_unique<Impl>()) {}
VideoWriter::~VideoWriter() = default;
const std::string& VideoWriter::encoderName() const { return d->name; }

std::unique_ptr<VideoWriter> VideoWriter::open(const std::filesystem::path& file, const WriterOptions& options,
                                               std::string& error) {
    std::unique_ptr<VideoWriter> w(new VideoWriter);
    Impl& d = *w->d;
    const auto u8 = file.u8string();
    const std::string name(reinterpret_cast<const char*>(u8.data()), u8.size());
    AVFormatContext* raw = nullptr;
    if (avformat_alloc_output_context2(&raw, nullptr, options.codec == VideoCodec::ProRes || options.ownTimes ? "mov" : "mp4", name.c_str()) < 0) {
        error = "The video file could not be set up.";
        return nullptr;
    }
    d.output.reset(raw);
    d.layout = layoutFor(options.codec);
    if (options.ownTimes) d.lasts = std::lround(kTicks / options.fps.value());
    d.file = file;
    d.sphere = options.sphere;

    std::vector<Candidate> tries = candidates(options.codec);
    if (!options.encoder.empty()) tries = {{options.encoder.c_str(), options.encoder.c_str(), {}, 0}};
    for (const Candidate& c : tries)
        if ((d.video = d.openVideo(options, c))) {
            d.name = c.label;
            break;
        }
    if (!d.video) {
        error = options.codec == VideoCodec::H265Ten ? "This PC's graphics card can't make 10-bit H.265 video. Choose H.265 or ProRes and try again."
                : options.codec == VideoCodec::ProRes ? "ProRes video can't be made at this size."
                : options.codec == VideoCodec::H265
                    ? "This PC can't make H.265 video at this size. Choose H.264 and try again."
                    : "This PC can't make H.264 video at this size. Update the graphics driver, or choose a smaller size.";
        return nullptr;
    }
    d.videoStream = d.addStream(d.video.get());
    d.videoStream->avg_frame_rate = d.video->framerate;
    // The tag that Windows, Apple and Adobe software expect for H.265.
    if (d.video->codec_id == AV_CODEC_ID_HEVC) d.videoStream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
    if (options.sphere) {
        size_t size = 0;
        AVSphericalMapping* map = av_spherical_alloc(&size);
        map->projection = AV_SPHERICAL_EQUIRECTANGULAR;
        AVCodecParameters* par = d.videoStream->codecpar;
        if (!av_packet_side_data_add(&par->coded_side_data, &par->nb_coded_side_data, AV_PKT_DATA_SPHERICAL, map, size, 0)) av_free(map);
        raw->strict_std_compliance = FF_COMPLIANCE_UNOFFICIAL;  // what FFmpeg calls the note that it is one
    }
    if (options.sound) {
        d.audio = d.openAudio(options.codec == VideoCodec::ProRes || options.ownTimes, options.web);
        if (!d.audio) {
            error = "The sound encoder could not start.";
            return nullptr;
        }
        d.audioStream = d.addStream(d.audio.get());
    }
    int r = avio_open(&raw->pb, name.c_str(), AVIO_FLAG_WRITE);
    if (r >= 0 && options.web) r = av_opt_set(raw->priv_data, "movflags", "+faststart", 0);
    if (r >= 0) r = avformat_write_header(raw, nullptr);
    if (r < 0) {
        error = writeError(r);
        return nullptr;
    }
    return w;
}

bool VideoWriter::writePicture(const uint8_t* pixels, std::string& error, double seconds) {
    AVCodecContext* ctx = d->video.get();
    FramePtr f(av_frame_alloc());
    f->format = ctx->pix_fmt;
    f->width = ctx->width;
    f->height = ctx->height;
    if (av_frame_get_buffer(f.get(), 0) < 0) {
        error = "The PC ran out of memory during the export.";
        return false;
    }
    f->color_range = ctx->color_range;
    f->colorspace = ctx->colorspace;
    f->color_primaries = ctx->color_primaries;
    f->color_trc = ctx->color_trc;
    f->chroma_location = ctx->chroma_sample_location;
    const size_t w = size_t(ctx->width), h = size_t(ctx->height);
    const size_t row = d->layout == PixelLayout::Nv12 ? w : w * 2, colourRows = d->layout == PixelLayout::P210 ? h : h / 2;
    const auto line = [&](int plane, size_t y) { return f->data[plane] + ptrdiff_t(y) * f->linesize[plane]; };
    // Planar formats keep Cb and Cr apart, and their 10 bits at the bottom.
    const auto split = [&]<class T>(const T* in, T* cb, T* cr, int shift) {
        for (size_t x = 0; x < w / 2; ++x) {
            cb[x] = T(in[x * 2] >> shift);
            cr[x] = T(in[x * 2 + 1] >> shift);
        }
    };
    for (size_t y = 0; y < h; ++y) {
        const uint8_t* in = pixels + y * row;
        if (f->format == AV_PIX_FMT_YUV422P10LE) {
            const auto* from = reinterpret_cast<const uint16_t*>(in);
            auto* to = reinterpret_cast<uint16_t*>(line(0, y));
            for (size_t x = 0; x < w; ++x) to[x] = uint16_t(from[x] >> 6);
        } else std::memcpy(line(0, y), in, row);
    }
    for (size_t y = 0; y < colourRows; ++y) {
        const uint8_t* in = pixels + (h + y) * row;
        if (f->format == AV_PIX_FMT_YUV422P10LE)
            split(reinterpret_cast<const uint16_t*>(in), reinterpret_cast<uint16_t*>(line(1, y)), reinterpret_cast<uint16_t*>(line(2, y)), 6);
        else if (f->format == AV_PIX_FMT_YUV420P) split(in, line(1, y), line(2, y), 0);
        else std::memcpy(line(1, y), in, row);
    }
    f->pts = d->lasts ? std::max(d->pictures, int64_t(std::llround(seconds * kTicks))) : d->pictures;
    d->pictures = f->pts + 1;
    f->duration = d->lasts;
    return d->encode(ctx, d->videoStream, f.get(), error);
}

bool VideoWriter::writeSound(const int16_t* samples, size_t frames, std::string& error) {
    if (!d->audio) return true;
    auto& p = d->pending;
    p.insert(p.end(), samples, samples + frames * 2);
    size_t used = 0;
    for (; p.size() - used >= size_t(kAacFrame) * 2; used += size_t(kAacFrame) * 2)
        if (!d->encodeSound(p.data() + used, kAacFrame, error)) return false;
    p.erase(p.begin(), p.begin() + ptrdiff_t(used));
    return true;
}

bool VideoWriter::finish(std::string& error) {
    if (!d->encode(d->video.get(), d->videoStream, nullptr, error)) return false;
    if (d->audio) {
        if (!d->pending.empty() && !d->encodeSound(d->pending.data(), int(d->pending.size() / 2), error)) return false;
        if (!d->encode(d->audio.get(), d->audioStream, nullptr, error)) return false;
    }
    int r = av_write_trailer(d->output.get());
    // Closing writes what is still buffered, so a full disk can show up only here.
    const int closed = avio_closep(&d->output->pb);
    if (r >= 0) r = closed;
    if (r < 0) error = writeError(r);
    else if (d->sphere && !tagAsSphere(d->file)) {
        error = "The file could not be marked as a 360 video.";
        return false;
    }
    return r >= 0;
}

}  // namespace e360
