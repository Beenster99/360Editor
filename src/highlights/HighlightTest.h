// Finds the best moments of files without a window and writes them down, to try it on real clips.
#pragma once

#include <QStringList>

namespace e360 {
int runHighlightTest(const QStringList& files, const QString& report, bool processor);  // 0 when every file could be read
}
