// One window's worth of parts, joined up: what the project says, the preview shows and the exporter writes.
#pragma once

#include "app/Player.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "project/Project.h"
#include "track/Tracker.h"

class QQmlContext;

namespace e360 {

class Session : public QObject {
public:
    Session();

    Player player;
    Project project{&player};
    Exporter exporter;
    Colors colors{&player, &project};
    Tracker tracker{&player, &project};

    void give(QQmlContext* context);  // under the names the window knows

private:
    void describe();  // the timeline to the exporter
    void showJoin();
    std::vector<ExportPart> parts();
};

}  // namespace e360
