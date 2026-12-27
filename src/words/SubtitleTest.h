// Writes down what is said in a file without a window, to try it on real clips.
#pragma once

#include <QString>

namespace e360 {
int runSubtitles(const QString& clip, const QString& subtitles);  // 0 when it worked
}
