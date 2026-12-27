// Looks all the way round at a series of pictures and keeps track of who and what is there. No Qt.
#pragma once

#include "project/Follow.h"
#include "reframe/ThingFinder.h"
#include "render/SphereWindow.h"

#include <vector>

namespace e360 {

// Someone or something, for as long as it was seen. Directions are in body axes, times rise.
struct Subject {
    Kind kind = Kind::Person;
    std::vector<SubjectPath::Point> points;
    std::vector<double> sure;  // for each point
    double start() const { return points.front().time; }
    double end() const { return points.back().time; }
};

struct Seen {
    Kind kind = Kind::Person;
    Direction body{0, 1, 0};
    double size = 0;  // degrees across its longer side
    double sure = 0;
};

class Lookout {
public:
    static constexpr double kEvery = 0.5;  // seconds between looks, unless told otherwise
    explicit Lookout(double every = kEvery);

    // What is there in one picture. `level` turns level axes into body axes, so that people stand upright.
    static std::vector<Seen> look(ThingFinder& finder, const ClipInfo& clip, const FrameSet& frames, const Rotation& level);
    // Joins what was seen now to what was seen before.
    void add(double time, std::vector<Seen> seen);
    // Everything seen for long enough to be worth a look, or for at least so many seconds.
    std::vector<Subject> subjects(double least = 2.5) const;

private:
    double m_gone;  // seconds unseen before it counts as someone else
    std::vector<Subject> m_all;
};

// Which subject is the person carrying the camera, or -1: close by, there most of the time, and always in the same place.
int carrier(const std::vector<Subject>& subjects, double start, double end);

}  // namespace e360
