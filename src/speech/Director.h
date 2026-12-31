// Decides when the view turns to the person speaking and when it looks elsewhere, and writes that as keyframes.
// Plain maths, no Qt.
#pragma once

#include "project/Follow.h"
#include "speech/SpeechFinder.h"

namespace e360 {

// Where someone speaks. `sensitivity` runs from 0 (only clear speech) to 1 (anything that might be).
std::vector<Speech> speechIn(const Heard& heard, double sensitivity);

struct TurnSettings {
    double before = 0.6;    // seconds the view starts to turn before the first word
    double turn = 1.2;      // seconds a turn takes; 0 cuts
    double pause = 2.5;     // shorter silences don't send the view away
    double shortest = 4;    // seconds the view stays at least
    double longest = 15;    // and at most in a silence, when there are several views to choose from
};

// The view looks one way from `start`, where the turn towards it begins, until the next shot starts.
struct Shot {
    static constexpr int kSpeaker = -1;
    int view = 0;  // which of the views for silences; kSpeaker for the first person who speaks, one less for the second
    bool onSpeaker() const { return view < 0; }
    size_t who() const { return size_t(-1 - view); }  // when on a speaker
    double start = 0;
    bool operator==(const Shot&) const = default;
};
// From `start` to `end`, never empty. When two people talk, the view goes to the one who speaks, but stays with the other
// through a word or two, so that it never goes back and forth quicker than `shortest`. `views` is how many there are for silences, at least 1, taken in turn.
std::vector<Shot> planShots(const std::vector<Speech>& speech, double start, double end, int views, const TurnSettings& settings);

// A way to look that the person chose.
struct Aim {
    CameraPose pose;                       // as it was in the preview
    std::array<double, 3> body{0, 1, 0};   // the same direction as seen from the camera itself
    std::shared_ptr<const SubjectPath> path;  // or where a tracked subject was
    bool onCamera = false;                 // stay on `body` or `path` while the steadied view turns against the camera
};

// Keyframes for the shots, from the first shot's start to `last`, the time of the last picture.
CameraTrack directShots(const std::vector<Shot>& shots, double last, double frame, const std::vector<Aim>& speakers, const std::vector<Aim>& views,
                        const TurnSettings& settings, const Stabilizer* stabilizer, const StabilizeSettings& steady);

}  // namespace e360
