// Chooses what to look at, moment by moment, as a camera operator would: mostly the way ahead, and whoever is worth a look,
// never too short, never too long, and not the same one all the time. Plain maths, no Qt.
#pragma once

#include "reframe/Lookout.h"

#include <array>

namespace e360 {

struct Taste {
    std::array<bool, kKindCount> kinds{true, true, false, true};
    bool carrier = true;     // the person carrying the camera, now and then
    double lively = 0.5;     // 0 hardly leaves the way ahead, 1 looks round all the time
    double shortest = 4;     // seconds
    double longest = 12;
};

struct Choice {
    static constexpr int kAhead = -1;
    int subject = kAhead;  // or which of the subjects
    double start = 0;
    bool operator==(const Choice&) const = default;
};

// From `start` to `end`, never empty. `carrier` is one of the subjects or -1.
std::vector<Choice> chooseShots(const std::vector<Subject>& subjects, int carrier, double start, double end, const Taste& taste);

}  // namespace e360
