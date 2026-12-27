// Writes photos to files, one after the other: a view of each, or the whole sphere in its new colours. Blocks, so run it
// on its own thread.
#pragma once

#include "color/Cube.h"
#include "render/Effects.h"
#include "render/ViewUniforms.h"

#include <QImage>
#include <QStringList>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

class QOffscreenSurface;

namespace e360 {

struct PhotoPart {
    std::filesystem::path file;
    CameraPose pose;
    std::shared_ptr<const Cube> look;  // null for its own colours
    EffectSettings effects;            // only show in a view
    ShadowSettings shadow = {};        // the same
};

struct PhotoSettings {
    std::vector<PhotoPart> photos;
    std::filesystem::path folder;
    bool sphere = false;    // the whole of each 360 photo instead of a view; ordinary ones are left out
    double aspect = 16.0 / 9;
    int lines = 2160;       // the shorter side of a view. An ordinary photo keeps its shape and is never made larger.
    bool png = false;
    int quality = 95;       // of a JPEG, up to 100
};

struct PhotoResult {
    int written = 0;
    bool cancelled = false;
    QStringList problems;  // one line for each photo that failed, fit to show a person
    std::filesystem::path first;  // of the files written
};

// `done` counts photos dealt with, whether they worked or not.
using PhotoProgress = std::function<void(int done, int total)>;

// Never replaces a file: a name that is taken gets a number.
PhotoResult runPhotos(const PhotoSettings& settings, QOffscreenSurface* surface, const std::atomic<bool>& cancel, const PhotoProgress& progress);

}  // namespace e360
