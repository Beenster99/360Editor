// Which way the camera is travelling, from what streams past it. No Qt, no model.
//
// Two pictures taken a moment apart are cut into windows that stand still in the world, so the camera's own turning is
// gone and only its travel is left: everything seems to come out of the point ahead and run into the one behind.
#pragma once

#include "project/Follow.h"
#include "render/SphereWindow.h"

#include <optional>
#include <vector>

namespace e360 {

class Travel {
public:
    static constexpr double kEvery = 0.5;  // seconds between looks
    static constexpr double kApart = 0.1;  // between the two pictures of one look

    // One moment, seen all the way round. Brightness, 0 to 1.
    struct Round {
        std::vector<std::vector<float>> window;
    };
    // `bodyFromWorld` is world() at the picture's time.
    static Round look(const ClipInfo& clip, const FrameSet& frames, const Rotation& bodyFromWorld);
    // Axes that keep level and never turn, whatever the camera does.
    static Rotation world(const Stabilizer& motion, double time);

    struct Heading {
        double time = 0;
        double yaw = 0;   // degrees to the right, in the world's axes
        double sure = 0;  // 0..1, how much of what moved agrees
    };
    // Nullopt when standing still, or when nothing can be made of it.
    static std::optional<Heading> between(const Round& before, const Round& after);

    // A calm path from `start` to `end` in body axes, to follow like a subject. Null when the headings say too little.
    // While the camera stood still it is taken to face from the old direction to the new one.
    static std::shared_ptr<const SubjectPath> path(std::vector<Heading> headings, double start, double end, const Stabilizer& motion);
};

}  // namespace e360
