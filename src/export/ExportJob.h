// One export from start to finish: decode, draw through the camera, encode. Blocks, so run it on its own thread.
#pragma once

#include "clean/SoundCleaner.h"
#include "color/Cube.h"
#include "export/VideoWriter.h"
#include "media/Pace.h"
#include "media/SoundFile.h"
#include "render/Blend.h"
#include "render/Effects.h"
#include "render/Framing.h"
#include "render/InBetween.h"
#include "render/Overlay.h"
#include "render/ViewUniforms.h"

#include <atomic>
#include <functional>
#include <vector>

class QOffscreenSurface;

namespace e360 {

// Where the camera points at a moment of the clip (seconds). Called on the export thread.
using CameraPath = std::function<CameraPose(double)>;

// How it moves between two moments either side of the first one. For motion blur.
using CameraSweep = std::function<Sweep(double, double, double)>;

// What lies over the picture at a moment of the export, for a picture of this size. Called on the export thread.
using OverlaysAt = std::function<std::vector<Overlay>(double seconds, QSize picture)>;

// Part of a clip, and how to draw it.
struct ExportPart {
    std::filesystem::path clip;
    ReaderOptions reader;
    CameraPath camera;
    CameraSweep sweep;          // only needed for motion blur
    double shutter = 0;         // motion blur: how much of each frame's time the shutter is open, 0 for a sharp picture
    std::shared_ptr<const Stabilizer> stabilizer;  // may be null
    StabilizeSettings stabilize;
    JoinSettings join;
    std::shared_ptr<const Cube> look;  // null for the clip's own colours
    EffectSettings effects;
    std::vector<ShadowMark> shadows;  // where a shadow is that should go
    double shadowStrength = 1;
    Framing framing;
    std::shared_ptr<MotionFinder> extraFrames;  // makes the frames the clip lacks; null repeats the ones it has
    double start = 0, end = 0;  // seconds of the clip; end 0 means to the end, and `out` needs a real one
    Joint in, out;              // how it takes over from the part before, and the next one from it
    double volume = 1;
    SoundCleaning clean;
    Speed speed;                // the changes above are in the time of the export, not of the clip
};

struct ExportSettings {
    std::filesystem::path output;
    std::vector<ExportPart> parts;  // one after the other
    OverlaysAt overlays;        // may be empty
    SoundBed music;             // the same; counted from the start of the export
    std::string warning;        // something to tell the person when it is done
    int width = 3840, height = 2160;
    double fps = 0;             // 0 keeps the first clip's own
    VideoCodec codec = VideoCodec::H265;
    int64_t bitRate = 60'000'000;
    bool sound = true;
    bool sphere = false;        // a 360 video: every camera gives kWholeSphere, and the picture is twice as wide as high
    bool web = false;           // see WriterOptions
    std::string encoder;        // see WriterOptions
};

struct ExportResult {
    bool ok = false;
    bool cancelled = false;
    std::string error;    // fit to show a person
    std::string warning;  // the file is usable, but the person should know this
    std::string encoder;  // what did the encoding
    std::filesystem::path output;  // the finished file; not the name asked for if that one was in use
    int64_t frames = 0;
    int64_t directPictures = 0;  // source pictures that never left the graphics card, which is much quicker
};

using ExportProgress = std::function<void(int64_t done, int64_t total, const std::string& encoder)>;

// Writes to a temporary name beside `output` and renames at the end, so a file with the final name is always complete.
ExportResult runExport(const ExportSettings& settings, QOffscreenSurface* surface, const std::atomic<bool>& cancel,
                       const ExportProgress& progress);

// One video, or several and something made from them in a folder of their own.
struct ExportTask {
    std::vector<ExportSettings> steps;
    std::filesystem::path folder;  // made for this, and taken away again if anything goes wrong; empty for a single video
    // Called once every step has worked, with their results. Its result, and its error, are those of the whole.
    std::function<ExportResult(const std::vector<ExportResult>&)> finish;
};
ExportResult runTask(const ExportTask& task, QOffscreenSurface* surface, const std::atomic<bool>& cancel, const ExportProgress& progress);

}  // namespace e360
