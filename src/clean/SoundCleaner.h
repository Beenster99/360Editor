// Takes wind out of a clip's sound, and anything else that isn't a voice, while the sound is played or exported.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace e360 {

struct SoundCleaning {
    double wind = 0;    // 0 leaves the wind in, 1 takes out all that can be
    double others = 0;  // 1 leaves nothing but voices
    bool any() const { return wind > 0 || others > 0; }
    bool operator==(const SoundCleaning&) const = default;
};

// Where the model that tells voices from noise is. Set it before the first cleaner is made. Without it, `wind` still
// works, though less gently on voices, and `others` does nothing.
void setVoiceModel(std::filesystem::path file);

// Works on its own thread, because it is too much work to do between two pictures of an 8K clip. What comes out is as
// long as what went in and in the same place, but some of it comes later: kDelay more has to go in first.
class SoundCleaner {
public:
    static constexpr double kDelay = 0.2;  // seconds; a little more than it needs

    explicit SoundCleaner(const SoundCleaning& how);
    ~SoundCleaner();
    SoundCleaner(const SoundCleaner&) = delete;
    SoundCleaner& operator=(const SoundCleaner&) = delete;

    // 16-bit stereo at 48 kHz. `time` is that of the first sample, in seconds of the clip.
    void push(const std::vector<int16_t>& samples, double time);
    // No more will come.
    void finish();
    // What is ready, and the time of its first sample. Waits while more than `behind` seconds are still to be worked on.
    std::vector<int16_t> take(double& time, double behind);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
