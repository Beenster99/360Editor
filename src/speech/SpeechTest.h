// Finds speech in files without a window and writes down where and which of two people it is, to try it on real clips.
#pragma once

#include <QStringList>

namespace e360 {
int runSpeechTest(const QStringList& files, const QString& report);  // 0 when every file could be heard
}
