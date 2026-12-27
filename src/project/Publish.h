// What a website such as YouTube shows beside the finished video.
#pragma once

#include <QString>

namespace e360 {

// Where a new part of the video begins, by its name. It lasts until the next one.
struct Chapter {
    double start = 0;  // seconds of the timeline
    QString name;
    bool operator==(const Chapter&) const = default;
};

struct Publish {
    QString title, description, tags, playlist;  // tags with commas between them
    bool operator==(const Publish&) const = default;
};

}  // namespace e360
