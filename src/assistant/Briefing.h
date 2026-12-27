// What an AI is told about a project: the timeline and the clips in words, what is said, and which moments to look at.
#pragma once

#include "project/Project.h"

#include <vector>

namespace e360 {

struct Glance {
    int media = 0;    // which clip of the project
    double time = 0;  // seconds of it
    bool operator==(const Glance&) const = default;
};

QString describeProject(const Project& project);
// Phrases with their times, for every clip that has been listened to. Of the timeline only, in its own time, when `timeline`.
QString describeSpeech(const Project& project, bool timeline = false);

// Spread over all footage, and at least one in each section of the timeline. In the order of the clips.
std::vector<Glance> spreadGlances(const Project& project, int most);
int glancesFor(const Project& project);  // how many are worth their price
// What stands above a picture.
QString captionOf(const Glance& glance, const Project& project);

}  // namespace e360
