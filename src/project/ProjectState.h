// Everything a project remembers, and how it is written to a .360project file (JSON).
#pragma once

#include "project/CameraTrack.h"
#include "project/Follow.h"

#include <QString>
#include <QVariantMap>
#include <optional>

namespace e360 {

struct ProjectState {
    QString clip;  // full path of the footage, which is never changed
    bool lensSwapped = false;
    double trimStart = 0;
    double trimEnd = -1;  // the first moment left out, or -1 for the end of the clip
    QString shape = "16:9";
    CameraTrack track;
    std::optional<Follow> follow;  // the subject the view follows, if any
    StabilizeSettings stabilize;
    QVariantMap settings;  // for other features; see Project::setSetting
    bool operator==(const ProjectState&) const = default;
};

double shapeAspect(const QString& shape);  // width over height, 0 for a shape we don't know

bool saveProject(const QString& file, const ProjectState& state, QString& error);
// The clip path comes back pointing at the footage if it can be found, even if both files moved together.
std::optional<ProjectState> loadProject(const QString& file, QString& error);

}  // namespace e360
