// Finds where someone speaks in a clip's sound, also in wind and engine noise: Silero VAD, run on the processor by
// ONNX Runtime. No Qt.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace e360 {

inline constexpr double kHeardStep = 0.1;  // seconds of the clip for each number below

// How sure the model is that someone speaks, 0 to 255, for each step from the start of the clip.
using Heard = std::vector<uint8_t>;
// How loud it is above the rumble of wind and engine, in decibels below full, for the same steps. The loudest microphone counts.
using Loudness = std::vector<float>;
inline constexpr float kSilent = -90;

// Seconds of the clip, and which person speaks: 0 is the first.
struct Speech {
    double start = 0, end = 0;
    int who = 0;
    bool operator==(const Speech&) const = default;
};

// Listens to every microphone in the file and keeps the surest answer. Reads only the sound, so it is quick even for a
// very large clip. `progress` gets 0..1. Nothing, with `error` set to a sentence fit to show a person, when it can't;
// nothing and no error when cancelled.
std::optional<Heard> findSpeech(const std::filesystem::path& clip, std::span<const char> model, const std::atomic<bool>& cancel,
                                const std::function<void(double)>& progress, std::string& error, Loudness* loud = nullptr);

// The same for each microphone, by the numbers hearMicrophones() gives them. Some may be empty.
std::optional<std::vector<Heard>> findSpeechEach(const std::filesystem::path& clip, std::span<const char> model, const std::atomic<bool>& cancel,
                                                 const std::function<void(double)>& progress, std::string& error, Loudness* loud = nullptr);
Heard surest(const std::vector<Heard>& each);

}  // namespace e360
