// Follows one subject round the sphere. It keeps a window pointed at where the subject should be next, asks the
// model to outline the subject in it, and turns the outline back into a direction. No Qt, no files.
#pragma once

#include "render/SphereWindow.h"
#include "track/SubjectModel.h"

#include <memory>

namespace e360 {

struct Sighting {
    double time = 0;
    bool seen = false;
    Direction body{0, 1, 0};  // the subject's middle, or where it is thought to be while hidden
    double size = 0;          // degrees across its longer side
};

class SubjectTracker {
public:
    static constexpr double kGiveUp = 3;  // seconds out of sight

    // The stabiliser may be null. All three must outlive the tracker's use of them.
    SubjectTracker(SubjectModel& model, std::shared_ptr<const ClipInfo> clip, std::shared_ptr<const Stabilizer> motion);

    // One direction for a click, or the corners of a box. Not seen means there is nothing there to follow.
    Sighting start(const FrameSet& frames, const std::vector<Direction>& prompt);
    // The next picture; pictures may be left out, but must go forward in time.
    Sighting next(const FrameSet& frames);

    bool lost() const { return m_time - m_lastSeen > kGiveUp; }
    // The last window looked through and the outline in it, for tests and for finding faults.
    const SphereWindow& window() const { return m_window; }
    const std::vector<float>& outline() const { return m_outline; }

private:
    struct Blob {
        double x = 0, y = 0;                             // middle, 0..1 in the window
        double left = 0, right = 0, top = 0, bottom = 0;
        double area = 0;                                 // part of the window
        double size() const { return std::max(right - left, bottom - top); }
    };
    static Blob measure(const std::vector<float>& mask);
    void aim(const Direction& world, const Rotation& bodyFromWorld);
    bool draw(const FrameSet& frames);
    // Starts with what fills a box, if the model is at least `wanted` sure of it and it covers `inside`.
    bool pickBox(const FrameSet& frames, const std::vector<Direction>& corners, const Rotation& toBody, float wanted,
                 const Direction* inside, Sighting& out);
    Rotation bodyFromWorld(double time) const;
    void settle(const Blob& blob, const Rotation& bodyFromWorld, Sighting& out);

    SubjectModel& m_model;
    std::shared_ptr<const ClipInfo> m_clip;
    std::shared_ptr<const Stabilizer> m_motion;
    SphereWindow m_window;
    std::vector<uint8_t> m_rgb;
    std::vector<float> m_outline;
    // In a world that stands still while the camera turns.
    Direction m_world{0, 1, 0}, m_up{0, 0, 1};
    Direction m_speed{0, 0, 0};  // per second
    double m_size = 20;          // degrees
    double m_time = 0, m_lastSeen = 0;
};

}  // namespace e360
