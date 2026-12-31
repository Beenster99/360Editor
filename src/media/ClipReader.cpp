#include "media/ClipReader.h"

#include "media/PhotoFile.h"

#ifdef _WIN32
#include <d3d11.h>  // has C++ operators, so it must not first be included inside extern "C"
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
#ifdef _WIN32
#include <libavutil/hwcontext_d3d11va.h>
#endif
#include <libavutil/opt.h>
#include <libavutil/parseutils.h>
#include <libavutil/pixdesc.h>
#include <libavutil/spherical.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <deque>
#include <map>
#include <thread>
#include <utility>

namespace e360 {
namespace {

struct FormatFree { void operator()(AVFormatContext* p) const { avformat_close_input(&p); } };
struct CodecFree { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
struct FrameFree { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct PacketFree { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct SwsFree { void operator()(SwsContext* p) const { sws_freeContext(p); } };
struct SwrFree { void operator()(SwrContext* p) const { swr_free(&p); } };
struct BufferFree { void operator()(AVBufferRef* p) const { av_buffer_unref(&p); } };
using FramePtr = std::unique_ptr<AVFrame, FrameFree>;
using PacketPtr = std::unique_ptr<AVPacket, PacketFree>;

std::string utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {reinterpret_cast<const char*>(s.data()), s.size()};
}

std::string extension(const std::filesystem::path& p) {
    std::string e = utf8(p.extension());
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return e;
}

std::string avError(int code) {
    char text[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, text, sizeof text);
    return text;
}

AVPixelFormat pickFormat(AVCodecContext* ctx, const AVPixelFormat* offered) {
    if (ctx->hw_device_ctx) {
        for (const AVPixelFormat* f = offered; *f != AV_PIX_FMT_NONE; ++f)
            if (*f == AV_PIX_FMT_D3D11) return *f;
    }
    // Hardware was refused for this stream: take the first software format.
    for (const AVPixelFormat* f = offered; *f != AV_PIX_FMT_NONE; ++f)
        if (!(av_pix_fmt_desc_get(*f)->flags & AV_PIX_FMT_FLAG_HWACCEL)) return *f;
    return AV_PIX_FMT_NONE;
}

struct VideoTrack {
    AVStream* stream = nullptr;
    std::unique_ptr<AVCodecContext, CodecFree> codec;
    std::unique_ptr<SwsContext, SwsFree> sws;
    std::deque<std::pair<double, std::shared_ptr<const Picture>>> ready;
};

}  // namespace

// ---- Picture -----------------------------------------------------------------

Picture::Picture(AVFrame* owned, std::shared_ptr<const GpuPicture> gpu) : m_frame(owned), m_gpu(std::move(gpu)) {}
Picture::~Picture() {
    av_frame_free(&m_frame);
    av_frame_free(&m_fetched);
}
const AVFrame* Picture::pixels() const {
    if (!m_gpu) return m_frame;
    std::call_once(m_fetch, [this] { m_fetched = m_gpu->download(); });
    return m_fetched;
}
int Picture::width() const { return m_frame->width; }
int Picture::height() const { return m_frame->height; }
bool Picture::tenBit() const { return m_frame->format == AV_PIX_FMT_P010LE; }
const uint8_t* Picture::plane(int i) const {
    const AVFrame* f = pixels();
    return f ? f->data[i] : nullptr;
}
int Picture::stride(int i) const {
    const AVFrame* f = pixels();
    return f ? f->linesize[i] : 0;
}
bool Picture::fullRange() const { return m_frame->color_range == AVCOL_RANGE_JPEG; }
Picture::Matrix Picture::matrix() const {
    switch (m_frame->colorspace) {
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL: return Matrix::Bt2020;
    case AVCOL_SPC_SMPTE170M:
    case AVCOL_SPC_BT470BG: return Matrix::Bt601;
    case AVCOL_SPC_BT709: return Matrix::Bt709;
    default: return m_frame->height < 720 ? Matrix::Bt601 : Matrix::Bt709;
    }
}

// ---- ClipReader ----------------------------------------------------------------

struct ClipReader::Impl {
    ClipInfo info;
    std::unique_ptr<AVFormatContext, FormatFree> format;
    std::unique_ptr<AVBufferRef, BufferFree> device;
    std::shared_ptr<GpuPool> pool;  // set when pictures stay on the graphics card
    bool uploadSoftware = false;
    bool eightBit = false;
    std::vector<VideoTrack> video;  // one, or one per lens in SphereModel order
    AVStream* audioStream = nullptr;
    std::unique_ptr<AVCodecContext, CodecFree> audio;
    std::unique_ptr<SwrContext, SwrFree> swr;
    std::vector<int16_t> sound;
    double soundTime = 0.0;
    double startTime = 0.0;
    int range = -1, matrix = -1;  // for a light copy: the colours of the clip, as FFmpeg numbers them
    double skipBefore = -1.0;  // frames ending before this are dropped (exact seek)
    bool drained = false;

    // Files may store a moment's sound up to a second after its pictures. Pictures wait here, still
    // compressed, until the sound has been read this far past them.
    static constexpr double kSoundAhead = 0.3;
    static constexpr double kMaxHeld = 1.5;  // give up waiting: the sound has a gap or has ended
    std::deque<PacketPtr> held;
    double soundRead = -1e9, videoRead = -1e9;  // how far into the clip has been read
    bool waitForSound = true;
    bool fileEnded = false;

    std::shared_ptr<const Picture> photo;  // instead of all of the above
    int64_t photoFrame = 0;                // the one that comes next

    double seconds(const AVStream* s, int64_t ts) const {
        return ts == AV_NOPTS_VALUE ? 0.0 : double(ts) * av_q2d(s->time_base) - startTime;
    }

    bool openVideo(VideoTrack& t, AVStream* stream, bool hardware, std::string& error) {
        const AVCodec* dec = avcodec_find_decoder(stream->codecpar->codec_id);
        if (!dec) {
            error = std::string("This video uses a format that can't be decoded: ") +
                    avcodec_get_name(stream->codecpar->codec_id) + ".";
            return false;
        }
        t.stream = stream;
        t.codec.reset(avcodec_alloc_context3(dec));
        avcodec_parameters_to_context(t.codec.get(), stream->codecpar);
        t.codec->pkt_timebase = stream->time_base;
        t.codec->get_format = pickFormat;
        if (hardware && device) {
            t.codec->hw_device_ctx = av_buffer_ref(device.get());
            t.codec->extra_hw_frames = 4;
        } else {
            t.codec->thread_count = std::max(2, int(std::thread::hardware_concurrency()) / 2);
        }
        if (const int r = avcodec_open2(t.codec.get(), dec, nullptr); r < 0) {
            error = "The video decoder could not start: " + avError(r) + ".";
            return false;
        }
        return true;
    }

    void openAudio() {
        const int i = av_find_best_stream(format.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (i < 0) return;
        AVStream* s = format->streams[i];
        const AVCodec* dec = avcodec_find_decoder(s->codecpar->codec_id);
        if (!dec) {
            info.warnings.push_back("The sound uses a format that can't be decoded, so the clip plays silently.");
            return;
        }
        std::unique_ptr<AVCodecContext, CodecFree> ctx(avcodec_alloc_context3(dec));
        avcodec_parameters_to_context(ctx.get(), s->codecpar);
        ctx->pkt_timebase = s->time_base;
        if (avcodec_open2(ctx.get(), dec, nullptr) < 0) return;
        audio = std::move(ctx);
        audioStream = s;
        info.hasAudio = true;
    }

    std::shared_ptr<const Picture> toCard(const AVFrame* in) {
        auto gpu = pool->copy(in);
        if (!gpu) return nullptr;
        // Keep the description but let go of the decoder's own surface, which it needs back.
        FramePtr about(av_frame_alloc());
        about->format = in->format;
        if (in->hw_frames_ctx)
            about->format = reinterpret_cast<const AVHWFramesContext*>(in->hw_frames_ctx->data)->sw_format;
        about->width = in->width;
        about->height = in->height;
        av_frame_copy_props(about.get(), in);
        return std::make_shared<Picture>(about.release(), std::move(gpu));
    }

    // Makes a decoded frame into NV12 or P010, on the graphics card if asked for and possible.
    std::shared_ptr<const Picture> toPicture(VideoTrack& t, const AVFrame* in) {
        if (pool && in->hw_frames_ctx)
            if (auto p = toCard(in)) return p;
        FramePtr moved;
        const AVFrame* src = in;
        if (in->hw_frames_ctx) {
            moved.reset(av_frame_alloc());
            if (av_hwframe_transfer_data(moved.get(), in, 0) < 0) return nullptr;
            av_frame_copy_props(moved.get(), in);
            src = moved.get();
        }
        if (pool && uploadSoftware)
            if (auto p = toCard(src)) return p;
        if (src->format == AV_PIX_FMT_NV12 || src->format == AV_PIX_FMT_P010LE)
            return std::make_shared<Picture>(moved ? moved.release() : av_frame_clone(src));

        const auto from = AVPixelFormat(src->format);
        const auto to = av_pix_fmt_desc_get(from)->comp[0].depth > 8 && !eightBit ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
        t.sws.reset(sws_getCachedContext(t.sws.release(), src->width, src->height, from, src->width, src->height, to,
                                         SWS_POINT, nullptr, nullptr, nullptr));
        if (!t.sws) return nullptr;
        FramePtr out(av_frame_alloc());
        out->format = to;
        out->width = src->width;
        out->height = src->height;
        if (av_frame_get_buffer(out.get(), 0) < 0) return nullptr;
        av_frame_copy_props(out.get(), src);
        sws_scale(t.sws.get(), src->data, src->linesize, 0, src->height, out->data, out->linesize);
        if (pool && uploadSoftware)
            if (auto p = toCard(out.get())) return p;
        return std::make_shared<Picture>(out.release());
    }

    void receiveVideo(VideoTrack& t) {
        FramePtr f(av_frame_alloc());
        while (avcodec_receive_frame(t.codec.get(), f.get()) >= 0) {
            const double time = seconds(t.stream, f->best_effort_timestamp);
            if (range >= 0) f->color_range = AVColorRange(range);
            if (matrix >= 0) f->colorspace = AVColorSpace(matrix);
            // Checked before the copy to system memory, which costs more than the decode.
            if (skipBefore < 0 || time + 0.5 / info.fps >= skipBefore) {
                if (auto p = toPicture(t, f.get())) t.ready.emplace_back(time, std::move(p));
            }
            av_frame_unref(f.get());
        }
    }

    void receiveAudio() {
        FramePtr f(av_frame_alloc());
        while (avcodec_receive_frame(audio.get(), f.get()) >= 0) {
            const double time = seconds(audioStream, f->best_effort_timestamp);
            if (!swr) {
                SwrContext* raw = nullptr;
                AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
                swr_alloc_set_opts2(&raw, &stereo, AV_SAMPLE_FMT_S16, kAudioRate, &f->ch_layout,
                                    AVSampleFormat(f->format), f->sample_rate, 0, nullptr);
                swr.reset(raw);
                if (!raw || swr_init(raw) < 0) {
                    swr.reset();
                    return;
                }
            }
            const int room = swr_get_out_samples(swr.get(), f->nb_samples);
            std::vector<int16_t> pcm(size_t(room) * 2);
            uint8_t* out = reinterpret_cast<uint8_t*>(pcm.data());
            const int n = swr_convert(swr.get(), &out, room, const_cast<const uint8_t**>(f->extended_data),
                                      f->nb_samples);
            av_frame_unref(f.get());
            if (n <= 0) continue;
            pcm.resize(size_t(n) * 2);
            size_t skip = 0;
            if (skipBefore > time)
                skip = std::min(size_t(n), size_t((skipBefore - time) * kAudioRate));
            if (skip == size_t(n)) continue;
            if (sound.empty()) soundTime = time + double(skip) / kAudioRate;
            sound.insert(sound.end(), pcm.begin() + ptrdiff_t(skip * 2), pcm.end());
        }
    }

    // True when the first held picture may be decoded.
    bool heldIsDue() const {
        if (held.empty()) return false;
        if (!audio || !waitForSound || fileEnded) return true;
        const double first = packetTime(*held.front());
        return soundRead >= first + kSoundAhead || videoRead - first >= kMaxHeld;
    }

    double packetTime(const AVPacket& p) const {
        return seconds(format->streams[p.stream_index], p.dts != AV_NOPTS_VALUE ? p.dts : p.pts);
    }

    // Reads and decodes a little more. False once everything has come out.
    bool pump() {
        if (heldIsDue()) {
            const PacketPtr pkt = std::move(held.front());
            held.pop_front();
            for (auto& t : video) {
                if (t.stream->index != pkt->stream_index) continue;
                // receiveVideo always empties the decoder, so it never refuses a packet for being full.
                avcodec_send_packet(t.codec.get(), pkt.get());
                receiveVideo(t);
            }
            return true;
        }
        if (fileEnded) {
            if (drained) return false;
            for (auto& t : video) {
                avcodec_send_packet(t.codec.get(), nullptr);
                receiveVideo(t);
            }
            drained = true;
            return true;
        }
        PacketPtr pkt(av_packet_alloc());
        if (av_read_frame(format.get(), pkt.get()) < 0) {
            fileEnded = true;
            if (audio) {
                avcodec_send_packet(audio.get(), nullptr);
                receiveAudio();
            }
            return true;
        }
        if (audio && audioStream->index == pkt->stream_index) {
            soundRead = std::max(soundRead, packetTime(*pkt));
            avcodec_send_packet(audio.get(), pkt.get());
            receiveAudio();
        } else {
            videoRead = std::max(videoRead, packetTime(*pkt));
            held.push_back(std::move(pkt));
        }
        return true;
    }
};

static std::atomic<bool> cardAllowed{true};
void ClipReader::allowCard(bool on) { cardAllowed = on; }
bool ClipReader::cardIsAllowed() { return cardAllowed; }

ClipReader::ClipReader() : d(std::make_unique<Impl>()) {}
ClipReader::~ClipReader() = default;
const ClipInfo& ClipReader::info() const { return d->info; }

std::unique_ptr<ClipReader> ClipReader::open(const std::filesystem::path& path, const ReaderOptions& options,
                                             std::string& error) {
    if (!options.lightOf.empty()) return openLight(path, options, error);
    std::unique_ptr<ClipReader> reader(new ClipReader);
    Impl& d = *reader->d;
    d.info.path = path;
    if (const bool empty = path == kEmptyClip; empty || isPhotoFile(path)) {
        auto photo = empty ? emptyPhoto() : loadPhoto(path, error);
        if (!photo) return nullptr;
        ClipInfo& c = d.info;
        c.photo = true;
        c.projection = photo->is360 ? Projection::Equirect : Projection::Flat;
        c.width = photo->width;
        c.height = photo->height;
        c.rotation = photo->rotation;
        c.fps = kPhotoFps;
        c.duration = empty ? kEmptyLength : kPhotoLength;
        c.filmed.fullRange = true;
        c.videoCodec = photo->codec;
        c.decoder = "Software";
        if (photo->is360 && !photo->says360) c.warnings.push_back("Shown as a 360 photo because it is exactly twice as wide as it is high.");
        d.photo = std::move(photo->picture);
        return reader;
    }

    AVFormatContext* raw = nullptr;
    if (const int r = avformat_open_input(&raw, utf8(path).c_str(), nullptr, nullptr); r < 0) {
        error = "The file could not be opened: " + avError(r) + ".";
        return nullptr;
    }
    d.format.reset(raw);
    if (avformat_find_stream_info(raw, nullptr) < 0) {
        error = "The file does not look like a video.";
        return nullptr;
    }
    d.startTime = raw->start_time == AV_NOPTS_VALUE ? 0.0 : double(raw->start_time) / AV_TIME_BASE;
    d.info.duration = raw->duration > 0 ? double(raw->duration) / AV_TIME_BASE : 0.0;

    if (const auto* made = av_dict_get(raw->metadata, "creation_time", nullptr, 0)) {
        int64_t micro = 0;
        // Cameras without a set clock write 1970, or 1904.
        if (av_parse_time(&micro, made->value, 0) >= 0 && micro > int64_t(946684800) * 1000000) d.info.stamp = double(micro) / 1e6;
    }

    // ---- what kind of picture is it ----
    std::vector<AVStream*> videoStreams;
    const std::string ext = extension(path);
    if (ext == ".osv" || ext == ".lrf") {
        std::string why;
        d.info.sphere = readDjiSphereModel(path, options.sphere, why);
        if (d.info.sphere) {
            d.info.projection = Projection::DualFisheye;
            const int wanted = d.info.sphere->sideBySide ? 1 : 2;
            for (int i = 0; i < wanted; ++i)
                for (unsigned s = 0; s < raw->nb_streams; ++s)
                    if (raw->streams[s]->id == d.info.sphere->trackId[size_t(i)]) videoStreams.push_back(raw->streams[s]);
            if (int(videoStreams.size()) != wanted) {
                error = "One of the two lens videos is missing from this file.";
                return nullptr;
            }
        } else if (ext == ".osv") {
            error = "The lens calibration in this .osv file could not be read. " + why;
            return nullptr;
        }
        // An .lrf without calibration belongs to an ordinary flat clip.
    }
    if (videoStreams.empty()) {
        const int best = av_find_best_stream(raw, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (best < 0) {
            error = "There is no video in this file.";
            return nullptr;
        }
        videoStreams.push_back(raw->streams[best]);
        const AVCodecParameters* par = raw->streams[best]->codecpar;
        for (int i = 0; i < par->nb_coded_side_data; ++i) {
            const AVPacketSideData& sd = par->coded_side_data[i];
            if (sd.type == AV_PKT_DATA_SPHERICAL &&
                reinterpret_cast<const AVSphericalMapping*>(sd.data)->projection == AV_SPHERICAL_EQUIRECTANGULAR)
                d.info.projection = Projection::Equirect;
            if (sd.type == AV_PKT_DATA_DISPLAYMATRIX) {
                const double ccw = av_display_rotation_get(reinterpret_cast<const int32_t*>(sd.data));
                if (!std::isnan(ccw)) d.info.rotation = ((int(std::lround(-ccw / 90.0)) * 90) % 360 + 360) % 360;
            }
        }
        if (d.info.projection == Projection::Flat && par->width == 2 * par->height) {
            d.info.projection = Projection::Equirect;
            d.info.warnings.push_back("Shown as a 360 panorama because the picture is exactly twice as wide as it is high.");
        }
    }

    // ---- decoders ----
    const AVRational rate = av_guess_frame_rate(raw, videoStreams[0], nullptr);
    d.info.fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 30.0;
    const AVCodecParameters* par = videoStreams[0]->codecpar;
    d.info.width = par->width;
    d.info.height = par->height;
    if (par->sample_aspect_ratio.num > 0 && par->sample_aspect_ratio.den > 0)
        d.info.pixelAspect = av_q2d(par->sample_aspect_ratio);
    d.info.filmed.fullRange = par->color_range == AVCOL_RANGE_JPEG;
    d.info.filmed.profile = par->color_trc == AVCOL_TRC_ARIB_STD_B67 ? ColorProfile::Hlg
                          : par->color_trc == AVCOL_TRC_SMPTE2084 ? ColorProfile::Pq
                          : d.info.sphere ? d.info.sphere->profile : ColorProfile::Normal;
    d.info.videoCodec = avcodec_get_name(par->codec_id);

    const bool hardware = options.hardware && cardAllowed;
#ifdef _WIN32
    if (hardware) {
        AVBufferRef* dev = nullptr;
        if (av_hwdevice_ctx_create(&dev, AV_HWDEVICE_TYPE_D3D11VA, nullptr, nullptr, 0) >= 0) d.device.reset(dev);
    }
#endif
    d.eightBit = options.eightBit;
    if (options.keepOnCard) {
        void* decoder = nullptr;
#ifdef _WIN32
        if (d.device)
            decoder = static_cast<AVD3D11VADeviceContext*>(
                          reinterpret_cast<AVHWDeviceContext*>(d.device->data)->hwctx)->device;
#endif
        if (decoder || options.uploadSoftware) d.pool = GpuPool::create(decoder);
        d.uploadSoftware = options.uploadSoftware;
    }
    d.info.decoder = d.device ? "Direct3D 11" : "Software";
    d.video.resize(videoStreams.size());
    for (size_t i = 0; i < videoStreams.size(); ++i)
        if (!d.openVideo(d.video[i], videoStreams[i], hardware, error)) return nullptr;
    d.openAudio();

    // Skip tracks nobody reads (camera metadata, thumbnails).
    for (unsigned s = 0; s < raw->nb_streams; ++s) {
        AVStream* st = raw->streams[s];
        const bool used = st == d.audioStream || std::find(videoStreams.begin(), videoStreams.end(), st) != videoStreams.end();
        st->discard = used ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
    }
    return reader;
}

std::unique_ptr<ClipReader> ClipReader::openLight(const std::filesystem::path& path, ReaderOptions options,
                                                  std::string& error) {
    // What the clip says about itself. Remembered, because opening it takes longer than opening its copy.
    struct Original {
        std::filesystem::file_time_type written;
        ClipInfo info;
        int range, matrix;
    };
    static std::mutex mutex;
    static std::map<std::pair<std::filesystem::path, bool>, Original> known;
    const std::pair key(std::exchange(options.lightOf, {}), options.sphere.swapLenses);
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(key.first, ec);
    std::optional<Original> original;
    {
        std::lock_guard lock(mutex);
        if (const auto it = known.find(key); it != known.end() && !ec && it->second.written == written) original = it->second;
    }
    if (!original) {
        ReaderOptions look;
        look.hardware = false;
        look.sphere = options.sphere;
        const auto whole = open(key.first, look, error);
        if (!whole) return nullptr;
        const AVCodecParameters* par = whole->d->video[0].stream->codecpar;
        // Players guess the colours of an unmarked video from its size, which is not the same here.
        const int matrix = par->color_space != AVCOL_SPC_UNSPECIFIED ? par->color_space : par->height < 720 ? AVCOL_SPC_SMPTE170M : AVCOL_SPC_BT709;
        original = Original{written, whole->info(), par->color_range, matrix};
        std::lock_guard lock(mutex);
        known.insert_or_assign(key, *original);
    }
    auto reader = open(path, options, error);
    if (!reader) return nullptr;
    Impl& d = *reader->d;
    d.startTime = 0;  // its pictures carry the clip's times as they are
    d.range = original->range;
    d.matrix = original->matrix;
    ClipInfo info = original->info;
    info.path = path;
    info.light = true;
    info.width = d.info.width;
    info.height = d.info.height;
    info.videoCodec = d.info.videoCodec;
    info.decoder = d.info.decoder;
    info.hasAudio = d.info.hasAudio;
    if (info.sphere) {
        SphereModel& s = *info.sphere;
        const double x = info.width / 2.0 / s.lensWidth, y = double(info.height) / s.lensHeight;
        for (Lens& l : s.lens) {
            l.focal = {l.focal[0] * x, l.focal[1] * y};
            l.centre = {l.centre[0] * x, l.centre[1] * y};
        }
        s.sideBySide = true;
        s.lensWidth = info.width / 2;
        s.lensHeight = info.height;
    }
    d.info = std::move(info);
    return reader;
}

std::optional<FrameSet> ClipReader::next() {
    if (d->photo) {
        const double time = double(d->photoFrame) / d->info.fps;
        if (time > d->info.duration - 0.5 / d->info.fps) return std::nullopt;
        ++d->photoFrame;
        return FrameSet{time, {d->photo, nullptr}};
    }
    auto& v = d->video;
    const double tolerance = 0.5 / d->info.fps;
    for (;;) {
        while (std::any_of(v.begin(), v.end(), [](const VideoTrack& t) { return t.ready.empty(); }))
            if (!d->pump()) return std::nullopt;
        if (v.size() == 1) {
            FrameSet out{v[0].ready.front().first, {std::move(v[0].ready.front().second), nullptr}};
            v[0].ready.pop_front();
            return out;
        }
        const double a = v[0].ready.front().first, b = v[1].ready.front().first;
        if (std::abs(a - b) > tolerance) {
            // One lens lost a frame. Drop the partnerless one and carry on.
            (a < b ? v[0] : v[1]).ready.pop_front();
            continue;
        }
        FrameSet out{a, {std::move(v[0].ready.front().second), std::move(v[1].ready.front().second)}};
        v[0].ready.pop_front();
        v[1].ready.pop_front();
        return out;
    }
}

std::string ClipReader::cardProblem() const {
    if (!d->pool) return "there is no Direct3D 11 video decoder";
    return d->pool->problem();
}

std::vector<int16_t> ClipReader::takeAudio(double& time) {
    time = d->soundTime;
    return std::exchange(d->sound, {});
}

bool ClipReader::seek(double seconds, bool exact) {
    // Never aim past the last frame, or an exact seek would find nothing to show.
    const double last = std::max(0.0, d->info.duration - 1.0 / d->info.fps);
    seconds = std::clamp(seconds, 0.0, last);
    if (d->photo) {
        d->photoFrame = std::llround(seconds * d->info.fps);
        return true;
    }
    AVStream* s = d->video[0].stream;
    const auto ts = int64_t(std::floor((seconds + d->startTime) / av_q2d(s->time_base) + 0.5));
    if (av_seek_frame(d->format.get(), s->index, ts, AVSEEK_FLAG_BACKWARD) < 0) return false;
    for (auto& t : d->video) {
        avcodec_flush_buffers(t.codec.get());
        t.ready.clear();
    }
    if (d->audio) avcodec_flush_buffers(d->audio.get());
    d->swr.reset();
    d->sound.clear();
    d->drained = d->fileEnded = false;
    d->held.clear();
    d->soundRead = d->videoRead = -1e9;
    // A quick seek only wants a picture, so don't read further than that.
    d->waitForSound = exact;
    d->skipBefore = exact ? seconds : -1.0;
    return true;
}

std::optional<std::filesystem::path> findProxy(const std::filesystem::path& clip) {
    if (extension(clip) == ".lrf") return std::nullopt;
    for (const char* e : {".LRF", ".lrf"}) {
        auto p = clip;
        p.replace_extension(e);
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) return p;
    }
    return std::nullopt;
}

}  // namespace e360
