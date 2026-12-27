// Keeping a tracked subject in the picture: the subject's path, and the camera that follows it. No Qt.
#pragma once

#include "media/Stabilizer.h"
#include "project/CameraTrack.h"

#include <memory>
#include <optional>
#include <vector>

namespace e360 {

// Where the subject was, in body axes, so that it stays right when the stabilisation settings change.
struct SubjectPath {
    struct Point {
        double time = 0;
        std::array<double, 3> direction{0, 1, 0};  // unit length
        double size = 0;                           // degrees across
        bool operator==(const Point&) const = default;
    };
    std::vector<Point> points;  // in time order; there are none while the subject was hidden
    double end = 0;             // when tracking stopped, which may be after the last point
    bool operator==(const SubjectPath&) const = default;
};

struct Follow {
    std::shared_ptr<const SubjectPath> path;  // never null, never empty, never changed
    double pan = 0, tilt = 0;                 // degrees the view points right of and above the subject
    double calm = 0.4;                        // 0..1, how gently the view moves
    bool operator==(const Follow& o) const {
        return pan == o.pan && tilt == o.tilt && calm == o.calm && (path == o.path || *path == *o.path);
    }
};

// The subject's direction as the stabilised view sees it, at even steps. Slow to make for a long clip and
// the same whatever the framing, so keep it while only the framing changes.
struct SubjectTrail {
    double start = 0, step = 1.0 / 30;
    std::vector<std::array<double, 3>> directions;
};
std::shared_ptr<const SubjectTrail> makeTrail(const SubjectPath& path, const Stabilizer* stabilizer,
                                              const StabilizeSettings& settings);

// The camera when there is a subject to follow. Keyframes still decide roll, field of view and lens look.
// While following, pan and tilt come from the subject; before and after, from the keyframes. Without
// keyframes the view waits where following starts, and stays where it ended.
class FollowCamera {
public:
    FollowCamera(CameraTrack track, const Follow& follow, std::shared_ptr<const SubjectTrail> trail, double end);
    CameraPose at(double time) const;
    // See CameraTrack::sweep. Following is no reason for blur: a real camera that turns with a subject keeps it sharp.
    Sweep sweep(double time, double from, double to) const;
    // How much the subject decides, 0..1.
    double hold(double time) const;
    // The framing that would point the view as `pose` does at `time`.
    void frame(const CameraPose& pose, double time, double& pan, double& tilt) const;

private:
    struct Aim { double yaw, pitch; };
    Aim subject(double time) const;

    CameraTrack m_track;
    double m_pan, m_tilt, m_start, m_end, m_step;
    std::vector<Aim> m_aims;  // smoothed; yaw runs on past 180 instead of jumping
};

// Few keyframes that move the camera the same way to within `tolerance` degrees. The track's own
// keyframes outside the followed part stay.
// `last` is the time of the clip's last picture.
CameraTrack keyframesFor(const FollowCamera& camera, const CameraTrack& track, double start, double end, double last,
                         double frame, double tolerance = 1.0);

}  // namespace e360
