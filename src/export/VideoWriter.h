// Encodes pictures and sound into an .mp4. Uses the graphics card's encoder, or Windows' own. Never x264 or x265.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

enum class VideoCodec { H264, H265 };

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
    bool sound = true;      // 16-bit stereo at ClipReader::kAudioRate goes in, AAC comes out
    std::string encoder;    // an FFmpeg encoder to use instead of choosing one; for tests
};

class VideoWriter {
public:
    // Returns nullptr and sets `error` to a sentence fit to show a person.
    static std::unique_ptr<VideoWriter> open(const std::filesystem::path& file, const WriterOptions& options,
                                             std::string& error);
    ~VideoWriter();

    // What is doing the encoding, for display.
    const std::string& encoderName() const;
    // The next picture: NV12, BT.709 limited range, no gaps between rows.
    bool writePicture(const uint8_t* nv12, std::string& error);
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
