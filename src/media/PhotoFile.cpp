#include "media/PhotoFile.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <string_view>

namespace e360 {
namespace {

constexpr int kLargest = 16384;  // what Direct3D 11 allows for one side of a texture
constexpr std::string_view kExif("Exif\0\0", 6);
constexpr std::string_view kXmp("http://ns.adobe.com/xap/1.0/\0", 29);

std::string extension(const std::filesystem::path& p) {
    const auto e = p.extension().u8string();
    std::string out(e.begin(), e.end());
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

// The file, or its first `most` bytes.
std::vector<uint8_t> read(const std::filesystem::path& file, size_t most = size_t(-1)) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    in.seekg(0, std::ios::end);
    const auto end = in.tellg();
    if (end <= 0) return {};
    std::vector<uint8_t> bytes(std::min(most, size_t(end)));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    bytes.resize(size_t(in.gcount()));
    return bytes;
}

bool startsWith(const uint8_t* at, size_t size, std::string_view what) {
    return size >= what.size() && std::memcmp(at, what.data(), what.size()) == 0;
}

struct Piece {
    const uint8_t* data = nullptr;
    size_t size = 0;
};

// Contents of the APP1 segment of a JPEG that starts with `kind`.
Piece findApp1(const std::vector<uint8_t>& b, std::string_view kind) {
    if (b.size() < 4 || b[0] != 0xff || b[1] != 0xd8) return {};
    for (size_t i = 2; i + 4 <= b.size() && b[i] == 0xff;) {
        const uint8_t marker = b[i + 1];
        if (marker == 0xff) { ++i; continue; }
        if (marker == 0xda || marker == 0xd9) break;  // the picture itself
        const size_t size = size_t(b[i + 2]) << 8 | b[i + 3];
        if (size < 2 || i + 2 + size > b.size()) break;
        if (marker == 0xe1 && startsWith(&b[i + 4], size - 2, kind)) return {&b[i + 4], size - 2};
        i += 2 + size;
    }
    return {};
}

// The first table of an Exif block, which has the bytes of a small TIFF file behind its name.
struct ExifTable {
    std::vector<uint8_t>& b;
    bool little = true, ok = false;
    size_t first = 0, count = 0;

    explicit ExifTable(std::vector<uint8_t>& bytes) : b(bytes) {
        if (b.size() < 14 || !startsWith(b.data(), b.size(), kExif)) return;
        little = b[6] == 'I';
        first = kExif.size() + get(10, 4);
        if (first < 14 || first + 2 > b.size()) return;
        count = get(first, 2);
        ok = first + 2 + count * 12 + 4 <= b.size();
    }
    size_t get(size_t at, int bytes) const {
        size_t v = 0;
        for (int i = 0; i < bytes; ++i) v |= size_t(b[at + size_t(i)]) << 8 * (little ? i : bytes - 1 - i);
        return v;
    }
    void put(size_t at, int bytes, size_t v) {
        for (int i = 0; i < bytes; ++i) b[at + size_t(i)] = uint8_t(v >> 8 * (little ? i : bytes - 1 - i));
    }
    // Where the orientation is, or 0.
    size_t orientation() const {
        for (size_t i = 0; ok && i < count; ++i)
            if (const size_t at = first + 2 + i * 12; get(at, 2) == 0x0112) return at + 8;
        return 0;
    }
};

int rotationOf(const std::vector<uint8_t>& file) {
    const Piece exif = findApp1(file, kExif);
    std::vector<uint8_t> copy(exif.data, exif.data + exif.size);
    const ExifTable table(copy);
    const size_t at = table.orientation();
    switch (at ? table.get(at, 2) : 1) {
    case 3: case 4: return 180;
    case 5: case 6: return 90;
    case 7: case 8: return 270;
    default: return 0;
    }
}

AVCodecID codecOf(const std::vector<uint8_t>& b) {
    const auto is = [&](std::string_view what) { return startsWith(b.data(), b.size(), what); };
    if (is("\xff\xd8\xff")) return AV_CODEC_ID_MJPEG;
    if (is("\x89PNG")) return AV_CODEC_ID_PNG;
    if (is(std::string_view("II*\0", 4)) || is(std::string_view("MM\0*", 4))) return AV_CODEC_ID_TIFF;
    if (is("RIFF") && b.size() > 12 && std::memcmp(&b[8], "WEBP", 4) == 0) return AV_CODEC_ID_WEBP;
    if (is("BM")) return AV_CODEC_ID_BMP;
    return AV_CODEC_ID_NONE;
}

struct PacketFree { void operator()(AVPacket* p) const { av_packet_free(&p); } };
struct FrameFree { void operator()(AVFrame* p) const { av_frame_free(&p); } };
struct CodecFree { void operator()(AVCodecContext* p) const { avcodec_free_context(&p); } };
struct SwsFree { void operator()(SwsContext* p) const { sws_freeContext(p); } };
using FramePtr = std::unique_ptr<AVFrame, FrameFree>;

FramePtr decode(const std::vector<uint8_t>& bytes, AVCodecID id) {
    const AVCodec* codec = avcodec_find_decoder(id);
    if (!codec) return nullptr;
    std::unique_ptr<AVCodecContext, CodecFree> ctx(avcodec_alloc_context3(codec));
    std::unique_ptr<AVPacket, PacketFree> packet(av_packet_alloc());
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0 || av_new_packet(packet.get(), int(bytes.size())) < 0) return nullptr;
    std::memcpy(packet->data, bytes.data(), bytes.size());
    FramePtr frame(av_frame_alloc());
    if (avcodec_send_packet(ctx.get(), packet.get()) < 0) return nullptr;
    avcodec_send_packet(ctx.get(), nullptr);
    return avcodec_receive_frame(ctx.get(), frame.get()) < 0 ? nullptr : std::move(frame);
}

// FFmpeg has names of their own for full range pictures, and says so once more in the frame. Both must not count.
AVPixelFormat plainFormat(int format, bool& full) {
    switch (format) {
    case AV_PIX_FMT_YUVJ420P: full = true; return AV_PIX_FMT_YUV420P;
    case AV_PIX_FMT_YUVJ422P: full = true; return AV_PIX_FMT_YUV422P;
    case AV_PIX_FMT_YUVJ444P: full = true; return AV_PIX_FMT_YUV444P;
    case AV_PIX_FMT_YUVJ440P: full = true; return AV_PIX_FMT_YUV440P;
    default: return AVPixelFormat(format);
    }
}

FramePtr toNv12(const AVFrame* in) {
    bool full = in->color_range == AVCOL_RANGE_JPEG;
    const AVPixelFormat from = plainFormat(in->format, full);
    const double shrink = std::min(1.0, double(kLargest) / std::max(in->width, in->height));
    FramePtr out(av_frame_alloc());
    out->format = AV_PIX_FMT_NV12;
    out->width = shrink < 1 ? std::max(2, int(in->width * shrink) & ~1) : in->width;
    out->height = shrink < 1 ? std::max(2, int(in->height * shrink) & ~1) : in->height;
    out->color_range = AVCOL_RANGE_JPEG;
    out->colorspace = AVCOL_SPC_SMPTE170M;
    const std::unique_ptr<SwsContext, SwsFree> sws(sws_getContext(in->width, in->height, from, out->width, out->height, AV_PIX_FMT_NV12,
                                                                 shrink < 1 ? SWS_AREA : SWS_BILINEAR | SWS_ACCURATE_RND, nullptr, nullptr, nullptr));
    if (!sws || av_frame_get_buffer(out.get(), 0) < 0) return nullptr;
    const int* coefficients = sws_getCoefficients(SWS_CS_ITU601);
    sws_setColorspaceDetails(sws.get(), coefficients, full, coefficients, 1, 0, 1 << 16, 1 << 16);
    if (sws_scale(sws.get(), in->data, in->linesize, 0, in->height, out->data, out->linesize) <= 0) return nullptr;
    return out;
}

void append(std::vector<uint8_t>& out, std::string_view text) { out.insert(out.end(), text.begin(), text.end()); }

void appendApp1(std::vector<uint8_t>& out, const uint8_t* data, size_t size) {
    if (size == 0 || size + 2 > 0xffff) return;
    out.insert(out.end(), {0xff, 0xe1, uint8_t((size + 2) >> 8), uint8_t(size + 2)});
    out.insert(out.end(), data, data + size);
}

}  // namespace

bool isPhotoFile(const std::filesystem::path& file) {
    static constexpr std::string_view kinds[] = {".jpg", ".jpeg", ".png", ".tif", ".tiff", ".webp", ".bmp", ".dng", ".insp", ".heic", ".heif"};
    return std::find(std::begin(kinds), std::end(kinds), extension(file)) != std::end(kinds);
}

Photo emptyPhoto() {
    FramePtr frame(av_frame_alloc());
    frame->format = AV_PIX_FMT_NV12;
    frame->width = 64;
    frame->height = 36;
    frame->colorspace = AVCOL_SPC_SMPTE170M;
    frame->color_range = AVCOL_RANGE_JPEG;
    if (av_frame_get_buffer(frame.get(), 0) < 0) throw std::bad_alloc();
    std::memset(frame->data[0], 0, size_t(frame->linesize[0]) * 36);
    std::memset(frame->data[1], 128, size_t(frame->linesize[1]) * 18);
    Photo p;
    p.width = frame->width;
    p.height = frame->height;
    p.codec = "empty";
    p.picture = std::make_shared<Picture>(frame.release());
    return p;
}

std::optional<Photo> loadPhoto(const std::filesystem::path& file, std::string& error) {
    const std::string kind = extension(file);
    if (kind == ".dng") {
        error = "RAW photos can't be opened. Use the JPEG that the camera saves beside it.";
        return {};
    }
    if (kind == ".insp") {
        error = "This Insta360 photo still has to be stitched. Export it as a 360 JPEG in Insta360 Studio first.";
        return {};
    }
    if (kind == ".heic" || kind == ".heif") {
        error = "HEIC photos can't be opened. Save it as a JPEG first.";
        return {};
    }
    const std::vector<uint8_t> bytes = read(file);
    if (bytes.empty()) {
        error = "The photo could not be read.";
        return {};
    }
    const AVCodecID id = codecOf(bytes);
    if (id == AV_CODEC_ID_NONE) {
        error = "This is not a photo in a format that can be opened. JPEG, PNG, TIFF, WebP and BMP can.";
        return {};
    }
    FramePtr frame = decode(bytes, id);
    if (frame) frame = toNv12(frame.get());
    if (!frame) {
        error = "The photo is damaged, or of a kind that can't be opened.";
        return {};
    }
    Photo p;
    p.width = frame->width;
    p.height = frame->height;
    p.codec = avcodec_get_name(id);
    p.rotation = rotationOf(bytes);
    if (std::abs(p.width - 2 * p.height) <= 2) {
        const Piece xmp = findApp1(bytes, kXmp);
        p.is360 = true;
        p.says360 = std::string_view(reinterpret_cast<const char*>(xmp.data), xmp.size).find("equirectangular") != std::string_view::npos;
        p.rotation = 0;
    }
    p.picture = std::make_shared<Picture>(frame.release());
    return p;
}

std::vector<uint8_t> takenInfo(const std::filesystem::path& file) {
    const std::vector<uint8_t> head = read(file, 1 << 20);
    const Piece found = findApp1(head, kExif);
    std::vector<uint8_t> exif(found.data, found.data + found.size);
    ExifTable table(exif);
    if (!table.ok) return {};
    if (const size_t at = table.orientation()) table.put(at, 2, 1);
    table.put(table.first + 2 + table.count * 12, 4, 0);  // the small copy hangs on a second table
    return exif;
}

std::vector<uint8_t> withInfo(const std::vector<uint8_t>& jpeg, const std::vector<uint8_t>& taken, int width, int height, bool sphere) {
    if (jpeg.size() < 4 || jpeg[0] != 0xff || jpeg[1] != 0xd8) return jpeg;
    // Behind the JFIF header, if there is one.
    size_t at = 2;
    if (jpeg.size() > 6 && jpeg[2] == 0xff && jpeg[3] == 0xe0) at = std::min(jpeg.size(), 4 + (size_t(jpeg[4]) << 8 | jpeg[5]));
    std::vector<uint8_t> out(jpeg.begin(), jpeg.begin() + ptrdiff_t(at));
    appendApp1(out, taken.data(), taken.size());
    if (sphere) {
        const std::string w = std::to_string(width), h = std::to_string(height);
        std::vector<uint8_t> xmp;
        append(xmp, kXmp);
        append(xmp, "<?xpacket begin=\"\xef\xbb\xbf\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?><x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
                    "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description rdf:about=\"\" "
                    "xmlns:GPano=\"http://ns.google.com/photos/1.0/panorama/\" GPano:ProjectionType=\"equirectangular\" GPano:UsePanoramaViewer=\"True\" ");
        for (const auto& [name, value] : {std::pair<const char*, std::string>{"CroppedAreaImageWidthPixels", w}, {"CroppedAreaImageHeightPixels", h},
                                          {"FullPanoWidthPixels", w}, {"FullPanoHeightPixels", h}, {"CroppedAreaLeftPixels", "0"}, {"CroppedAreaTopPixels", "0"}})
            append(xmp, std::string("GPano:") + name + "=\"" + value + "\" ");
        append(xmp, "/></rdf:RDF></x:xmpmeta><?xpacket end=\"w\"?>");
        appendApp1(out, xmp.data(), xmp.size());
    }
    out.insert(out.end(), jpeg.begin() + ptrdiff_t(at), jpeg.end());
    return out;
}

}  // namespace e360
