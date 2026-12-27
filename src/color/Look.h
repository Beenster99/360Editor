// Everything that changes a clip's colours, and how it is boiled down to one table for view.frag.
#pragma once

#include "color/Cube.h"
#include "color/Match.h"
#include "color/Profile.h"

#include <optional>

namespace e360 {

// Runs in this order: from the camera's profile to normal colour, match, LUT, adjustments, filter.
struct LookSettings {
    Filmed filmed;  // turned into normal colour first
    struct Match {
        ColorStats from, to;
        bool operator==(const Match&) const = default;
    };
    std::optional<Match> match;
    double matchAmount = 1;
    std::shared_ptr<const Cube> lut;
    double lutAmount = 1;
    double exposure = 0;  // stops
    // The rest run from -1 to 1.
    double contrast = 0, highlights = 0, shadows = 0;
    double temperature = 0;  // warmer is positive
    double tint = 0;         // pinker is positive
    double saturation = 0;
    std::string filter;  // an id from filters(), or empty
    double filterAmount = 1;

    bool operator==(const LookSettings&) const = default;
};

struct Filter {
    const char* id;    // kept in project files, so it never changes
    const char* name;  // for people
};
const std::vector<Filter>& filters();

// Null when the settings change nothing, so that the picture is left exactly as it was.
std::shared_ptr<const Cube> bakeLook(const LookSettings& settings);

// One colour through the settings, without a table.
Rgb applyLook(const LookSettings& settings, Rgb colour);

}  // namespace e360
