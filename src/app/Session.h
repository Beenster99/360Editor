// One window's worth of parts, joined up: what the project says, the preview shows and the exporter writes.
#pragma once

#include "app/FirstSteps.h"
#include "app/Journal.h"
#include "app/MomentViewer.h"
#include "app/Player.h"
#include "app/ShadowMarker.h"
#include "assistant/Account.h"
#include "assistant/SceneSearch.h"
#include "assistant/Voice.h"
#include "assistant/WordEdit.h"
#include "assistant/Writer.h"
#include "beat/Rhythm.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "export/PhotoExporter.h"
#include "gps/GpsOverlay.h"
#include "highlights/Highlights.h"
#include "light/LightCopies.h"
#include "project/MediaShelf.h"
#include "project/Project.h"
#include "project/Recent.h"
#include "project/Recovery.h"
#include "publish/Publisher.h"
#include "reframe/AutoReframe.h"
#include "reframe/TravelView.h"
#include "settings/AppSettings.h"
#include "settings/Machine.h"
#include "speech/VoiceSwitch.h"
#include "thumbnail/ThumbnailMaker.h"
#include "track/Tracker.h"
#include "words/Transcript.h"

class QQmlContext;

namespace e360 {

// How a section is framed in a picture shape: its settings named "frame.<shape>.…".
Framing framingOf(const QVariantMap& settings, const QString& shape);

class Session : public QObject {
public:
    Session();

    Journal journal;  // first, so that it is the last to go. Idle until keepJournal()
    AppSettings settings;
    Machine machine;
    Player player;
    Project project{&player};
    MediaShelf shelf{&project};
    Exporter exporter;
    PhotoExporter photos;
    FirstSteps steps{&player, &project, &exporter};  // not shown until begun
    Recent recent;
    Recovery recovery{&project};  // idle until started
    Colors colors{&player, &project};
    GpsOverlay gps{&project};
    Tracker tracker{&player, &project};
    VoiceSwitch voice{&player, &project};
    AutoReframe reframe{&player, &project, &voice};
    ShadowMarker shadow{&player, &project};
    ThumbnailMaker thumbnail{&project};
    LightCopies light{&player, &project};
    Highlights highlights{&player, &project};
    MomentViewer momentViewer{&player, &highlights};
    Rhythm rhythm{&project};
    TravelView travel{&player, &project};

    Transcript transcript{&player, &project};
    YouTubeAccount youtube;
    Uploader uploader{&youtube};
    Publisher publish{&project, &exporter, &thumbnail, &transcript, &uploader};
    Account ai;
    WordEdit wordEdit{&ai, &project};
    SceneSearch sceneSearch{&ai, &project};
    Writer writer{&ai, &project};
    Voice voiceOver{&ai, &project};

    void keepJournal(const QString& folder, const QString& about);
    void give(QQmlContext* context);  // under the names the window knows
    // What an export in one of Exporter's shapes is made of.
    std::vector<ExportPart> parts(const QString& shape);
    OverlaysAt overlays(const QString& shape) const;
    // The same for another editor: a new folder with parts and a timeline. `base` says how the videos are made.
    ExportTask handoff(const ExportSettings& base, const QString& folder);

private:
    void useSettings();  // hands on what the person chose for the whole program
    void describe();  // the timeline to the exporter
    void showLensAndEffects();
    void showBlur();
    void showTitles();  // and the gauges, which lie under them
    void showMix();  // the neighbouring section's picture, while one turns into the other
    std::vector<PhotoPart> photoParts(bool onlyCurrent, bool onlySpheres);
    ExportPart stillPart(SectionJob job, double pop = 0);
    ExportPart clipPart(int media);  // a clip of the project with its colours, for looking at
    ExportPart part(SectionJob job, const QString& shape, double pop = 0);  // `pop` makes its colours stronger
    std::shared_ptr<MotionFinder> extraFrames();

    std::vector<Title> lettering(double aspect) const;  // captions, and the titles over them

    // The choices as they were when last handed on.
    struct {
        int graphics = AppSettings::Everything, format = -1, quality = -1;
        QString videos, photos;
        bool begun = false;
    } m_used;
    std::shared_ptr<const TitleSet> m_titles;
    int m_titlesVersion = -1;
    std::weak_ptr<MotionFinder> m_extraFrames;  // goes, with the memory it takes, when no export needs it
    // The neighbour as it was when last needed.
    struct {
        ExportPart part;
        int section = -1, version = -1;
    } m_beside;
};

}  // namespace e360
