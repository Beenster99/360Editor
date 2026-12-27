// Measures what a light copy gains, for `--light-test`: how long it takes to make, how large it is, and how quickly pictures come
// out of it compared with the clip.
#pragma once

#include <QString>

namespace e360 {

int runLightTest(const QString& clip, const QString& report);  // the program's exit code

}  // namespace e360
