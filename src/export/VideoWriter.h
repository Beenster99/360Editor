// Encodes pictures and sound into an .mp4, or a .mov for ProRes. Uses the graphics card's encoder, or Windows' own. Never x264 or x265.
// ProRes is made by the processor: no graphics card for Windows encodes it.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

enum class VideoCodec { H264, H265, H265Ten, ProRes };  // H265Ten has 10 bits; ProRes is 422 HQ
const char* fileSuffix(VideoCodec codec);  // with its dot

// How the pixels of a picture lie in memory: luma rows, then rows of alternating Cb and Cr. yuv.frag knows these numbers.
enum class PixelLayout {
    Nv12 = 0,  // 8 bits, a quarter of the colour samples
    P010 = 1,  // the same with 10 bits, in the top of 16
    P210 = 2   // 10 bits and half the colour samples
};
PixelLayout layoutFor(VideoCodec codec);
int64_t pictureBytes(PixelLayout layout, int width, int height);

struct Rate {
    int num = 30, den = 1;
    double value() const { return double(num) / den; }
};
// The exact broadcast rate (30000/1001 and friends) nearest to a rounded one.
Rate exactRate(double fps);

struct WriterOptions {
    VideoCodec codec = VideoCodec::H265;
    int width = 3840, height = 2160;
    Rate fps;
    int64_t bitRate = 60'000'000;
    bool sound = true;      // 16-bit stereo at ClipReader::kAudioRate goes in, AAC comes out, or the same samples for ProRes
    bool sphere = false;    // the pictures are 360 panoramas, and the file says so
    // The way YouTube asks for: a keyframe every half second, better sound, and the index at the start of the file, so
    // that it can be worked on while it is still arriving. Not together with `sphere`.
    bool web = false;
    std::string encoder;    // an FFmpeg encoder to use instead of choosing one; for tests
    // For a light copy: every picture brings its own time, keyframes come twice as often, and the sound stays as it is.
    // The file is a .mov.
    bool ownTimes = false;
};

class VideoWriter {
public:
    // Returns nullptr and sets `error` to a sentence fit to show a person.
    // Not for the window's thread: Windows' encoders undo the COM set-up that Qt needs there.
    static std::unique_ptr<VideoWriter> open(const std::filesystem::path& file, const WriterOptions& options,
                                             std::string& error);
    ~VideoWriter();

    // What is doing the encoding, for display.
    const std::string& encoderName() const;
    // The next picture, in layoutFor(codec): BT.709 limited range, no gaps between rows.
    // `seconds` is when it shows, for ownTimes only.
    bool writePicture(const uint8_t* pixels, std::string& error, double seconds = 0);
    // The next samples, interleaved.
    bool writeSound(const int16_t* samples, size_t frames, std::string& error);
    // Must succeed for the file to be playable.
    bool finish(std::string& error);

private:
    VideoWriter();
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
