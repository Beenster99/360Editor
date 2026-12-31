// Opens any supported clip and hands out decoded pictures and sound in order.
// Synchronous and single-threaded by design: the player owns the thread.
#pragma once

#include "media/GpuPool.h"
#include "media/SphereModel.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct AVFrame;

namespace e360 {

// A decoded picture: always NV12 (8 bit) or P010 (10 bit in the high bits of 16).
class Picture {
public:
    // With `gpu` the pixels are on the graphics card, and `owned` only describes them.
    explicit Picture(AVFrame* owned, std::shared_ptr<const GpuPicture> gpu = nullptr);
    ~Picture();
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;

    int width() const;
    int height() const;
    bool tenBit() const;
    // The pixels in system memory: 0 = luma, 1 = interleaved chroma. For a picture on the graphics card the
    // first call fetches them, which is slow; nullptr if that fails.
    const uint8_t* plane(int i) const;
    int stride(int i) const;
    // Set when the picture is on the graphics card.
    const GpuPicture* gpu() const { return m_gpu.get(); }
    bool fullRange() const;
    enum class Matrix { Bt601, Bt709, Bt2020 };
    Matrix matrix() const;

private:
    const AVFrame* pixels() const;
    AVFrame* m_frame;
    std::shared_ptr<const GpuPicture> m_gpu;
    mutable std::once_flag m_fetch;
    mutable AVFrame* m_fetched = nullptr;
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
    bool photo = false;                 // a still picture, shown for as long as the clip lasts
    Filmed filmed;
    std::optional<double> stamp;        // when the file says it was made, seconds since 1970. Many cameras mean local time
    std::string videoCodec;
    std::string decoder;                // "Direct3D 11" or "Software"
    bool hasAudio = false;
    bool light = false;                 // the pictures come from a light copy, see ReaderOptions::lightOf
    std::vector<std::string> warnings;
};

struct ReaderOptions {
    bool hardware = true;
    // Leave pictures on the graphics card for something that draws them there. Otherwise they are in system memory.
    bool keepOnCard = false;
    // For tests on machines with no video decoder: with keepOnCard, software pictures are put on the card too.
    bool uploadSoftware = false;
    // For tests: software pictures become 8 bit, which every Direct3D can share.
    bool eightBit = false;
    SphereOptions sphere;
    // The file is a light copy of this clip (see src/light): smaller pictures with the clip's own times, both lenses
    // side by side. Everything else it is asked comes from the clip.
    std::filesystem::path lightOf;
};

class ClipReader {
public:
    static constexpr int kAudioRate = 48000;  // sound is always handed out as 16-bit stereo at this rate

    ~ClipReader();
    // Returns nullptr and sets `error` to a sentence fit to show a person.
    static std::unique_ptr<ClipReader> open(const std::filesystem::path& path, const ReaderOptions& options,
                                            std::string& error);

    // Whether clips opened from now on may use the graphics card to decode, whatever their options say. Any thread.
    static void allowCard(bool on);
    static bool cardIsAllowed();

    const ClipInfo& info() const;

    // The next set of pictures, or nullopt at the end of the clip.
    std::optional<FrameSet> next();
    // Sound decoded so far and not yet taken. `time` is when its first sample plays.
    std::vector<int16_t> takeAudio(double& time);

    // exact: the next call to next() returns the frame shown at `seconds`.
    // Otherwise it returns the keyframe at or before it, which is much quicker.
    bool seek(double seconds, bool exact);

    // With keepOnCard: why the last picture had to go to system memory. Empty if it didn't.
    std::string cardProblem() const;

private:
    ClipReader();
    static std::unique_ptr<ClipReader> openLight(const std::filesystem::path& path, ReaderOptions options, std::string& error);
    struct Impl;
    std::unique_ptr<Impl> d;
};

// The low-resolution .LRF file DJI cameras write beside a clip, if it is there.
std::optional<std::filesystem::path> findProxy(const std::filesystem::path& clip);

}  // namespace e360
