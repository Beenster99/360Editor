// Opens any supported clip and hands out decoded pictures and sound in order.
// Synchronous and single-threaded by design: the player owns the thread.
#pragma once

#include "media/SphereModel.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct AVFrame;

namespace e360 {

// A decoded picture: always NV12 (8 bit) or P010 (10 bit in the high bits of 16).
class Picture {
public:
    explicit Picture(AVFrame* owned);
    ~Picture();
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;

    int width() const;
    int height() const;
    bool tenBit() const;
    const uint8_t* plane(int i) const;   // 0 = luma, 1 = interleaved chroma
    int stride(int i) const;
    bool fullRange() const;
    enum class Matrix { Bt601, Bt709, Bt2020 };
    Matrix matrix() const;

private:
    AVFrame* m_frame;
};

// The pictures that belong to one moment: one, or one per lens.
struct FrameSet {
    double time = 0.0;  // seconds from the start of the clip
    std::shared_ptr<const Picture> picture[2];
};

struct ClipInfo {
    std::filesystem::path path;
    Projection projection = Projection::Flat;
    std::optional<SphereModel> sphere;  // set for DualFisheye
    int width = 0, height = 0;          // of one decoded picture
    double pixelAspect = 1.0;
    int rotation = 0;                   // clockwise degrees to apply when showing a flat clip
    double fps = 0.0;
    double duration = 0.0;
    std::string videoCodec;
    std::string decoder;                // "Direct3D 11" or "Software"
    bool hasAudio = false;
    std::vector<std::string> warnings;
};

struct ReaderOptions {
    bool hardware = true;
    SphereOptions sphere;
};

class ClipReader {
public:
    static constexpr int kAudioRate = 48000;  // sound is always handed out as 16-bit stereo at this rate

    ~ClipReader();
    // Returns nullptr and sets `error` to a sentence fit to show a person.
    static std::unique_ptr<ClipReader> open(const std::filesystem::path& path, const ReaderOptions& options,
                                            std::string& error);

    const ClipInfo& info() const;

    // The next set of pictures, or nullopt at the end of the clip.
    std::optional<FrameSet> next();
    // Sound decoded so far and not yet taken. `time` is when its first sample plays.
    std::vector<int16_t> takeAudio(double& time);

    // exact: the next call to next() returns the frame shown at `seconds`.
    // Otherwise it returns the keyframe at or before it, which is much quicker.
    bool seek(double seconds, bool exact);

private:
    ClipReader();
    struct Impl;
    std::unique_ptr<Impl> d;
};

// The low-resolution .LRF file DJI cameras write beside a clip, if it is there.
std::optional<std::filesystem::path> findProxy(const std::filesystem::path& clip);

}  // namespace e360
