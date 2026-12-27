// Works out how to move cuts and keyframes onto beats. Plain maths, no Qt.
#pragma once

#include <vector>

namespace e360 {

// A section as someone who watches sees it, in seconds: how long it is, and how much more of the clip there is on either side.
struct Room {
    double length = 0, before = 0, after = 0;
};
// How much earlier a section starts and how much later it ends, in the same seconds. Less than 0 takes footage away.
struct Nudge {
    double before = 0, after = 0;
    bool operator==(const Nudge&) const = default;
};

inline constexpr double kShortestFit = 0.25;  // no section gets shorter than this

// `beats` are times on the timeline, in order. Sections follow each other from 0.
// Moves the end of every section to the nearest beat it can reach. A section keeps the moment it starts with, unless its clip
// has nothing more at the end. An end with no beat near it keeps its section as long as it was.
std::vector<Nudge> cutsToBeat(const std::vector<double>& beats, const std::vector<Room>& sections);
// Makes every section last `each` beats, or as many as its clip has footage for, taking from or adding to both ends alike.
std::vector<Nudge> evenSections(const std::vector<double>& beats, const std::vector<Room>& sections, int each);
// Where keyframes at these times, in order, go. Those more than a beat from the next beat, those closer together than a beat and
// those within a tenth of a second of `start` or `end` stay where they are.
std::vector<double> movesToBeat(const std::vector<double>& beats, const std::vector<double>& keys, double start, double end);

}  // namespace e360
