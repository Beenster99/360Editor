// A timeline for another editor: "Final Cut Pro 7 XML" (xmeml), which DaVinci Resolve and Premiere Pro both import.
// Only the writing. Session::handoff makes the videos, pictures and sounds that it points to.
#pragma once

#include "export/VideoWriter.h"

#include <QByteArray>
#include <QSize>
#include <QString>
#include <filesystem>
#include <vector>

namespace e360 {

// Everything counts in frames of the timeline.
struct HandoffTimeline {
    // A finished video of one section. They follow each other without gaps.
    struct Clip {
        std::filesystem::path file;
        int64_t frames = 0;  // in the file
        int64_t before = 0;  // of those, how many come before the section begins: spare ones, for trimming
        int64_t length = 0;  // of the section
        int64_t half = 0;    // of the dissolve into the next section: this many frames on each side of the cut
        bool sound = false;
    };
    // A see-through picture as large as the video.
    struct Still {
        std::filesystem::path file;
        int64_t start = 0, end = 0, fade = 0;
    };
    // A stereo sound file at 48 kHz.
    struct Sound {
        std::filesystem::path file;
        int64_t frames = 0;             // in the file
        int64_t start = 0, from = 0, length = 0, fadeIn = 0, fadeOut = 0;
        double volume = 1;
    };
    QString name;
    Rate rate;
    QSize size;
    std::vector<Clip> clips;
    std::vector<Still> stills;
    std::vector<Sound> sounds;
};

QByteArray writeTimeline(const HandoffTimeline& timeline);

}  // namespace e360
