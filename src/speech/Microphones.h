// The sound of a clip the way speech models want it: every microphone by itself, 16,000 samples a second. No Qt.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace e360 {

inline constexpr int kHearRate = 16000;
inline constexpr const char* kNoSound = "This clip has no sound to listen to.";

// The next samples of all microphones in one sound track, all equally many. The first of them has number `first`.
using HearSamples = std::function<void(size_t first, const std::vector<std::span<const float>>& microphones)>;

// Reads all sound of the file in order, without the pictures. Every microphone starts at the start of the clip, and what
// is missing is silent. False when it was cancelled or couldn't, then with `error` set to a sentence fit to show a person.
bool hearMicrophones(const std::filesystem::path& clip, const std::atomic<bool>& cancel, const std::function<void(double)>& progress,
                     std::string& error, const HearSamples& give);

}  // namespace e360
