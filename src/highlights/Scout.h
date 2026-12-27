// Goes through a whole clip once and writes down what happens when: bends, company, speech, sounds and scenery. No Qt.
#pragma once

#include "reframe/Lookout.h"
#include "speech/SpeechFinder.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace e360 {

// What a clip has to offer. One number for each kMomentStep from the start of the clip; a list is empty when the clip
// can't tell, such as `turning` of an ordinary video.
inline constexpr double kMomentStep = 0.5;
struct Evidence {
    double duration = 0;
    std::vector<float> turning;    // degrees a second to the right, over about three seconds
    std::vector<float> leaning;    // degrees away from how the camera is usually held
    std::vector<float> scenery;    // how different the surroundings are from a few seconds before, 0 to 1
    std::vector<Subject> company;  // who came by, without whoever carries the camera
    Heard heard;                   // see SpeechFinder.h, with steps of its own
    Loudness loud;
};

struct ScoutJob {
    std::filesystem::path clip;
    std::filesystem::path models;           // where dfine-s.onnx is
    std::span<const char> speech;           // the speech model
    SphereOptions sphere;
    std::shared_ptr<const Stabilizer> motion;  // null when there is none
    bool processor = false;                 // leave the graphics card alone
};

// `finder` is made when it is null, and kept for the next clip. `progress` gets 0..1. Nothing, with `error` set to a sentence
// fit to show a person, when the pictures can't be read; nothing and no error when cancelled.
std::optional<Evidence> scout(const ScoutJob& job, std::unique_ptr<ThingFinder>& finder, const std::atomic<bool>& cancel,
                              const std::function<void(double)>& progress, std::string& error);

// The parts of it that are plain maths.
void readMotion(const Stabilizer& motion, Evidence& out);  // turning and leaning; needs `duration`
// Leaves out what is always in the same place, large, and there much of the time: the rider, a passenger, the bike itself.
// `even` are looks at even steps, to tell how much of the time that is.
std::vector<std::vector<Seen>> withoutFixtures(const std::vector<std::vector<Seen>>& looks, const std::vector<std::vector<Seen>>& even);
// Times to look at as well, where someone came, went or moved too far between two looks to say where they were meanwhile.
std::vector<double> timesBetween(const std::vector<double>& times, const std::vector<Subject>& company, int parts);

}  // namespace e360
