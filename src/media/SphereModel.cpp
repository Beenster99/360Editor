#include "media/SphereModel.h"

#include "osv/container/OsvFile.h"
#include "osv/geom/LensRig.h"
#include "osv/geom/StreamScaling.h"
#include "osv/meta/CalibrationSelector.h"
#include "osv/meta/MetadataTrack.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace e360 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// The schema name in the file header identifies the product. The Osmo 360 II names its own schema
// (OQ102) but lays its fields out like the Avata 360, so the layout alone cannot tell the two apart.
CameraModel identify(const osv::meta::MetadataTrack& meta) {
    const std::string proto = lower(meta.clip().header.protoFileName);
    if (proto.find("oq102") != std::string::npos) return CameraModel::Osmo360II;
    if (proto.find("avata360") != std::string::npos) return CameraModel::Avata360;
    if (proto.find("oq101") != std::string::npos || proto.find("osmo360") != std::string::npos)
        return CameraModel::Osmo360;
    return CameraModel::Unknown;
}

Lens toLens(const osv::geom::LensRig& rig, int i) {
    const auto& kb = rig.lens[size_t(i)];
    Lens out;
    out.focal = {kb.fx, kb.fy};
    out.centre = {kb.cx, kb.cy};
    out.k = kb.k;
    out.maxTheta = kb.thetaMaxRad;
    std::copy(std::begin(rig.bodyToLens[size_t(i)].m), std::end(rig.bodyToLens[size_t(i)].m), out.bodyToLens.begin());
    return out;
}

// The Osmo 360 II measures its lenses from the front lens (x image right, y image down, z out of the
// glass) where the Osmo 360 measures from the camera's body. Changes `lens` to start from our body axes.
void startFromBody(Lens& lens) {
    for (size_t row = 0; row < 9; row += 3) {
        const double y = lens.bodyToLens[row + 1], z = lens.bodyToLens[row + 2];
        lens.bodyToLens[row + 1] = z;   // forward is the front lens's z
        lens.bodyToLens[row + 2] = -y;  // up is its -y
    }
}

}  // namespace

const char* cameraModelName(CameraModel model) {
    switch (model) {
    case CameraModel::Osmo360: return "DJI Osmo 360";
    case CameraModel::Osmo360II: return "DJI Osmo 360 II";
    case CameraModel::Avata360: return "DJI Avata 360";
    case CameraModel::Unknown: break;
    }
    return "Unknown 360 camera";
}

std::optional<SphereModel> readDjiSphereModel(const std::filesystem::path& path, const SphereOptions& options,
                                              std::string& error) {
    using namespace osv;
    auto file = OsvFile::open(path);
    if (!file.ok()) {
        error = file.error().toString();
        return std::nullopt;
    }
    auto meta = meta::MetadataTrack::load(file.value());
    if (!meta.ok()) {
        error = meta.error().toString();
        return std::nullopt;
    }
    if (!meta.value().hasCalibration()) {
        error = "The file has camera metadata but no lens calibration.";
        return std::nullopt;
    }
    auto order = meta.value().lensStreamOrder();
    if (!order.ok()) {
        error = order.error().toString();
        return std::nullopt;
    }

    SphereModel model;
    model.camera = identify(meta.value());
    model.cameraName = meta.value().clip().header.productName;
    model.notes.push_back("Metadata schema: " + meta.value().clip().header.protoFileName);
    model.notes.push_back(order.value().source);

    switch (meta.value().stream().colorMode) {
        case meta::ColorMode::DLogM: model.profile = ColorProfile::DLogM; break;
        case meta::ColorMode::DLog: model.profile = ColorProfile::DLog; break;
        case meta::ColorMode::HLG: model.profile = ColorProfile::Hlg; break;
        default: break;
    }

    const TrackInfo* video = file.value().track(order.value().slaveTrackId);
    int w = int(video->width);
    int h = int(video->height);
    if (w <= 0 || h <= 0) {
        w = int(video->codedWidth());
        h = int(video->codedHeight());
    }
    model.sideBySide = order.value().sideBySide;
    model.lensWidth = model.sideBySide ? w / 2 : w;
    model.lensHeight = h;

    std::vector<std::string> warnings;
    auto selected = meta::CalibrationSelector::select(meta.value().stream(), {}, &warnings);
    if (!selected.ok()) {
        error = selected.error().toString();
        return std::nullopt;
    }
    const auto& cal = selected.value();
    model.notes.push_back("Calibration: " + cal.sourceSlave + " / " + cal.sourceMaster);

    const double dfl = meta.value().clip().digitalFocalLength;
    const double fxMean = 0.5 * (double(cal.slave.fx) + double(cal.master.fx));
    // The Osmo 360 II always shows the whole lens picture, only smaller, where the Osmo 360 crops some modes.
    // The focal length it writes beside the calibration belongs to something else, so it must not be used.
    const bool wholePicture = model.camera == CameraModel::Osmo360II;
    std::optional<double> scale;
    if (wholePicture) scale = double(model.lensWidth) / cal.slave.width;
    auto scaling = geom::StreamScaling::derive(model.lensWidth, model.lensHeight, int(cal.slave.width),
                                               int(cal.slave.height), dfl, fxMean, scale, &warnings);
    if (!scaling.ok()) {
        error = scaling.error().toString();
        return std::nullopt;
    }
    auto rig = geom::LensRig::build(
        cal, scaling.value(),
        wholePicture ? geom::FocalSource::ScaledCalibration : geom::FocalSource::DigitalFocalLength, dfl, {});
    if (!rig.ok()) {
        error = rig.error().toString();
        return std::nullopt;
    }
    model.notes.insert(model.notes.end(), warnings.begin(), warnings.end());
    model.notes.insert(model.notes.end(), rig.value().notes.begin(), rig.value().notes.end());

    // The Osmo 360 stores the rear (slave) lens first, the Osmo 360 II the front (master) lens.
    // Checked on real 360 II clips: what the two lenses see at the join only lines up in this order.
    bool masterFirst = model.camera == CameraModel::Osmo360II;
    model.lensOrderAssumed = model.camera != CameraModel::Osmo360 && model.camera != CameraModel::Osmo360II;
    if (options.swapLenses) masterFirst = !masterFirst;
    model.notes.push_back(masterFirst ? "Lens order: front lens first" : "Lens order: rear lens first");

    model.trackId = {int(order.value().slaveTrackId), int(order.value().masterTrackId)};
    model.lens[0] = toLens(rig.value(), masterFirst ? geom::kMasterLens : geom::kSlaveLens);
    model.lens[1] = toLens(rig.value(), masterFirst ? geom::kSlaveLens : geom::kMasterLens);
    if (model.camera == CameraModel::Osmo360II)
        for (Lens& lens : model.lens) startFromBody(lens);
    return model;
}

bool projectToLens(const Lens& lens, const std::array<double, 3>& d, std::array<double, 2>& px, double& theta) {
    const auto& m = lens.bodyToLens;
    const double x = m[0] * d[0] + m[1] * d[1] + m[2] * d[2];
    const double y = m[3] * d[0] + m[4] * d[1] + m[5] * d[2];
    const double z = m[6] * d[0] + m[7] * d[1] + m[8] * d[2];
    const double r = std::hypot(x, y);
    theta = std::atan2(r, z);
    if (theta > lens.maxTheta) return false;
    const double t2 = theta * theta;
    const double td =
        theta * (1 + t2 * (lens.k[0] + t2 * (lens.k[1] + t2 * (lens.k[2] + t2 * (lens.k[3] + t2 * lens.k[4])))));
    const double s = r > 1e-12 ? td / r : 1.0;
    px = {lens.centre[0] + lens.focal[0] * x * s, lens.centre[1] + lens.focal[1] * y * s};
    return true;
}

}  // namespace e360
