// The picture that stands for the finished video on a site such as YouTube: one moment of a clip, seen from its own
// angle, with words on it.
#pragma once

#include "render/Effects.h"
#include "render/ViewUniforms.h"
#include "titles/Title.h"

#include <QString>
#include <vector>

namespace e360 {

struct Thumbnail {
    QString clip;     // full path of the footage
    double time = 0;  // seconds of the clip
    CameraPose pose;
    std::vector<Title> words;  // their times mean nothing here; the last lies on top
    EffectSettings effects;    // in place of those of the section
    double pop = 0;            // stronger colours and contrast, 0 to 1
    bool operator==(const Thumbnail&) const = default;
};

}  // namespace e360
