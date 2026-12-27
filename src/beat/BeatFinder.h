// Finds the beats and the bars of a piece of music: Beat This!, a small model run on the processor by ONNX Runtime. No Qt.
#pragma once

#include "media/SoundFile.h"

#include <atomic>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace e360 {

struct Beats {
    std::vector<double> times;   // seconds of the file, in order
    std::vector<uint8_t> first;  // for each of them, 1 when a bar begins there
    bool operator==(const Beats&) const = default;

    double tempo() const;               // beats a minute, 0 when there are too few to tell
    std::vector<double> bars() const;   // only the times where a bar begins
    // Counted half as fast (-1) or twice as fast (1), with every bar beginning `shift` beats later.
    Beats counted(int rate, int shift) const;
};

// Takes a second or so for a minute of music. `progress` gets 0..1. Nothing, with `error` set to a sentence fit to show a
// person, when no beat can be heard; nothing and no error when cancelled.
std::optional<Beats> findBeats(const SoundFile& sound, std::span<const char> model, const std::atomic<bool>& cancel,
                               const std::function<void(double)>& progress, std::string& error);

// From how likely a beat and the first beat of a bar are, for each fiftieth of a second (above 0 is likely): picks the
// beats, fills in single ones that were missed, and gives every stretch its bars.
Beats readBeats(std::span<const float> beat, std::span<const float> downbeat);

}  // namespace e360
