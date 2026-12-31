// A whole sound file in memory, such as music for a video: ready to be mixed at any moment, on any thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

// Adds sound to `sum`: `count` stereo samples of the timeline from sample `from` on. Safe on any thread.
using SoundBed = std::function<void(int64_t from, int32_t* sum, int64_t count)>;

struct SoundFile {
    static constexpr int kRate = 48000;     // always stereo
    static constexpr int kPeaksASecond = 50;
    std::vector<int16_t> samples;           // left and right in turn; about 11 MB a minute
    std::vector<uint8_t> peaks;             // the loudest moment of each fiftieth of a second, 0 to 255
    int64_t length() const { return int64_t(samples.size() / 2); }
    double seconds() const { return double(length()) / kRate; }

    // How many seconds a file says it has, without reading it all: 0 if it doesn't say. `error` as below.
    static double secondsOf(const std::filesystem::path& file, std::string& error);

    // Null with `error` set to a sentence fit to show a person. Stops early when `cancel` is set.
    static std::shared_ptr<const SoundFile> read(const std::filesystem::path& file, const std::atomic<bool>& cancel, std::string& error);
};

}  // namespace e360
