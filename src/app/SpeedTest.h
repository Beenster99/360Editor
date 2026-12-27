// Measures how well this computer plays a clip or a project, and writes the answer to a text file.
#pragma once

#include <QObject>
#include <QString>

namespace e360 {

class Player;

// Decodes for a few seconds flat out, then plays for `seconds`, writes `reportPath` and quits the app. Without a clip it
// plays whatever is opened next, such as a project.
void runSpeedTest(Player& player, const QString& clip, const QString& reportPath, double seconds);

}  // namespace e360
