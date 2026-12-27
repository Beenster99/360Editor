// How a clip's pixels map onto the sphere around the camera.
//
// Frames used everywhere in 360Editor:
//   body : +X right, +Y forward (out of the master lens), +Z up.
//   lens : +x image right, +y image down, +z out of the glass.
#pragma once

#include "media/ColorProfile.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace e360 {

enum class Projection {
    Flat,         // an ordinary video
    DualFisheye,  // two lenses, either as two video tracks or side by side in one
    Equirect      // an already stitched 2:1 panorama
};

enum class CameraModel { Unknown, Osmo360, Osmo360II, Avata360 };
const char* cameraModelName(CameraModel model);

// One lens, in the pixels of its own (square) picture.
struct Lens {
    std::array<double, 2> focal{};
    std::array<double, 2> centre{};
    std::array<double, 5> k{};      // theta_d = t(1 + k0 t^2 + k1 t^4 + ... + k4 t^10)
    double maxTheta = 0.0;          // radians from the optical axis that still hold picture
    std::array<double, 9> bodyToLens{1, 0, 0, 0, 1, 0, 0, 0, 1};  // row major
};

struct SphereModel {
    CameraModel camera = CameraModel::Unknown;
    std::string cameraName;            // as written by the camera, for display
    bool sideBySide = false;           // both lenses in one track, picture 0 on the left
    int lensWidth = 0, lensHeight = 0; // size of one lens picture
    // lens[i] describes picture i: the track with id trackId[i], or the left/right half.
    std::array<Lens, 2> lens{};
    std::array<int, 2> trackId{};
    ColorProfile profile = ColorProfile::Normal;  // as the camera says
    bool lensOrderAssumed = false;     // true when no clip has confirmed the order for this camera
    std::vector<std::string> notes;    // how the numbers were arrived at, for the diagnostics panel
};

struct SphereOptions {
    bool swapLenses = false;  // use when a clip opens with front and back exchanged
};

// Reads the lens calibration of a DJI .osv or .lrf file.
// Returns nullopt with `error` set when the file has none that can be used.
std::optional<SphereModel> readDjiSphereModel(const std::filesystem::path& path, const SphereOptions& options,
                                              std::string& error);

// Pixel of `lens` that sees body direction d; false when d is outside the lens.
bool projectToLens(const Lens& lens, const std::array<double, 3>& d, std::array<double, 2>& px, double& theta);

}  // namespace e360
