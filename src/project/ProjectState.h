// Everything a project remembers, and how it is written to a .360project file (JSON).
#pragma once

#include "gps/GpsLook.h"
#include "media/Pace.h"
#include "project/CameraTrack.h"
#include "project/Follow.h"
#include "project/Music.h"
#include "project/Publish.h"
#include "project/Thumbnail.h"
#include "project/Tracks.h"
#include "render/Blend.h"
#include "titles/Title.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <optional>
#include <vector>

namespace e360 {

// Tells the sections of a timeline apart while the program runs. It is not saved, and says nothing about what is in them.
struct SectionId {
    int value = 0;
    static SectionId fresh() { static int last = 0; return {++last}; }
    bool operator==(const SectionId&) const { return true; }
};

// Part of one clip, with everything the person chose for it. Times are seconds of the clip, wherever the section
// sits on the timeline, except for `at`.
struct Section {
    QString clip;  // full path of the footage, which is never changed
    bool lensSwapped = false;
    double trimStart = 0;
    double trimEnd = -1;  // the first moment left out, or -1 for the end of the clip
    Speed speed;          // only counts on the timeline
    CameraTrack track;
    std::optional<Follow> follow;  // the subject the view follows, if any
    StabilizeSettings stabilize;
    QVariantMap settings;  // for other features; see Project::setSetting
    // How it takes over from the section before. The first section can only come out of black or white.
    Blend entrance = Blend::None;
    double entranceSeconds = 1;
    int onTrack = kMainTrack;
    double at = 0;  // where on the timeline it starts. Only on the other tracks: on the main one that follows from what is before it
    SectionId id;
    bool operator==(const Section&) const = default;
};

// Where the person was when the project was saved. It comes along with every save, but moving about is not a change.
struct Bookmark {
    bool media = false;  // looking at clip `index` on its own, instead of at section `index`
    int index = 0;
    double time = -1;  // of the clip, or -1 for its start
    bool operator==(const Bookmark&) const { return true; }
};

// What the finished video should be, which the person chooses for the whole project.
struct Output {
    QString shape = "16:9";
    int lines = 2160;  // the shorter side
    double fps = 0;    // or 0 for the same as the footage
    bool operator==(const Output&) const = default;
};

// Captions for what is said, one look for the whole video. Their words are in the settings of each section; see src/words.
struct CaptionStyle {
    bool show = false;
    int amount = 0;      // at once: 0 up to two lines, 1 one line, 2 a few words
    double size = 5;     // as in Title
    double rise = 7;     // hundredths of the picture's height below them
    QString font;
    bool bold = true;
    QColor color = Qt::white;
    TitleBack back = TitleBack::Shadow;
    bool operator==(const CaptionStyle&) const = default;
};

// Empty space between two sections is a section too, of a clip that isn't a file: black and silent (see media/PhotoFile.h).
// So everything lies end to end, and playing and exporting need to know nothing of it. Only its length is saved.
bool isEmpty(const Section& s);
Section emptySpace(double seconds);

struct ProjectState {
    Output output;
    // The clips to choose from, each once. What is set on one of these is what a new section of it starts with.
    std::vector<Section> media;
    // The timeline. First the main track in order, see isEmpty for its gaps; then what lies on the other tracks for clips. Project
    // keeps them so after every change.
    std::vector<Section> sections;
    double fadeOut = 0;             // seconds to black at the very end, 0 for none
    std::vector<Title> titles;      // the last lies on top
    std::vector<Music> music;
    QStringList sounds;             // the sound files to choose from, each once; all that are in `music` except the sound of clips, and maybe more
    CaptionStyle captions;
    std::vector<Chapter> chapters;  // in order
    Publish publish;
    std::optional<Thumbnail> thumbnail;
    Gps gps;                        // recorded rides, and the gauges that show them
    std::vector<Track> tracks = usualTracks();
    Bookmark place;
    bool operator==(const ProjectState&) const = default;
};

double shapeAspect(const QString& shape);  // width over height, 0 for a shape we don't know
bool usable(const Output& output);
void listSounds(ProjectState& state);  // adds those of the music to `sounds`
inline bool isLocked(const ProjectState& s, int track) { return isLocked(s.tracks, track); }
// Rows for things that may lie over each other in time, counted from 0 within each track.
struct Lying { int track; double from, to; };
std::vector<int> rowsOf(const std::vector<Lying>& things);
int mainCount(const std::vector<Section>& sections);  // how many are on the main track

bool saveProject(const QString& file, const ProjectState& state, QString& error);
// Clip paths come back pointing at the footage if it can be found, even if all the files moved together.
std::optional<ProjectState> loadProject(const QString& file, QString& error);
// The first clip that isn't where the project says, or an empty string.
QString missingClip(const ProjectState& state);
// Points everything that used `from` at `to`, and any other missing clip at a file of its name in the same folder.
void moveClip(ProjectState& state, const QString& from, const QString& to);

}  // namespace e360
