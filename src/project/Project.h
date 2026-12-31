// The edit in progress: the timeline, trim, picture shape, keyframes, undo and the project file.
// Sits between the player and the preview: it moves the view while the clip plays, and turns
// what the person does to the view into keyframes.
//
// The person is always somewhere: in a section of the timeline, or looking at one of the clips it can be made from.
// Trim, keyframes, tracking, stabilisation and settings all belong to that place, and move on with the playhead.
#pragma once

#include "app/Player.h"
#include "project/Library.h"
#include "project/ProjectState.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>
#include <QVariantList>
#include <algorithm>
#include <utility>
#include <vector>

namespace e360 {

// One section with everything needed to draw it without the project, on any thread.
struct SectionJob {
    Section section;
    CameraFunction camera;
    std::shared_ptr<const Stabilizer> stabilizer;  // may be null
    Filmed filmed;
    Joint in, out;
    SweepFunction sweep = {};
    double view = 0;  // clip time where the whole section begins, of which this may be a part
};

// A stretch of the finished video that shows one section. Where a clip on a higher track covers part of one below, the one below
// makes several shots or none. They lie end to end, and playing and exporting know only them.
struct Showing {
    Section section;  // only the part that shows. Of a hidden track, an empty clip in its place
    int source = 0;   // which of the sections it is a part of
    double start = 0;     // on the timeline
    double length = 0;
    double end = 0;       // clip time, a real one
    double view = 0;      // clip time: where the whole section begins
    Joint in, out;
};

// A part of clip number `media` of the project, in clip time.
struct ClipPart {
    int media = 0;
    double start = 0, end = 0;
    std::optional<CameraTrack> track;  // in place of the clip's own
};

class Project : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY changed)
    Q_PROPERTY(double aspect READ aspect NOTIFY changed)
    // What an export starts from: the shorter side in pixels, and frames a second or 0 for the same as the footage.
    Q_PROPERTY(int lines READ lines NOTIFY changed)
    Q_PROPERTY(double fps READ fps NOTIFY changed)
    // The timeline, or the clip being looked at: how far along the playhead is, and how long the whole is. Seconds.
    Q_PROPERTY(double now READ now NOTIFY placeChanged)
    Q_PROPERTY(double length READ length NOTIFY changed)
    // How fast the section at the playhead plays at its start and its end.
    Q_PROPERTY(double speed READ speed NOTIFY changed)
    Q_PROPERTY(double speedAtEnd READ speedAtEnd NOTIFY changed)
    // Each has: clip, name, picture, length, fps, is360, photo, high (picture lines), used (on the timeline), current, problem.
    Q_PROPERTY(QVariantList media READ media NOTIFY mediaChanged)
    // Each has: name, picture, start and end (on the timeline), keys (on the timeline too; those outside are
    // left where they would be), speed, speedAtEnd,
    // empty (space between clips; see isEmpty), number (from 1, not counting empty ones),
    // track, photo,
    // sound (it has any), soundLink (0 while its sound is with the picture), following, followStart, followEnd (on the timeline), problem, entrance (a Blend), entranceSeconds as chosen, half as it fits (see Joint).
    Q_PROPERTY(QVariantList sections READ sections NOTIFY sectionsChanged)
    // From the top down. Each has: id, kind (a TrackKind), number, name, hidden, locked, main (the one that can't be removed),
    // lanes (rows it needs, because things lie over each other), used (something is on it).
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(int mainCount READ mainCount NOTIFY changed)  // the sections on the main track, which come first
    Q_PROPERTY(bool covered READ covered NOTIFY placeChanged)  // what is on screen is not in the video here: a higher track covers it, or it is hidden
    Q_PROPERTY(int mediaCount READ mediaCount NOTIFY changed)
    Q_PROPERTY(int photoCount READ photoCount NOTIFY changed)  // those among the media
    Q_PROPERTY(int sectionCount READ sectionCount NOTIFY changed)
    Q_PROPERTY(int section READ sectionIndex NOTIFY changed)  // where the playhead is, or -1 while looking at a clip
    Q_PROPERTY(bool inSpace READ inSpace NOTIFY changed)  // the playhead is in empty space, which has no settings
    Q_PROPERTY(int clipCount READ clipCount NOTIFY changed)  // the sections that are not empty
    Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
    Q_PROPERTY(double fadeOut READ fadeOut WRITE setFadeOut NOTIFY changed)
    Q_PROPERTY(double fadeHalf READ fadeHalf NOTIFY changed)  // as long as it fits
    // Each has what e360::Title has, by the same names, and: end, lane (its row in its track, from 0), box (where it lies, in parts of
    // the picture).
    Q_PROPERTY(QVariantList titles READ titles NOTIFY titlesChanged)
    Q_PROPERTY(int title READ title WRITE selectTitle NOTIFY changed)  // the one whose settings show, or -1
    // Each has what e360::Music has, by the same names (seconds is how long it really plays), and: name, whole (seconds
    // of the file), problem, reading. The sound of a clip has a link that isn't 0, and: low (the least that `from` can be),
    // wind, others. row counts from 0, in its track.
    Q_PROPERTY(QVariantList musics READ musics NOTIFY musicsChanged)
    Q_PROPERTY(int music READ music WRITE selectMusic NOTIFY changed)  // the one whose settings show, or -1
    // The sound files to choose from. Each has: file, url, name, length (0 if not known), used (on the timeline), current, problem, reading.
    Q_PROPERTY(QVariantList sounds READ sounds NOTIFY soundsChanged)
    // What e360::CaptionStyle has, by the same names.
    Q_PROPERTY(QVariantMap captions READ captions NOTIFY changed)
    // Each has: start, seconds (until the next one), name.
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)
    Q_PROPERTY(double timelineLength READ timelineLength NOTIFY changed)
    Q_PROPERTY(bool canSplit READ canSplit NOTIFY placeChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY changed)
    // Clip seconds. trimEnd is the first moment left out, and always a real time.
    Q_PROPERTY(double trimStart READ trimStart WRITE setTrimStart NOTIFY changed)
    Q_PROPERTY(double trimEnd READ trimEnd WRITE setTrimEnd NOTIFY changed)
    Q_PROPERTY(bool trimmed READ trimmed NOTIFY changed)
    Q_PROPERTY(QVariantList keyTimes READ keyTimes NOTIFY keyTimesChanged)
    Q_PROPERTY(int keyCount READ keyCount NOTIFY changed)
    // The keyframe under the playhead, or -1.
    Q_PROPERTY(int currentKey READ currentKey NOTIFY placeChanged)
    // The keyframe that starts the move the playhead is in, or -1 outside any move.
    Q_PROPERTY(int moveKey READ moveKey NOTIFY placeChanged)
    Q_PROPERTY(int ease READ ease WRITE setEase NOTIFY placeChanged)
    // The moves between keyframes, one fewer than there are keyframes. Each has: ease, curve (its handles, see MoveCurve),
    // from and to (clip times).
    Q_PROPERTY(QVariantList moves READ moves NOTIFY movesChanged)
    // Following a tracked subject. While it does, turning the view changes where in the picture the subject is.
    Q_PROPERTY(bool following READ following NOTIFY changed)
    Q_PROPERTY(double followStart READ followStart NOTIFY changed)
    Q_PROPERTY(double followEnd READ followEnd NOTIFY changed)
    Q_PROPERTY(double followCalm READ followCalm WRITE setFollowCalm NOTIFY changed)
    Q_PROPERTY(bool subjectCentred READ subjectCentred NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(bool canSave READ canSave NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool hasFile READ hasFile NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString file READ file NOTIFY changed)
    Q_PROPERTY(QString clip READ clip NOTIFY placeChanged)  // the file that shows, or empty
    // Made with New project, or a file. Clips opened on their own are not a project until they are saved.
    Q_PROPERTY(bool begun READ begun NOTIFY changed)
    // Mention this in a binding that calls setting(), so that it follows undo and opening another project.
    Q_PROPERTY(int settingsVersion READ settingsVersion NOTIFY changed)

public:
    explicit Project(Player* player, QObject* parent = nullptr);

    // The camera at any time in the clip at the playhead. It holds its own copy, so another thread may keep and call it.
    CameraFunction camera() const;

    // How the view on screen moves during one frame of the finished video, with the shutter open for this part of it.
    // Nothing while the view isn't where the project puts it.
    std::optional<Sweep> sweepNow(double shutter) const;

    const ProjectState& state() const { return m_state; }
    const Section& here() const { return at(m_state); }  // what every setting below reads and changes
    QString shape() const { return m_state.output.shape; }
    void setShape(const QString& shape);
    double aspect() const { return shapeAspect(m_state.output.shape); }
    int lines() const { return m_state.output.lines; }
    double fps() const { return m_state.output.fps; }
    Q_INVOKABLE void setOutput(const QString& shape, int lines, double fps);  // as one change
    double trimStart() const { return here().trimStart; }
    void setTrimStart(double seconds);
    double trimEnd() const;
    void setTrimEnd(double seconds);
    bool trimmed() const { return !isEmpty(here()) && (here().trimStart > 0 || here().trimEnd >= 0); }
    QVariantList keyTimes() const { return kept(m_lists.keyTimes); }
    int keyCount() const { return int(here().track.keys.size()); }
    int currentKey() const;
    int moveKey() const;
    int ease() const;
    void setEase(int ease);
    QVariantList moves() const { return kept(m_lists.moves); }
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    bool canSave() const { return m_begun || (!m_state.media.empty() && (m_player->loaded() || mediaCount() > 1)); }
    bool dirty() const;
    bool hasFile() const { return !m_file.isEmpty(); }
    QString name() const;
    QString file() const { return m_file; }
    QString clip() const { return here().clip; }
    bool begun() const { return m_begun; }

    double now() const;
    double length() const;
    // Between a time of the clip at the playhead and its place on the timeline.
    Q_INVOKABLE double onTimeline(double clipTime) const;
    Q_INVOKABLE double inClip(double seconds) const;
    double speed() const { return previewing() ? 1 : here().speed.start; }
    double speedAtEnd() const { return previewing() ? 1 : here().speed.end; }
    double onTimelineOf(int section, double clipTime) const;  // the same for any section; -1 is a clip on its own
    double endOfSection(int section) const { return endOf(m_state.sections[size_t(section)]); }  // clip time
    Q_INVOKABLE void setSpeed(double start, double end);
    // Changes the trim and the keyframes of any sections, as one change. It may not add, remove or reorder them. True when something changed.
    bool changeSections(const std::function<void(std::vector<Section>&)>& change);
    Pace pace() const { return previewing() ? Pace() : paceOf(here()); }
    QVariantList media() const { return kept(m_lists.media); }
    QVariantList sections() const { return kept(m_lists.sections); }
    int mediaCount() const { return int(m_state.media.size()); }
    int photoCount() const;
    int sectionCount() const { return int(m_state.sections.size()); }
    bool previewing() const { return m_place.media && !m_state.media.empty(); }
    bool inSpace() const { return !previewing() && isEmpty(here()); }
    int clipCount() const { return int(std::count_if(m_state.sections.begin(), m_state.sections.end(), [](const Section& s) { return !isEmpty(s); })); }
    int sectionIndex() const { return m_place.media || m_state.sections.empty() ? -1 : m_place.index; }
    double timelineLength() const;
    int mainCount() const { return e360::mainCount(m_state.sections); }
    const std::vector<Showing>& shots() const;
    int shot() const { return m_shot; }  // which of them is on screen, or -1 for something that isn't one
    bool covered() const { return !previewing() && !m_state.sections.empty() && m_shot < 0; }

    // Tracks, by their id. `kind` is a TrackKind. What is on a locked track stays as it is: see editAll.
    QVariantList tracks() const { return kept(m_lists.tracks); }
    Q_INVOKABLE int addTrack(int kind);
    Q_INVOKABLE void removeTrack(int id);  // with everything on it
    Q_INVOKABLE void moveTrack(int id, int to);  // `to` counts places after the move; those for sound stay below the others
    Q_INVOKABLE void setTrackHidden(int id, bool on);
    Q_INVOKABLE void setTrackLocked(int id, bool on);
    Q_INVOKABLE QString trackName(int id) const;
    // Whether a clip, a title or a sound may go there.
    Q_INVOKABLE bool trackTakes(int id, const QString& clip) const;
    bool canSplit() const;

    // Goes to a moment of the timeline, or of the clip being looked at.
    Q_INVOKABLE void goTo(double seconds, bool scrubbing = false);
    Q_INVOKABLE void step(int frames);
    // Goes to a section at this moment of the timeline, and shows it even where a higher track covers it.
    Q_INVOKABLE void goToSection(int section, double seconds);

    // Adds clips and sound files to choose from. The first clip is shown if there was nothing before.
    Q_INVOKABLE void importClips(const QList<QUrl>& files);
    Q_INVOKABLE void lookAt(int media);        // shows one clip on its own, to choose a part of it
    Q_INVOKABLE void backToTimeline(int section = -1);  // to where the playhead was, or to the start of a section
    // The part between its trim marks: a clip at the end of the main track, a photo over the video at the playhead. A whole one shows
    // there if it is the first.
    Q_INVOKABLE void addToTimeline(int media);
    // Gives every photo of the project the view of the one being looked at, or its colours and effects, or both.
    Q_INVOKABLE void photosLikeThis(bool view, bool look);
    // The same for many, as one change. A clip that is still on the timeline whole, just as it was opened, makes room for them.
    // Returns which section the first of them is.
    int addParts(const std::vector<ClipPart>& parts);
    std::optional<Section> sectionFor(const ClipPart& part) const;  // what that makes of one, or nothing when it can't be used
    // Sets the trim marks of the clip being looked at, and goes there. A 360 clip without keyframes also turns to `view`.
    void markPart(int media, double start, double end, const std::optional<CameraPose>& view = {});
    Q_INVOKABLE void removeMedia(int media);    // only when it isn't used
    Q_INVOKABLE void moveSection(int from, int to);  // `to` counts places after the move
    // Dragging. With the mouse at `pointer` and the clip's start at `start`, both in seconds of the timeline: on another clip it goes
    // before or after that one and the rest makes room; in empty space or past the end it goes right there. What is closer to a
    // neighbour than `snap` seconds joins it. That is on the main track. On another one it goes right there, or to the nearest free place.
    Q_INVOKABLE void dropSection(int section, double pointer, double start, double snap, int track = kMainTrack);
    Q_INVOKABLE int dropMedia(int media, double pointer, double start, double snap, int track = kMainTrack);  // returns which section it is now, or -1
    Q_INVOKABLE void dropMusic(const QUrl& file, double seconds, int track = 0);  // 0 for the first that can take it
    // Where it would land: at and length (seconds of the timeline as it is), between (two clips, so the rest makes room), stays (nothing
    // would change). Empty when it can't be dropped.
    Q_INVOKABLE QVariantMap dropSpot(int section, int media, double pointer, double start, double snap, int track = kMainTrack) const;
    Q_INVOKABLE void removeSection(int index);
    Q_INVOKABLE void split();  // in two at the playhead

    // For export: every section in order. Ready once all their lengths and motion are known.
    bool timelineReady() const;
    QString unreadableClip() const;  // the name of the first on the timeline that can't be opened, or empty
    std::vector<SectionJob> jobs() const;  // of the shots
    SectionJob shotJob(int shot) const;
    SectionJob job(int section) const;
    SectionJob jobOf(const Section& section, std::shared_ptr<const Stabilizer> stabilizer) const;  // the same for one that isn't on the timeline
    double mainFps() const;  // the rate most of the timeline has
    double outputFps() const { return fps() > 0 ? fps() : mainFps(); }

    // How one section takes over from the one before, or from black or white at the very start. `kind` is a Blend.
    Q_INVOKABLE void setEntrance(int section, int kind, double seconds);
    Q_INVOKABLE void setAllEntrances(int kind, double seconds);  // at every cut
    // For small pictures of a Blend, `p` of the way from the old picture (0) to the new one (1): how both lie, as in Mix.
    Q_INVOKABLE static QVariantMap mixShown(int kind, double p);
    double fadeOut() const { return m_state.fadeOut; }
    void setFadeOut(double seconds);
    double fadeHalf() const { return joint(sectionCount()).half; }
    std::vector<Title> titlesShown() const;  // all of them, with the times when a higher track covers them
    QVariantList titles() const { return kept(m_lists.titles); }
    int title() const { return m_title; }
    void selectTitle(int index);
    Q_INVOKABLE void addTitle();  // at the playhead
    Q_INVOKABLE void removeTitle(int index);
    Q_INVOKABLE void setTitle(int index, const QVariantMap& values);  // only the ones that are named
    QVariantList musics() const { return kept(m_lists.musics); }
    int music() const { return m_music; }
    void selectMusic(int index);
    // Both choose what they add, and go back to the timeline, so that it shows.
    Q_INVOKABLE void addMusic(const QList<QUrl>& files);
    void addSound(const Music& sound);  // as it is given
    QVariantList sounds() const { return kept(m_lists.sounds); }
    Q_INVOKABLE void removeSound(const QString& file);  // only when it isn't used
    Q_INVOKABLE void showSound(const QString& file);    // where it is first heard on the timeline, and its settings
    Q_INVOKABLE void removeMusic(int index);
    Q_INVOKABLE bool canCutMusic(int index, double seconds) const;
    Q_INVOKABLE void cutMusic(int index, double seconds);  // in two, at a moment of the timeline
    // The sound of a section on a row of its own, as Music with a link, and back into the picture it came from.
    Q_INVOKABLE bool canSplitSound(int section) const;
    Q_INVOKABLE void splitSound(int section);
    Q_INVOKABLE void joinSound(int link);
    // One thing on the timeline: `what` is "section", "title" or "music" (also the sound of a clip), `seconds` count along the timeline.
    Q_INVOKABLE bool canCutAt(const QString& what, int index, double seconds) const;
    Q_INVOKABLE void cutAt(const QString& what, int index, double seconds);  // in two
    Q_INVOKABLE bool copy(const QString& what, int index);  // kept until the program ends, also for another project
    Q_INVOKABLE void cut(const QString& what, int index);
    bool canPaste() const;
    Q_INVOKABLE void paste();  // at the playhead. A section goes before or after the one there
    Q_INVOKABLE double lengthOfThing(const QString& what, int index) const;
    Q_INVOKABLE double longest(const QString& what, int index) const;  // that its end can be moved to
    // By moving its end, or for a section by playing the same part at another speed.
    Q_INVOKABLE void setLength(const QString& what, int index, double seconds, bool bySpeed = false);
    Q_INVOKABLE void setLabel(const QString& what, int index, const QString& label);  // a name from Theme.labels, or empty
    Q_INVOKABLE QString fileOf(const QString& what, int index) const;
    // Takes a clip or sound out of the media base, with everything on the timeline that was made from it.
    Q_INVOKABLE int usesOf(const QString& file) const;
    Q_INVOKABLE bool canRemoveFromBase(const QString& file) const;
    Q_INVOKABLE void removeFromBase(const QString& file);
    static int soundLink(const Section& s) { return s.settings.value("soundLink", 0).toInt(); }
    static void forgetSplitSounds(ProjectState& state);  // all of it goes back
    Q_INVOKABLE void setMusic(int index, const QVariantMap& values);  // only the ones that are named
    QVariantList chapters() const { return kept(m_lists.chapters); }
    Q_INVOKABLE int addChapter();  // at the playhead. Returns its number, or that of one that is there already
    Q_INVOKABLE void removeChapter(int index);
    Q_INVOKABLE void clearChapters();
    Q_INVOKABLE void setChapter(int index, const QVariantMap& values);  // only the ones that are named; never past its neighbours
    // Changes what is written beside the finished video. See edit() for `name`.
    void editPublish(const QString& name, const std::function<void(Publish&)>& change) { editAll(name.isEmpty() ? name : "publish " + name, [&](ProjectState& s) { change(s.publish); }); }
    // All of it at once, as one change to undo. The chapters may come in any order.
    void setPublish(const Publish& details, std::vector<Chapter> chapters);
    QVariantMap captions() const;
    Q_INVOKABLE void setCaptions(const QVariantMap& values);  // only the ones that are named
    // Takes a stretch of the timeline out of the video and closes the gap, as one change. Titles on what stays keep their
    // picture. False when nothing would be left.
    bool cutOut(double from, double to);
    // Puts these on the timeline in place of all sections there are, as one change, and goes to the start. `rest` changes
    // whatever goes with it; startOfSection and onTimelineOf already count with the new ones then. Titles don't move by themselves.
    // False while a clip is opening.
    bool replaceTimeline(std::vector<Section> sections, const std::function<void(ProjectState&)>& rest);
    // How loud the file is, 0 to 1, in `count` steps between two of its moments.
    Q_INVOKABLE QVariantList musicPeaks(int index, double from, double to, int count) const;
    std::shared_ptr<const SoundFile> soundOf(int music) const;  // null until it has been read
    std::vector<MusicPiece> musicPieces() const;  // what can be heard of it
    SoundBed soundBed() const;  // all of it, for playing and export; empty when there is none
    QStringList unreadableMusic() const;
    double volumeOf(const Section& s) const;
    static SoundCleaning cleaningOf(const Section& s);
    Q_INVOKABLE void soundEverywhere();  // gives every section the volume and the cleaning up of this one
    // The picture for the finished video. Changes with the same name in quick succession undo together.
    void setThumbnail(const QString& name, const Thumbnail& thumbnail) { editAll("thumbnail " + name, [&](ProjectState& s) { s.thumbnail = thumbnail; }); }
    double startOfSection(int section) const { return startOf(section); }  // on the timeline
    double lengthOfSection(int section) const { return lengthOf(m_state.sections[size_t(section)]); }
    // How a section takes over from what shows before it, as far as both are long enough. One past the last is the end of the video.
    Joint joint(int section) const;
    // How the picture at the playhead is mixed, and with which shot's (-1 for none).
    Mix mixNow(int& neighbour) const;

    // What a project starts with when a clip is opened, and how clips new to a project are steadied.
    void setFresh(const Output& output, const StabilizeSettings& stabilize) { m_fresh = {output, stabilize}; }
    void setFolder(const QString& folder) { m_folder = folder; }  // where new projects are saved
    Q_INVOKABLE void create(const QString& shape, int lines, double fps);  // an empty project, waiting for clips
    // Opens a project or clips. Clips start a new project, or fill an empty one; they wait in the media base until
    // someone puts them on the timeline.
    Q_INVOKABLE void open(const QUrl& file) { openAll({file}); }
    Q_INVOKABLE void openAll(const QList<QUrl>& files) { openThese(files, false); }
    void openAsVideo(const QUrl& clip) { openThese({clip}, true); }  // a new project with this clip on its timeline, for runs without a person and for tests
    // Answers clipMissing with the footage's new place.
    Q_INVOKABLE void locateClip(const QUrl& file);
    Q_INVOKABLE void openWithout();  // or opens without the footage that is gone, which stays in its place and can be found later
    Q_INVOKABLE void findClip(const QString& clip, const QUrl& file);  // in the open project; others in the same folder come along
    // Someone else has written the project's file since it was opened or saved here: another window, or another computer.
    Q_INVOKABLE bool changedElsewhere() const;
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QUrl& file);
    Q_INVOKABLE QUrl suggestedFile() const;
    // For Recovery. A copy doesn't count as saving. Recovering opens one as unsaved work on `original`, which may be empty.
    bool saveCopy(const QString& file) const;
    void recover(const QString& copy, const QString& original);  // ends in recovered(), failed() or clipMissing()

    Q_INVOKABLE void togglePlay();  // stays inside the trim
    // Marking a new part of a clip lets go of the other end when it is on the wrong side.
    Q_INVOKABLE void trimStartHere();
    Q_INVOKABLE void trimEndHere();
    Q_INVOKABLE void clearTrim();

    Q_INVOKABLE void addKeyframe();
    Q_INVOKABLE void removeKeyframe(int index);
    Q_INVOKABLE void clearKeyframes();  // the view stays as it is at the playhead
    Q_INVOKABLE void moveKeyframe(int index, double seconds);  // never past its neighbours
    // How the view travels from keyframe `index` to the next. `ease` is an Ease; with Ease::Curve goes a MoveCurve.
    Q_INVOKABLE void setMove(int index, int ease, const QVariantList& curve = {});
    Q_INVOKABLE void setAllMoves(int from);  // makes every move like this one
    void setTrack(CameraTrack track);  // all keyframes at once, in place of a followed subject too
    Q_INVOKABLE void goToKeyframe(int direction);              // -1 the one before, 1 the one after
    Q_INVOKABLE void applyPreset(int preset);                  // a ViewPreset
    // Adds a ReadyMove as keyframes. A roll or turn begins at the playhead; the planets go at the start and the end.
    Q_INVOKABLE void addReadyMove(int move, double seconds, bool otherWay = false);

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    bool following() const { return here().follow.has_value(); }
    double followStart() const { return following() ? here().follow->path->points.front().time : 0; }
    double followEnd() const { return following() ? here().follow->path->end : 0; }
    double followCalm() const { return following() ? here().follow->calm : Follow{}.calm; }
    void setFollowCalm(double calm);
    bool subjectCentred() const { return !following() || (here().follow->pan == 0 && here().follow->tilt == 0); }
    // Follows a new path. Framing and calmness carry over from the one before.
    void setPath(std::shared_ptr<const SubjectPath> path, bool fresh = false);  // `fresh` starts with the usual ones
    // While tracking runs: turns the view to the subject without changing the project. Call endLive when done.
    void showLive(const std::array<double, 3>& bodyDirection);
    void endLive();
    Q_INVOKABLE void centreSubject();
    Q_INVOKABLE void resetView();          // or centres the subject, while following
    Q_INVOKABLE void stopFollowing();      // forgets the path
    Q_INVOKABLE void followToKeyframes();  // the same moves as keyframes, to edit by hand

    // Per-section settings of other features, saved and undone with everything else.
    // Watch `changed` to follow them. Values must be ones JSON can hold.
    Q_INVOKABLE QVariant setting(const QString& name, const QVariant& fallback = {}) const {
        return here().settings.value(name, fallback);
    }
    int settingsVersion() const { return m_settingsVersion; }
    Q_INVOKABLE void clearSettings(const QString& prefix);  // back to their fallbacks, as one change
    Q_INVOKABLE void setSetting(const QString& name, const QVariant& value);
    void setSettings(const QVariantMap& values);  // several in one step
    // Changes the settings of every section and every clip to choose from, as one undoable change. See edit() for `name`.
    Q_INVOKABLE void settingsEverywhere(const QString& prefix);  // gives every section this one's settings that begin so
    void editSettings(const QString& name, const std::function<void(const Section&, QVariantMap&)>& change);
    // Changes the rides and their gauges, as one undoable change. See edit() for `name`.
    void editGps(const QString& name, const std::function<void(Gps&)>& change) { editAll(name, [&](ProjectState& s) { change(s.gps); }); }
    const ClipFacts& facts(const QString& clip) const { return m_library.facts(clip); }

signals:
    void started();  // another project, or a new one: before `changed`
    void changed();
    // Before `changed`, for those of the lists that are different.
    void mediaChanged();
    void sectionsChanged();
    void tracksChanged();
    void refused(const QString& track);  // nothing was changed, because it is locked
    void titlesChanged();
    void musicsChanged();
    void soundsChanged();
    void chaptersChanged();
    void movesChanged();
    void keyTimesChanged();
    void placeChanged();
    void failed(const QString& message);
    void clipMissing(const QString& path);
    void recovered(const QString& copy);
    void fileUsed(const QString& path);  // a project was opened or saved

private:
    // What the window reads as lists. Every look at one item of a list reads the whole property again, so each is made
    // once and then handed out. After a change, only the lists that are different now say so: with a long timeline it
    // takes the window a while to go through one.
    struct KeptList {
        QVariantList (Project::*make)() const;
        void (Project::*different)();
        std::optional<QVariantList> list = {};
    };
    const QVariantList& kept(KeptList& k) const { return k.list ? *k.list : k.list.emplace((this->*k.make)()); }
    void renewLists();
    void openThese(const QList<QUrl>& files, bool asVideo);
    mutable struct {
        KeptList media{&Project::makeMedia, &Project::mediaChanged};
        KeptList sections{&Project::makeSections, &Project::sectionsChanged};
        KeptList tracks{&Project::makeTracks, &Project::tracksChanged};
        KeptList titles{&Project::makeTitles, &Project::titlesChanged};
        KeptList musics{&Project::makeMusics, &Project::musicsChanged};
        KeptList sounds{&Project::makeSounds, &Project::soundsChanged};
        KeptList chapters{&Project::makeChapters, &Project::chaptersChanged};
        KeptList moves{&Project::makeMoves, &Project::movesChanged};
        KeptList keyTimes{&Project::makeKeyTimes, &Project::keyTimesChanged};
    } m_lists;
    QVariantList makeMedia() const;
    QVariantList makeSections() const;
    QVariantList makeTracks() const;
    QVariantList makeTitles() const;
    QVariantList makeMusics() const;
    QVariantList makeSounds() const;
    bool isUsed(const QString& sound) const;  // as music
    void showAdded();  // the last piece of music
    QVariantList makeChapters() const;
    QVariantList makeMoves() const;
    QVariantList makeKeyTimes() const;
    // Where the person is: section or clip number `index`.
    struct Place {
        bool media = false;
        int index = 0;
        bool operator==(const Place&) const = default;
    };
    struct Step {
        ProjectState state;
        Place place;
    };
    double frame() const { return m_player->fps() > 0 ? 1 / m_player->fps() : 1.0 / 30; }
    bool ready() const { return m_player->loaded() && !m_player->loading(); }
    const Section& at(const ProjectState& s) const;
    Section& at(ProjectState& s) const { return const_cast<Section&>(at(std::as_const(s))); }
    double clipLength(const Section& s) const;  // 0 until it is known
    double endOf(const Section& s) const;       // clip time, a real one
    Pace paceOf(const Section& s) const { return s.speed.plain() ? Pace() : Pace(s.trimStart, endOf(s), s.speed); }
    // On the timeline.
    double lengthOf(const Section& s) const { return std::max(0.0, paceOf(s).watched(endOf(s)) - s.trimStart); }
    double startOf(int section) const;
    double musicLength(const Music& m) const;
    Section newSection(int media) const;  // a clip as it goes on the timeline
    // The sections from `first` up to `last` make way for `before` seconds of space, the clip, and `after` seconds of space.
    struct Landing {
        int first = 0, last = 0;
        double before = 0, after = 0;
        double at = 0;
        bool between = false, stays = false;
    };
    Landing landing(int from, double length, double pointer, double start, double snap) const;
    static void land(ProjectState& s, const Landing& l, int from, Section dropped);
    double cutTime(int section, double seconds) const;
    void splitSection(int section, double clipTime);
    void takeOut(int section, const QString& name);
    bool isShared(int link) const;  // by more than one section
    bool arrange(ProjectState& s);
    double fit(int track, double start, double length, int except, bool after = false) const;
    int freeTrack(ProjectState& s, TrackKind kind) const;
    static void append(ProjectState& s, Section section);  // to the main track, before the space at its end
    static QString nameOf(const Track& t);
    QString lockedChange(const ProjectState& before) const;
    void findShot(double clipTime);
    void keepEnds(const ProjectState& before);
    bool settle();
    void makeShots() const;
    Section shown() const { return m_shot >= 0 && m_shot < int(shots().size()) && !previewing() ? shots()[size_t(m_shot)].section : here(); }
    std::vector<int> titleRows() const;
    SoundSpan musicReach(const Music& m) const;  // what `from` and its end can be
    std::vector<int> soundLanes() const;
    double lastFrameOf(const Section& s) const;  // the time of the last frame shown
    void keepFacts();
    void goThere(Place place, int shot, double clipTime, bool scrubbing = false);
    void arrive(double clipTime, bool scrubbing = false);
    void goToTimeline(double seconds, bool scrubbing, bool anew = false);
    void setCourse();
    void carryAlong(const ProjectState& before);
    Player::Part part(int shot) const;
    // Those worked out from the sections, and the sound of what is covered, which is heard all the same.
    mutable std::optional<std::vector<Showing>> m_shots;
    mutable std::vector<Music> m_under;
    int m_shot = -1;
    bool m_evenLocked = false;
    void clampToTrim();
    // Makes one undoable change. Changes with the same name in quick succession undo together. One that would change something on a
    // locked track is not made at all; `refused` says so.
    template <class F> bool edit(const QString& name, F&& change);         // to the place the person is
    bool editAll(const QString& name, const std::function<void(ProjectState&)>& change);  // to anything
    void start(ProjectState state, const QString& file);
    ProjectState withPlace() const;  // the state, marked with where the person is now
    void openMissing();
    using Stamp = std::pair<QDateTime, qint64>;  // when a file was written, and how long it is
    static Stamp stampOf(const QString& file);
    void openUnsaved(ProjectState state, const QString& file, const ProjectState& asSaved);
    void restore(std::vector<Step>& from, std::vector<Step>& to);
    void showCamera();
    void viewMoved();
    void onPosition();
    void onClip();
    void onCrossed();
    // The camera while following, made when first needed after a change. Null when not following.
    std::shared_ptr<const FollowCamera> followCamera() const;
    CameraPose poseAt(double time, int key) const;
    void takePlayerSettings();  // lens order and stabilisation, which the person changes on the player
    void stateChanged();

    Player* m_player;
    Library m_library;
    QPointer<SphereView> m_view;
    ProjectState m_state, m_saved;
    Place m_place;
    SoundLibrary m_sounds;
    int m_title = -1, m_music = -1;
    struct Copied {
        std::optional<Section> section;
        double length = 0;  // of the section, on the timeline
        std::vector<Music> sounds;  // split from the section, counted from its start, or one piece on its own
        std::optional<Title> title;
    } m_copied;
    double m_back = 0;  // where on the timeline the playhead was before looking at a clip
    std::vector<Step> m_undo, m_redo;
    QString m_file, m_missingFile, m_missingCopy, m_missingClip, m_lastEdit;
    Stamp m_stamp;  // of m_file, as it was when last read or written here
    std::optional<ProjectState> m_missing;  // loaded, but waiting for its footage to be found
    ProjectState m_missingAsSaved;
    QElapsedTimer m_sinceEdit;
    // What the following camera was made from, to know when it is out of date.
    mutable struct {
        std::shared_ptr<const Stabilizer> stabilizer;
        StabilizeSettings settings;
        std::shared_ptr<const SubjectPath> path;
        std::shared_ptr<const SubjectTrail> trail;
        Follow follow;
        CameraTrack track;
        std::shared_ptr<const FollowCamera> camera;
    } m_made;
    std::optional<std::pair<Output, StabilizeSettings>> m_fresh;  // see setFresh
    QString m_folder;
    bool m_begun = false;
    bool m_live = false;  // tracking is running and turns the view
    int m_settingsVersion = 0;
    bool m_applying = false;   // we are moving the view or player ourselves
};

}  // namespace e360
