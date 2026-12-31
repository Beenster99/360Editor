// What the voices in a clip sound like, so that two people can be told apart: CAM++, a small model that turns a second and a
// half of speech into numbers that are alike for the same person. Run on the processor by ONNX Runtime. No Qt.
#pragma once

#include "speech/SpeechFinder.h"

#include <array>

namespace e360 {

// How one moment of speech sounds.
struct VoiceLook {
    static constexpr size_t kSize = 16;
    double time = 0;                      // the middle of it, seconds of the clip
    std::array<int8_t, kSize> like{};     // alike for the same person; only comparable within one clip
    int8_t side = 0;                      // decibels the first microphone is louder than the second, if there are two
};
using VoiceLooks = std::vector<VoiceLook>;
inline constexpr double kVoiceStep = 0.5;  // seconds between looks, where someone speaks

// Listens to the clip where someone speaks. `model` is speakers.onnx. The rest is as in findSpeech.
std::optional<VoiceLooks> findVoices(const std::filesystem::path& clip, const std::vector<Speech>& speech, const std::filesystem::path& model,
                                     const std::atomic<bool>& cancel, const std::function<void(double)>& progress, std::string& error);

}  // namespace e360
