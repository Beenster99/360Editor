// One window's worth of parts, joined up: what the project says, the preview shows and the exporter writes.
#pragma once

#include "app/Player.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "export/PhotoExporter.h"
#include "project/Project.h"
#include "project/Recent.h"
#include "project/Recovery.h"
#include "reframe/AutoReframe.h"
#include "reframe/TravelView.h"
#include "speech/VoiceSwitch.h"
#include "track/Tracker.h"

class QQmlContext;

namespace e360 {

class Session : public QObject {
public:
    Session();

    Player player;
    Project project{&player};
    Exporter exporter;
    PhotoExporter photos;
    Recent recent;
    Recovery recovery{&project};  // idle until started
    Colors colors{&player, &project};
    Tracker tracker{&player, &project};
    VoiceSwitch voice{&player, &project};
    AutoReframe reframe{&player, &project, &voice};
    TravelView travel{&player, &project};

    void give(QQmlContext* context);  // under the names the window knows

private:
    void describe();  // the timeline to the exporter
    void showLensAndEffects();
    void showTitles();
    void showBlur();
    void showMix();  // the neighbouring section's picture, while one turns into the other
    std::vector<ExportPart> parts();
    ExportPart part(SectionJob job);
    std::vector<PhotoPart> photoParts(bool onlyCurrent, bool onlySpheres);
    std::shared_ptr<MotionFinder> extraFrames();

    std::shared_ptr<const TitleSet> m_titles;
    std::weak_ptr<MotionFinder> m_extraFrames;  // goes, with the memory it takes, when no export needs it
    // The neighbour as it was when last needed.
    struct {
        ExportPart part;
        int section = -1, version = -1;
    } m_beside;
};

}  // namespace e360
