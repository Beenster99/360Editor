// Works out how to turn the picture against the camera's movement, from the motion data in a DJI clip.
#pragma once

#include "media/SphereModel.h"

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

// What the person chose. Plain values, so a project file or an export can keep a copy.
struct StabilizeSettings {
    bool steady = true;          // take out shake, and follow the camera's turns smoothly
    bool level = true;           // keep the horizon level
    bool lockDirection = false;  // keep facing the way the clip started; replaces `steady`
    double smoothness = 0.5;     // 0..1, how slowly the view follows a turn
    bool operator==(const StabilizeSettings&) const = default;
};

// Row-major rotation.
using Rotation = std::array<double, 9>;
inline constexpr Rotation kNoRotation{1, 0, 0, 0, 1, 0, 0, 0, 1};

// Never changes after loading, so any number of threads may share one.
class Stabilizer {
public:
    // Unit quaternion taking body axes to a world whose +Z is up.
    struct Attitude { double w = 1, x = 0, y = 0, z = 0; };

    // Reads the whole clip's motion data: takes a moment on long clips, so call it off the GUI thread.
    // Returns nullptr with `error` set when the clip has none.
    static std::shared_ptr<const Stabilizer> load(const std::filesystem::path& clip, CameraModel camera,
                                                  std::string& error);
    // One attitude per frame time, times rising. For tests and for other sources of motion.
    static std::shared_ptr<const Stabilizer> fromAttitudes(std::vector<double> times, std::vector<Attitude> attitudes,
                                                           CameraModel camera = CameraModel::Unknown);

    // Takes stabilised view axes to body axes for the picture shown at `seconds` from the start of the clip.
    // Pass it to makeUniforms.
    Rotation bodyFromView(double seconds, const StabilizeSettings& settings) const;

    const std::vector<std::string>& notes() const { return m_notes; }

private:
    Stabilizer() = default;
    Attitude smoothed(double seconds, double sigma) const;
    Attitude at(double seconds) const;

    std::vector<double> m_times;
    std::vector<Attitude> m_attitudes;
    Attitude m_bodyFromUpright;  // body axes from the clip's usual upright pose: x right, y forward, z up
    std::vector<std::string> m_notes;
};

}  // namespace e360
