// One window's worth of parts, joined up: what the project says, the preview shows and the exporter writes.
#pragma once

#include "app/Player.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "project/Project.h"
#include "project/Recent.h"
#include "project/Recovery.h"
#include "reframe/AutoReframe.h"
#include "speech/VoiceSwitch.h"
#include "track/Tracker.h"
#include "words/Transcript.h"

class QQmlContext;

namespace e360 {

class Session : public QObject {
public:
    Session();

    Player player;
    Project project{&player};
    Exporter exporter;
    Recent recent;
    Recovery recovery{&project};  // idle until started
    Colors colors{&player, &project};
    Tracker tracker{&player, &project};
    VoiceSwitch voice{&player, &project};
    AutoReframe reframe{&player, &project, &voice};

    Transcript transcript{&player, &project};

    void give(QQmlContext* context);  // under the names the window knows

private:
    void describe();  // the timeline to the exporter
    void showLensAndEffects();
    void showTitles();
    void showBlur();
    void showMix();  // the neighbouring section's picture, while one turns into the other
    std::vector<ExportPart> parts();
    ExportPart part(SectionJob job);

    std::vector<Title> lettering() const;  // captions, and the titles over them

    std::shared_ptr<const TitleSet> m_titles;
    int m_titlesVersion = -1;
    // The neighbour as it was when last needed.
    struct {
        ExportPart part;
        int section = -1, version = -1;
    } m_beside;
};

}  // namespace e360
