#include "project/Project.h"

#include "media/PhotoFile.h"
#include "project/ReadyMove.h"

#include <QDir>
#include <QFileInfo>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <map>

namespace e360 {

constexpr qint64 kSameEditMs = 1000;
constexpr size_t kUndoSteps = 500;
constexpr double kPhotoOnTimeline = 5;  // seconds, until the person drags its end

static bool isPhoto(const QString& clip) { return isPhotoFile(std::filesystem::path(clip.toStdU16String())); }

Project::Project(Player* player, QObject* parent) : QObject(parent), m_player(player) {
    connect(this, &Project::changed, this, &Project::renewLists);  // before anyone else hears of it
    const auto watchView = [this] {
        if (m_view) m_view->disconnect(this);
        m_view = m_player->view();
        if (m_view) connect(m_view, &SphereView::poseChanged, this, &Project::viewMoved);
    };
    connect(player, &Player::viewChanged, this, watchView);
    connect(player, &Player::positionChanged, this, &Project::onPosition);
    connect(player, &Player::clipChanged, this, &Project::onClip);
    connect(player, &Player::crossed, this, &Project::onCrossed);
    connect(&m_library, &Library::changed, this, [this] {
        const QScopedValueRollback guard(m_applying, true);
        m_shots.reset();
        if (!settle()) setCourse();  // lengths decide how much room there is for a change between two sections
        stateChanged();
    });
    connect(&m_sounds, &SoundLibrary::changed, this, &Project::stateChanged);
    connect(player, &Player::stabilizeChanged, this, [this] {
        takePlayerSettings();
        if (following()) showCamera();  // the motion data has arrived, or the view it is relative to has changed
    });
    watchView();
}

CameraFunction Project::camera() const {
    if (auto follow = followCamera()) return [follow](double seconds) { return follow->at(seconds); };
    return [track = here().track](double seconds) { return track.at(seconds); };
}

bool Project::editAll(const QString& name, const std::function<void(ProjectState&)>& change) {
    Step before{m_state, m_place};
    change(m_state);
    m_shots.reset();
    keepEnds(before.state);
    bool elsewhere = arrange(m_state);
    listSounds(m_state);
    if (m_state == before.state) {
        m_place = before.place;
        return false;
    }
    carryAlong(before.state);
    elsewhere = arrange(m_state) || elsewhere;
    m_shots.reset();
    if (const QString locked = m_evenLocked ? QString() : lockedChange(before.state); !locked.isEmpty()) {
        m_state = std::move(before.state);
        m_place = before.place;
        m_shots.reset();
        emit refused(locked);
        return false;
    }
    const bool same = !name.isEmpty() && name == m_lastEdit && m_sinceEdit.elapsed() < kSameEditMs;
    if (!same || m_undo.empty()) m_undo.push_back(std::move(before));
    if (m_undo.size() > kUndoSteps) m_undo.erase(m_undo.begin());
    m_redo.clear();
    m_lastEdit = name;
    m_sinceEdit.start();
    if (elsewhere) m_place.media || m_state.sections.empty() ? arrive(here().trimStart) : goToTimeline(startOf(m_place.index), false, true);
    else if (!settle()) setCourse();
    stateChanged();
    return true;
}

template <class F> bool Project::edit(const QString& name, F&& change) {
    if (!ready()) return false;
    if (editAll(name, [&](ProjectState& s) { change(at(s)); })) return true;
    if (const Track* t = trackOf(m_state.tracks, here().onTrack); t && t->locked && !previewing()) {
        // The view and the player have already changed.
        const QScopedValueRollback guard(m_applying, true);
        m_player->setStabilizeSettings(here().stabilize);
        m_player->setLensSwapped(here().lensSwapped);
        showCamera();
    }
    return false;
}

void Project::stateChanged() {
    if (m_title >= int(m_state.titles.size())) m_title = -1;
    if (m_music >= int(m_state.music.size())) m_music = -1;
    keepFacts();
    ++m_settingsVersion;
    emit changed();
    emit placeChanged();
}

void Project::renewLists() {
    auto& l = m_lists;
    KeptList* const all[] = {&l.media, &l.sections, &l.tracks, &l.titles, &l.musics, &l.sounds, &l.chapters, &l.moves, &l.keyTimes};
    // All are renewed before anyone hears of one, because they are read together.
    std::vector<KeptList*> different;
    for (KeptList* k : all) {
        if (!k->list) continue;  // nobody has asked
        QVariantList now = (this->*k->make)();
        if (now == *k->list) continue;
        k->list = std::move(now);
        different.push_back(k);
    }
    for (KeptList* k : different) emit (this->*k->different)();
}

void Project::restore(std::vector<Step>& from, std::vector<Step>& to) {
    if (from.empty() || m_player->loading()) return;
    const Place was = m_place;
    to.push_back({std::move(m_state), m_place});
    m_state = std::move(from.back().state);
    m_place = from.back().place;
    from.pop_back();
    m_lastEdit.clear();
    m_shots.reset();
    if (m_state.media.empty()) return stateChanged();  // nothing to show yet
    const double now = m_player->position();
    findShot(now);
    const Section s = shown();
    const bool shown = m_player->title() == QFileInfo(s.clip).fileName() && m_player->loaded() && m_player->lensSwapped() == s.lensSwapped;
    if (was == m_place && shown && (m_place.media || (now > s.trimStart - 0.5 * frame() && now < endOf(s) - 0.5 * frame()))) {
        // The change happened right here, so there is nowhere to go.
        const QScopedValueRollback guard(m_applying, true);
        m_player->setStabilizeSettings(s.stabilize);
        setCourse();
    } else if (!m_place.media && m_shot < 0 && !m_state.sections.empty()) {
        goToTimeline(this->now(), false, true);  // it is covered now
    } else {
        arrive(shown && now >= s.trimStart && now < endOf(s) ? now : s.trimStart);
    }
    showCamera();
    stateChanged();
}

void Project::undo() { restore(m_undo, m_redo); }
void Project::redo() { restore(m_redo, m_undo); }

bool Project::dirty() const {
    if (hasFile()) return m_state != m_saved;
    // Looking around a clip that was never made into a project is not work worth asking about.
    ProjectState s = m_state;
    for (const auto& [mine, saved] : {std::pair{&s.media, &m_saved.media}, {&s.sections, &m_saved.sections}})
        for (size_t i = 0; i < std::min(mine->size(), saved->size()); ++i) (*mine)[i].track.still = (*saved)[i].track.still;
    return s != m_saved;
}

QString Project::name() const { return QFileInfo(m_file).completeBaseName(); }

// ---- Opening and saving

static bool inside(const Section& s, double time) { return time >= s.trimStart && (s.trimEnd < 0 || time < s.trimEnd); }
static bool isProject(const QString& file) { return QFileInfo(file).suffix().compare("360project", Qt::CaseInsensitive) == 0; }

static std::vector<QString> clipsIn(const QList<QUrl>& files) {
    std::vector<QString> out;
    for (const QUrl& f : files)
        if (const QString file = f.toLocalFile(); !file.isEmpty() && !isProject(file) && std::find(out.begin(), out.end(), file) == out.end())
            out.push_back(file);
    return out;
}

void Project::openThese(const QList<QUrl>& files, bool asVideo) {
    const auto project = std::find_if(files.begin(), files.end(), [](const QUrl& f) { return isProject(f.toLocalFile()); });
    if (project == files.end()) {
        const bool filling = m_begun && m_state.media.empty();
        ProjectState fresh;
        if (m_fresh) fresh.output = m_fresh->first;
        if (filling) fresh.output = m_state.output;
        std::vector<QString> clips = clipsIn(files);
        const bool alone = asVideo && clips.size() == 1;
        if (filling) fresh.sounds = m_state.sounds;
        std::erase_if(clips, [&](const QString& file) {
            if (!isSoundFile(file)) return false;
            if (!fresh.sounds.contains(file)) fresh.sounds << file;
            return true;
        });
        for (const QString& clip : clips) {
            Section s;
            s.clip = clip;
            if (m_fresh) s.stabilize = m_fresh->second;
            fresh.media.push_back(s);
            if (!m_fresh) s.stabilize = m_player->stabilizeSettings();  // carries over to the next clip
            if (alone) fresh.sections.push_back(s);
        }
        if (fresh.media.empty() && fresh.sounds.isEmpty()) return;
        const bool waiting = filling || fresh.media.empty();  // sound alone is a project that waits for clips
        const ProjectState empty = filling ? m_saved : ProjectState();
        start(std::move(fresh), filling ? m_file : QString());
        if (waiting) {
            m_begun = true;
            m_saved = empty;
            stateChanged();
        }
        return;
    }
    const QString file = project->toLocalFile();
    QString error;
    auto loaded = loadProject(file, error);
    if (!loaded) {
        emit failed(error);
        return;
    }
    if (m_missingClip = missingClip(*loaded); !m_missingClip.isEmpty()) {
        m_missing = std::move(loaded);
        m_missingAsSaved = *m_missing;
        m_missingFile = file;
        m_missingCopy.clear();
        emit clipMissing(m_missingClip);
        return;
    }
    start(std::move(*loaded), file);
}

void Project::locateClip(const QUrl& file) {
    if (!m_missing) return;
    moveClip(*m_missing, m_missingClip, file.toLocalFile());
    if (m_missingClip = missingClip(*m_missing); !m_missingClip.isEmpty()) {
        emit clipMissing(m_missingClip);
        return;
    }
    openMissing();
}

void Project::openWithout() {
    if (m_missing) openMissing();
}

void Project::openMissing() {
    const QString copy = m_missingCopy;
    openUnsaved(ProjectState(*m_missing), m_missingFile, ProjectState(m_missingAsSaved));  // a new place still has to be saved
    if (!copy.isEmpty()) emit recovered(copy);
}

void Project::findClip(const QString& clip, const QUrl& file) {
    if (m_player->loading() || !QFileInfo::exists(file.toLocalFile())) return;
    const QScopedValueRollback even(m_evenLocked, true);
    // It may be where it was, on a disk that is back.
    for (const Section& m : m_state.media)
        if (!m_library.facts(m.clip).error.isEmpty()) m_library.forget(m.clip);
    editAll({}, [&](ProjectState& s) {
        moveClip(s, clip, file.toLocalFile());
        // Two that turned out to be one leave a shorter list.
        if (m_place.media) m_place.index = std::clamp(m_place.index, 0, int(s.media.size()) - 1);
    });
    if (!m_player->loaded()) arrive(here().trimStart);
    stateChanged();
}

void Project::openUnsaved(ProjectState state, const QString& file, const ProjectState& asSaved) {
    start(std::move(state), file);
    m_begun = true;
    m_saved = asSaved;
    stateChanged();
}

void Project::recover(const QString& copy, const QString& original) {
    QString error;
    auto loaded = loadProject(copy, error);
    if (!loaded) {
        emit failed(error);
        return;
    }
    // Undoing back to what the person's own file holds should count as saved, if it can still be read.
    auto asSaved = original.isEmpty() ? std::nullopt : loadProject(original, error);
    if (!asSaved) asSaved = ProjectState();
    if (m_missingClip = missingClip(*loaded); !m_missingClip.isEmpty()) {
        m_missing = std::move(loaded);
        m_missingAsSaved = *asSaved;
        m_missingFile = original;
        m_missingCopy = copy;
        emit clipMissing(m_missingClip);
        return;
    }
    openUnsaved(std::move(*loaded), original, *asSaved);
    emit recovered(copy);
}

ProjectState Project::withPlace() const {
    ProjectState s = m_state;
    if (!s.media.empty()) s.place = {m_place.media, m_place.index, m_player->position()};
    return s;
}

bool Project::saveCopy(const QString& file) const {
    QString error;
    return saveProject(file, withPlace(), error);
}

void Project::create(const QString& shape, int lines, double fps) {
    ProjectState s;
    if (const Output o{shape, lines, fps}; usable(o)) s.output = o;
    start(std::move(s), {});
    m_begun = true;
    emit changed();
}

void Project::start(ProjectState state, const QString& file) {
    m_state = std::move(state);
    m_missing.reset();
    m_saved = m_state;
    m_shots.reset();
    for (Section& s : m_state.sections) s.id = SectionId::fresh();
    m_place = {m_state.sections.empty(), 0};
    const Bookmark& mark = m_state.place;
    const auto& list = mark.media ? m_state.media : m_state.sections;
    const bool marked = mark.time >= 0 && mark.index < int(list.size());
    if (marked) m_place = {mark.media, mark.index};
    // Begins where there is something to see, when some of the footage is gone.
    const auto there = [](const Section& s) { return isEmpty(s) || QFileInfo::exists(s.clip); };
    if (const auto& own = m_place.media ? m_state.media : m_state.sections; !own.empty() && !there(own[size_t(m_place.index)]))
        if (const auto first = std::find_if(own.begin(), own.end(), there); first != own.end()) m_place.index = int(first - own.begin());
    m_begun = !file.isEmpty();
    m_title = m_music = -1;
    m_back = 0;
    m_file = file;
    m_stamp = stampOf(file);
    m_undo.clear();
    m_redo.clear();
    m_lastEdit.clear();
    {
        const QScopedValueRollback guard(m_applying, true);
        const Section& s = here();
        const double at = marked && m_place.index == mark.index && inside(s, mark.time) ? mark.time : s.trimStart;
        findShot(at);
        if (s.clip.isEmpty()) {
            m_player->close();
        } else {
            m_player->open(QUrl::fromLocalFile(s.clip), s.lensSwapped, at);
            m_player->setStabilizeSettings(s.stabilize);
            setCourse();
        }
    }
    emit started();
    stateChanged();
    if (hasFile()) emit fileUsed(m_file);
}

Project::Stamp Project::stampOf(const QString& file) {
    const QFileInfo f(file);
    return {f.lastModified(), f.size()};
}

bool Project::changedElsewhere() const { return hasFile() && QFileInfo::exists(m_file) && stampOf(m_file) != m_stamp; }

bool Project::save() { return hasFile() && saveAs(QUrl::fromLocalFile(m_file)); }

bool Project::saveAs(const QUrl& url) {
    QString file = url.toLocalFile(), error;
    if (QFileInfo(file).suffix().compare("360project", Qt::CaseInsensitive) != 0) file += ".360project";
    m_state = withPlace();
    if (!saveProject(file, m_state, error)) {
        emit failed(error);
        return false;
    }
    m_file = file;
    m_stamp = stampOf(file);
    m_begun = true;
    m_saved = m_state;
    m_lastEdit.clear();
    emit changed();
    emit fileUsed(m_file);
    return true;
}

QUrl Project::suggestedFile() const {
    if (hasFile()) return QUrl::fromLocalFile(m_file);
    const auto first = std::find_if_not(m_state.sections.begin(), m_state.sections.end(), isEmpty);
    const QString clip = first == m_state.sections.end() ? here().clip : first->clip;
    return QUrl::fromLocalFile((m_folder.isEmpty() || !QDir(m_folder).exists() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : m_folder) + '/' +
                               (clip.isEmpty() ? tr("New project") : QFileInfo(clip).completeBaseName()) + ".360project");
}

// ---- The timeline

const Section& Project::at(const ProjectState& s) const {
    static const Section none;
    const auto& list = m_place.media || s.sections.empty() ? s.media : s.sections;
    return list.empty() ? none : list[size_t(std::clamp(m_place.index, 0, int(list.size()) - 1))];
}

double Project::clipLength(const Section& s) const {
    if (const ClipFacts& f = m_library.facts(s.clip); f.known) return f.duration;
    return &s == &here() && ready() ? m_player->duration() : 0;
}

double Project::endOf(const Section& s) const {
    const double end = clipLength(s);
    return s.trimEnd < 0 ? end : end > 0 ? std::min(s.trimEnd, end) : s.trimEnd;
}

double Project::startOf(int section) const {
    if (section >= sectionCount()) return timelineLength();
    if (const Section& s = m_state.sections[size_t(std::max(0, section))]; s.onTrack != kMainTrack) return s.at;
    double t = 0;
    for (int i = 0; i < section; ++i) t += lengthOf(m_state.sections[size_t(i)]);
    return t;
}

double Project::lastFrameOf(const Section& s) const {
    const ClipFacts& f = m_library.facts(s.clip);
    return std::max(s.trimStart, endOf(s) - (f.fps > 0 ? 1 / f.fps : frame()));
}

double Project::now() const {
    if (previewing() || m_state.sections.empty()) return m_player->position();
    return startOf(m_place.index) + std::clamp(paceOf(here()).watched(m_player->position()) - here().trimStart, 0.0, lengthOf(here()));
}

double Project::length() const { return previewing() || m_state.sections.empty() ? m_player->duration() : timelineLength(); }

// Finds out about clips as they are added, and reads the motion of those on the timeline before it is needed.
void Project::keepFacts() {
    QStringList clips;
    for (const Section& m : m_state.media) clips << m.clip;
    m_library.keep(clips);
    std::vector<SoundLibrary::Wanted> sounds;
    for (const Music& m : m_state.music) {
        const Pace pace = m.pace();
        if (m.link) sounds.push_back({m, SoundSpan{std::max(0.0, pace.clip(m.from)), std::max(0.0, pace.clip(m.from + m.seconds))}});
        else sounds.push_back({m});
    }
    shots();
    for (const Music& m : m_under) {
        const Pace pace = m.pace();
        sounds.push_back({m, SoundSpan{std::max(0.0, pace.clip(m.from)), std::max(0.0, pace.clip(m.from + m.seconds))}});
    }
    m_sounds.keep(sounds, m_state.sounds);
    const QScopedValueRollback guard(m_applying, true);
    for (const Section& s : m_state.sections)
        if (const auto camera = m_library.facts(s.clip).camera)
            m_player->readMotion(std::filesystem::path(s.clip.toStdU16String()), *camera);
}

Player::Part Project::part(int i) const {
    const Showing& x = shots()[size_t(i)];
    const Section& s = x.section;
    Player::Part p{s.clip, s.lensSwapped, s.trimStart, s.trimEnd, x.in, x.out, x.start, volumeOf(s), s.speed, cleaningOf(s)};
    if (p.out.half > 0 || !s.speed.plain()) p.to = x.end;
    return p;
}

double Project::onTimeline(double t) const {
    return previewing() || m_state.sections.empty() ? t : startOf(m_place.index) + paceOf(here()).watched(t) - here().trimStart;
}

double Project::onTimelineOf(int section, double t) const {
    if (section < 0) return t;
    const Section& s = m_state.sections[size_t(section)];
    return startOf(section) + paceOf(s).watched(t) - s.trimStart;
}

double Project::inClip(double t) const {
    return previewing() || m_state.sections.empty() ? t : paceOf(here()).clip(t - startOf(m_place.index) + here().trimStart);
}

bool Project::changeSections(const std::function<void(std::vector<Section>&)>& change) {
    if (previewing() || !editAll({}, [&](ProjectState& s) { change(s.sections); })) return false;
    clampToTrim();
    showCamera();
    return true;
}

void Project::setSpeed(double start, double end) {
    if (previewing() || m_state.sections.empty() || inSpace()) return;
    edit("speed", [&](Section& s) { s.speed = {std::clamp(start, kSlowest, kFastest), std::clamp(end, kSlowest, kFastest)}; });
}

// Tells the player what to play and what lies on either side.
void Project::setCourse() {
    if (sectionIndex() < 0) return m_player->setCourse({here().clip, here().lensSwapped, 0, here().trimEnd, {}, {}, -1, volumeOf(here()), {}, cleaningOf(here())}, {}, {});
    const int i = m_shot;
    if (i < 0) return m_player->setCourse({here().clip, here().lensSwapped, here().trimStart, endOf(here()), {}, {}, -1, volumeOf(here()), here().speed, cleaningOf(here())}, {}, {});
    std::optional<Player::Part> before, next;
    if (i > 0) before = part(i - 1);
    if (i + 1 < int(shots().size())) next = part(i + 1);
    m_player->setCourse(part(i), before, next);
}

Mix Project::mixNow(int& neighbour) const {
    neighbour = -1;
    const int i = m_shot;
    if (previewing() || i < 0 || i >= int(shots().size()) || !ready()) return {};
    const Showing& x = shots()[size_t(i)];
    const double since = paceOf(x.section).watched(m_player->position()) - x.section.trimStart;
    const Mix mix = mixAt(x.in, x.out, since, x.length - since);
    if (mix.other > 0) neighbour = mix.ownOnTop ? i - 1 : i + 1;
    return mix;
}

QVariantMap Project::mixShown(int kind, double p) {
    if (kind < 0 || kind >= kBlendCount) return {};
    // Before the cut the old section is the one with the playhead, and after it the new one.
    const bool before = p < 0.5;
    const Joint j{Blend(kind), 1}, none;
    const Mix m = kind == 0 ? Mix{} : before ? mixAt(none, j, 10, 1 - 2 * p) : mixAt(j, none, 2 * p - 1, 10);
    const auto side = [](double strength, const e360::Place& at) {
        return QVariantMap{{"strength", strength}, {"left", at.left}, {"top", at.top}, {"right", at.right}, {"bottom", at.bottom}, {"x", at.x}, {"y", at.y}, {"size", at.size}};
    };
    const QVariantMap own = side(m.own, m.ownPlace), other = side(m.other, m.otherPlace);
    return {{"old", before ? own : other}, {"fresh", before ? other : own}, {"white", m.white}};
}

void Project::setEntrance(int i, int kind, double seconds) {
    if (i < 0 || i >= sectionCount() || kind < 0 || kind >= kBlendCount) return;
    editAll(QString("entrance %1 %2").arg(i).arg(kind), [&](ProjectState& s) {
        s.sections[size_t(i)].entrance = Blend(kind);
        s.sections[size_t(i)].entranceSeconds = std::clamp(seconds, 0.1, 5.0);
    });
}

void Project::setAllEntrances(int kind, double seconds) {
    if (kind < 0 || kind >= kBlendCount) return;
    editAll({}, [&](ProjectState& s) {
        for (size_t i = 1; i < size_t(e360::mainCount(s.sections)); ++i) {
            if (isEmpty(s.sections[i]) || isEmpty(s.sections[i - 1]) || isLocked(s, kMainTrack)) continue;  // where a clip meets black is not a cut
            s.sections[i].entrance = Blend(kind);
            s.sections[i].entranceSeconds = std::clamp(seconds, 0.1, 5.0);
        }
    });
}

void Project::setFadeOut(double seconds) {
    editAll("fade out", [&](ProjectState& s) { s.fadeOut = std::clamp(seconds, 0.0, 5.0); });
}

void Project::goThere(Place place, int shot, double clipTime, bool scrubbing) {
    if (place == m_place && shot == m_shot) return m_player->seek(clipTime, scrubbing);
    m_place = place;
    m_lastEdit.clear();
    arrive(clipTime, scrubbing);
    stateChanged();
}

// Brings the player to m_place, whatever it was doing.
void Project::arrive(double clipTime, bool scrubbing) {
    const bool playing = m_player->playing();
    m_player->pause();
    findShot(clipTime);
    const Section s = shown();
    {
        const QScopedValueRollback guard(m_applying, true);
        setCourse();
        m_player->show(s.clip, s.lensSwapped, clipTime, scrubbing);
        m_player->setStabilizeSettings(s.stabilize);
        setCourse();  // another clip has no course yet
    }
    if (playing) m_player->play();
}

void Project::goToTimeline(double seconds, bool scrubbing, bool anew) {
    const auto& all = shots();
    if (all.empty()) return;
    int i = 0;
    while (i + 1 < int(all.size()) && seconds >= all[size_t(i)].start + all[size_t(i)].length - 1e-6) ++i;
    const Section& s = all[size_t(i)].section;
    const double at = std::clamp(paceOf(s).clip(s.trimStart + seconds - all[size_t(i)].start), s.trimStart, lastFrameOf(s));
    if (!anew) return goThere({false, all[size_t(i)].source}, i, at, scrubbing);
    m_place = {false, all[size_t(i)].source};
    arrive(at, scrubbing);
}

void Project::goToSection(int i, double seconds) {
    if (i < 0 || i >= sectionCount()) return;
    const Section& s = m_state.sections[size_t(i)];
    const double at = std::clamp(paceOf(s).clip(s.trimStart + seconds - startOf(i)), s.trimStart, lastFrameOf(s));
    if (!previewing() && m_place.index == i && m_shot >= 0) {
        // It is on screen, perhaps in another of its parts.
        for (int k = 0; k < int(shots().size()); ++k)
            if (const Showing& x = shots()[size_t(k)]; x.source == i && at >= x.section.trimStart - 1e-3 && at < x.end - 1e-3) return goThere(m_place, k, at);
    }
    m_player->pause();
    m_place = {false, i};
    m_lastEdit.clear();
    arrive(at);
    stateChanged();
}

void Project::goTo(double seconds, bool scrubbing) {
    if (previewing()) m_player->seek(seconds, scrubbing);
    else goToTimeline(seconds, scrubbing);
}

void Project::step(int frames) {
    m_player->pause();
    // A frame of the clip, however long it shows.
    const double there = previewing() ? now() : onTimeline(m_player->position() + frames * frame());
    double to = there;
    // The times of frames are rounded, so one that lands just short of the next section means that section.
    if (!previewing())
        if (const double next = m_shot < 0 ? timelineLength() : shots()[size_t(m_shot)].start + shots()[size_t(m_shot)].length; std::abs(to - next) < 0.3 * frame() / std::max(1.0, here().speed.end)) to = next;
    goTo(std::max(0.0, to));
}

QVariantList Project::makeMedia() const {
    QVariantList out;
    for (int i = 0; i < mediaCount(); ++i) {
        const Section& m = m_state.media[size_t(i)];
        const ClipFacts& f = m_library.facts(m.clip);
        const bool used = std::any_of(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.clip == m.clip; });
        out << QVariantMap{{"clip", m.clip}, {"name", QFileInfo(m.clip).fileName()}, {"picture", f.picture}, {"length", f.duration},
                           {"fps", f.fps}, {"is360", f.is360}, {"photo", isPhoto(m.clip)}, {"wide", f.width}, {"high", f.height}, {"used", used}, {"problem", f.error},
                           {"stamp", f.stamp.value_or(0)}, {"current", previewing() && m_place.index == i}};
    }
    return out;
}

QVariantList Project::makeSections() const {
    QVariantList out;
    double start = 0;
    int number = 0;
    std::vector<double> halves(m_state.sections.size());
    for (const Showing& x : shots())
        if (x.section.trimStart == m_state.sections[size_t(x.source)].trimStart) halves[size_t(x.source)] = x.in.half;
    for (int i = 0; i < sectionCount(); ++i) {
        const Section& s = m_state.sections[size_t(i)];
        const ClipFacts& f = m_library.facts(s.clip);
        QVariantList keys;
        const Pace pace = paceOf(s);
        const auto place = [&](double clipTime) { return start + pace.watched(clipTime) - s.trimStart; };
        for (const Keyframe& k : s.track.keys) keys << place(k.time);
        if (s.onTrack != kMainTrack) start = s.at;
        const double end = start + lengthOf(s);
        const bool empty = isEmpty(s);
        number += !empty;
        out << QVariantMap{{"name", empty ? QString() : QFileInfo(s.clip).fileName()}, {"empty", empty}, {"track", s.onTrack}, {"photo", isPhoto(s.clip)}, {"number", empty ? 0 : number}, {"picture", f.picture}, {"start", start}, {"end", end},
                           {"keys", keys}, {"speed", s.speed.start}, {"speedAtEnd", s.speed.end}, {"sound", f.hasAudio && !isPhoto(s.clip)}, {"soundLink", soundLink(s)}, {"label", s.settings.value("label").toString()},
                           {"following", s.follow.has_value()},
                           {"followStart", s.follow ? place(s.follow->path->points.front().time) : 0.0},
                           {"followEnd", s.follow ? place(s.follow->path->end) : 0.0}, {"problem", f.error},
                           {"entrance", int(s.entrance)}, {"entranceSeconds", s.entranceSeconds}, {"half", halves[size_t(i)]}};
        start = end;
    }
    return out;
}

void Project::importClips(const QList<QUrl>& files) {
    QList<QUrl> sounds, videos;
    for (const QUrl& f : files) (isSoundFile(f.toLocalFile()) ? sounds : videos) << f;
    const auto clips = clipsIn(videos);
    if (m_state.media.empty() && (!m_begun || !clips.empty())) return openAll(files);
    if (!sounds.isEmpty())
        editAll({}, [&](ProjectState& s) {
            for (const QString& file : clipsIn(sounds))
                if (!s.sounds.contains(file)) s.sounds << file;
        });
    if (clips.empty()) return;
    // Nothing worth keeping yet: one clip that couldn't be opened.
    if (mediaCount() == 1 && !m_begun && !m_player->loaded() && !m_player->loading()) {
        const QStringList had = m_state.sounds;
        openAll(videos);
        if (!had.isEmpty()) editAll({}, [&](ProjectState& s) { s.sounds = had; });
        return;
    }
    editAll({}, [&](ProjectState& s) {
        for (const QString& clip : clips) {
            if (std::any_of(s.media.begin(), s.media.end(), [&](const Section& m) { return m.clip == clip; })) continue;
            Section m;
            m.clip = clip;
            if (m_fresh) m.stabilize = m_fresh->second;
            s.media.push_back(std::move(m));
        }
    });
}

void Project::lookAt(int i) {
    if (i < 0 || i >= mediaCount() || !m_library.facts(m_state.media[size_t(i)].clip).error.isEmpty()) return;
    if (!previewing()) m_back = now();
    m_player->pause();
    goThere({true, i}, -1, m_state.media[size_t(i)].trimStart);
}

void Project::backToTimeline(int section) {
    if (m_state.sections.empty()) return;
    m_player->pause();
    goToTimeline(section < 0 ? m_back : startOf(std::min(section, sectionCount() - 1)), false);
}

void Project::addToTimeline(int i) {
    if (i < 0 || i >= mediaCount() || !m_library.facts(m_state.media[size_t(i)].clip).usable()) return;
    const Section added = newSection(i);
    // With a whole clip there, it is the video that is worked on from now on. Someone who marks parts may want another one.
    const Section& m = m_state.media[size_t(i)];
    const bool begins = m_state.sections.empty() && m.trimStart <= 0 && m.trimEnd < 0;
    const double at = std::min(previewing() ? m_back : now(), timelineLength());
    editAll({}, [&](ProjectState& s) {
        if (!isPhoto(added.clip)) return append(s, added);
        Section over = added;
        over.onTrack = freeTrack(s, TrackKind::Photo);
        over.at = fit(over.onTrack, at, lengthOf(over), -1, true);
        s.sections.push_back(over);
    });
    const auto it = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& x) { return x.id.value == added.id.value; });
    if (begins && it != m_state.sections.end()) backToTimeline(int(it - m_state.sections.begin()));
}

Section Project::newSection(int media) const {
    Section added = m_state.media[size_t(media)];
    added.id = SectionId::fresh();
    if (isPhoto(added.clip) && added.trimEnd < 0) added.trimEnd = added.trimStart + kPhotoOnTimeline;
    return added;
}

int Project::photoCount() const {
    return int(std::count_if(m_state.media.begin(), m_state.media.end(), [](const Section& m) { return isPhoto(m.clip); }));
}

void Project::photosLikeThis(bool view, bool look) {
    if (!isPhoto(here().clip)) return;
    const Section like = here();
    const auto isLook = [](const QString& name) { return name.startsWith("color.") || name.startsWith("effect.") || name == "clean.picture"; };
    editAll({}, [&](ProjectState& s) {
        for (Section& m : s.media) {
            if (!isPhoto(m.clip) || m.clip == like.clip) continue;
            if (view) m.track = like.track;
            if (!look) continue;
            m.settings.removeIf([&](const auto& i) { return isLook(i.key()); });
            for (auto i = like.settings.begin(); i != like.settings.end(); ++i)
                if (isLook(i.key())) m.settings[i.key()] = i.value();
        }
    });
}

int Project::addParts(const std::vector<ClipPart>& parts) {
    int first = -1;
    std::vector<int> made;
    editAll({}, [&](ProjectState& s) {
        if (s.sections.size() == 1 && std::any_of(parts.begin(), parts.end(), [&](const ClipPart& p) {
                if (p.media < 0 || p.media >= mediaCount()) return false;
                Section opened = s.media[size_t(p.media)];
                opened.trimStart = 0;
                opened.trimEnd = -1;
                opened.track.still = s.sections[0].track.still;  // looking around is not work
                opened.stabilize = s.sections[0].stabilize;
                return opened == s.sections[0];
            })) {
            s.sections.clear();
        }
        for (const ClipPart& p : parts)
            if (auto x = sectionFor(p)) made.push_back(x->id.value), append(s, std::move(*x));
    });
    for (int i = 0; i < sectionCount() && first < 0; ++i)
        if (!made.empty() && m_state.sections[size_t(i)].id.value == made.front()) first = i;
    return first < 0 ? mainCount() : first;
}

std::optional<Section> Project::sectionFor(const ClipPart& p) const {
    if (p.media < 0 || p.media >= mediaCount() || !m_library.facts(m_state.media[size_t(p.media)].clip).usable()) return {};
    Section x = m_state.media[size_t(p.media)];
    const double length = clipLength(m_state.media[size_t(p.media)]);
    x.trimStart = std::clamp(p.start, 0.0, std::max(0.0, length - 0.1));
    x.trimEnd = p.end >= length ? -1 : std::max(p.end, x.trimStart + 0.1);
    if (p.track) x.track = *p.track;
    x.id = SectionId::fresh();
    return x;
}

void Project::markPart(int i, double start, double end, const std::optional<CameraPose>& view) {
    if (!previewing() || m_place.index != i) return;
    editAll({}, [&](ProjectState& s) {
        Section& m = s.media[size_t(i)];
        m.trimStart = std::max(0.0, start);
        m.trimEnd = end >= clipLength(m) ? -1 : end;
        if (view && m.track.keys.empty()) m.track.still = tidyPose(*view);
    });
    m_player->seek(std::max(0.0, start));
    if (view) showCamera();
}

void Project::removeMedia(int i) {
    if (i < 0 || i >= mediaCount() || mediaCount() == 1) return;
    const QString clip = m_state.media[size_t(i)].clip;
    if (std::any_of(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.clip == clip; })) return;
    const bool leaving = previewing() && m_place.index == i;
    if (leaving) m_player->pause();
    const bool done = editAll({}, [&](ProjectState& s) {
        s.media.erase(s.media.begin() + i);
        if (!m_place.media) return;
        if (leaving && !s.sections.empty()) m_place = {false, 0};
        else if (m_place.index > i || m_place.index == int(s.media.size())) --m_place.index;
    });
    if (done && leaving) arrive(here().trimStart);
}

void Project::moveSection(int from, int to) {
    if (from < 0 || from >= mainCount() || to < 0 || to >= mainCount() || from == to) return;
    m_player->pause();
    editAll({}, [&](ProjectState& s) {
        const auto first = s.sections.begin();
        if (from < to) std::rotate(first + from, first + from + 1, first + to + 1);
        else std::rotate(first + to, first + from, first + from + 1);
        if (m_place.media) return;
        // The playhead stays with its picture.
        int& i = m_place.index;
        if (i == from) i = to;
        else if (from < i && i <= to) --i;
        else if (to <= i && i < from) ++i;
    });
}

void Project::removeSection(int i) { takeOut(i, {}); }

void Project::takeOut(int i, const QString& name) {
    if (i < 0 || i >= sectionCount()) return;
    const bool leaving = sectionIndex() == i, alone = previewing(), main = i < mainCount();
    const double start = startOf(i), at = now();
    if (leaving) m_player->pause();
    const QString clip = m_state.sections[size_t(i)].clip;
    const bool done = editAll(name, [&](ProjectState& s) {
        s.sections.erase(s.sections.begin() + i);
        if (std::all_of(s.sections.begin(), s.sections.end(), isEmpty)) s.sections.clear();
        if (m_place.media) return;
        if (s.sections.empty()) {
            const auto m = std::find_if(s.media.begin(), s.media.end(), [&](const Section& x) { return x.clip == clip; });
            m_place = {true, m == s.media.end() ? 0 : int(m - s.media.begin())};
        } else if (m_place.index > i || m_place.index == int(s.sections.size())) {
            --m_place.index;
        }
    });
    if (!done || (!leaving && previewing() == alone)) return;
    if (previewing()) arrive(here().trimStart);
    else goToTimeline(std::min(main ? start : at, timelineLength()), false, true);
    stateChanged();
}

bool Project::canSplit() const {
    if (previewing() || m_state.sections.empty() || !ready() || inSpace()) return false;
    const double at = m_player->position();
    return at > here().trimStart + 0.5 * frame() && at < endOf(here()) - 0.5 * frame();
}

void Project::split() {
    if (!canSplit()) return;
    splitSection(m_place.index, m_player->position());
}

bool Project::timelineReady() const {
    shots();
    for (const std::vector<Music>* list : {&std::as_const(m_state.music), &std::as_const(m_under)})
        if (!std::all_of(list->begin(), list->end(), [&](const Music& m) { return m_sounds.entry(m).known; })) return false;
    return !m_state.sections.empty() && std::all_of(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) {
        const ClipFacts& f = m_library.facts(s.clip);
        return f.usable() && (!f.camera || m_player->motionRead(std::filesystem::path(s.clip.toStdU16String())));
    });
}

QString Project::unreadableClip() const {
    for (const Showing& x : shots())
        if (!m_library.facts(x.section.clip).error.isEmpty()) return QFileInfo(x.section.clip).fileName();
    return {};
}

SectionJob Project::job(int i) const {
    const Section& s = m_state.sections[size_t(i)];
    SectionJob j = jobOf(s, m_player->stabilizerFor(std::filesystem::path(s.clip.toStdU16String())));
    j.in = joint(i);
    for (const Showing& x : shots())
        if (x.source == i) j.out = x.out;
    return j;
}

SectionJob Project::shotJob(int i) const {
    const Showing& x = shots()[size_t(i)];
    SectionJob j = jobOf(x.section, m_player->stabilizerFor(std::filesystem::path(x.section.clip.toStdU16String())));
    j.in = x.in;
    j.out = x.out;
    j.view = x.view;
    return j;
}

SectionJob Project::jobOf(const Section& s, std::shared_ptr<const Stabilizer> stabilizer) const {
    SectionJob j{s, {}, std::move(stabilizer), m_library.facts(s.clip).filmed, {}, {}};
    j.section.trimEnd = endOf(s);
    j.view = s.trimStart;
    if (s.follow) {
        const auto trail = makeTrail(*s.follow->path, j.stabilizer.get(), s.stabilize);
        const auto follow = std::make_shared<FollowCamera>(s.track, *s.follow, trail, s.follow->path->end);
        j.camera = [follow](double seconds) { return follow->at(seconds); };
        j.sweep = [follow](double time, double from, double to) { return follow->sweep(time, from, to); };
    } else {
        j.camera = [track = s.track](double seconds) { return track.at(seconds); };
        j.sweep = [track = s.track](double time, double from, double to) { return track.sweep(time, from, to); };
    }
    return j;
}

std::vector<SectionJob> Project::jobs() const {
    std::vector<SectionJob> out;
    for (int i = 0; i < int(shots().size()); ++i) out.push_back(shotJob(i));
    return out;
}

double Project::mainFps() const {
    std::map<double, double> seconds;
    for (const Section& s : m_state.sections)
        if (const double fps = m_library.facts(s.clip).fps; fps > 0 && !isPhoto(s.clip) && !isEmpty(s)) seconds[fps] += lengthOf(s);
    const auto most = std::max_element(seconds.begin(), seconds.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return most == seconds.end() ? m_player->fps() : most->first;
}

// ---- Following the player and the view

void Project::takePlayerSettings() {
    if (m_applying || !ready()) return;
    // A drag of the slider is one undo; each tick box is its own.
    const auto now = m_player->stabilizeSettings();
    edit(now.smoothness != here().stabilize.smoothness ? "smoothness" : "", [&](Section& s) {
        // Swapping the lenses turns the scene half round, and the subject with it.
        if (s.follow && s.lensSwapped != m_player->lensSwapped()) {
            auto path = std::make_shared<SubjectPath>(*s.follow->path);
            for (auto& p : path->points) p.direction = {-p.direction[0], -p.direction[1], p.direction[2]};
            s.follow->path = std::move(path);
        }
        s.lensSwapped = m_player->lensSwapped();
        s.stabilize = now;
    });
}

void Project::onClip() {
    takePlayerSettings();
    if (ready()) showCamera();
    stateChanged();
}

// Playing has run on into the next section.
void Project::onCrossed() {
    if (m_shot + 1 < int(shots().size())) ++m_shot;
    m_place.index = shots()[size_t(std::max(0, m_shot))].source;
    m_lastEdit.clear();
    {
        const QScopedValueRollback guard(m_applying, true);
        m_player->setStabilizeSettings(here().stabilize);
        setCourse();
    }
    stateChanged();
}

void Project::onPosition() {
    // Someone went to another part of the same clip without asking us.
    if (!m_player->playing() && ready() && !previewing() && !m_applying && (m_shot < 0 || shots().size() != m_state.sections.size() || mainCount() != sectionCount())) {
        const int was = m_shot;
        findShot(m_player->position());
        const QScopedValueRollback guard(m_applying, true);
        if (was != m_shot) setCourse();
    }
    showCamera();
    emit placeChanged();
}

void Project::showCamera() {
    if (!m_view || !ready() || m_live) return;
    // The picture of the clip before is still there. This comes back when the new one arrives.
    if (m_view->shown() && m_view->shown()->clip != m_player->clip()) return;
    const QScopedValueRollback guard(m_applying, true);
    // Standing on a keyframe shows exactly that keyframe, even if the frame's own time differs a little.
    const int key = m_player->playing() ? -1 : currentKey();
    m_view->setPose(poseAt(m_player->position(), key));
}

std::optional<Sweep> Project::sweepNow(double shutter) const {
    if (shutter <= 0 || !m_view || !ready() || m_live || !m_player->is360() || outputFps() <= 0) return {};
    const int key = m_player->playing() ? -1 : currentKey();
    if (!(poseAt(m_player->position(), key) == m_view->pose())) return {};
    const double time = key >= 0 ? here().track.keys[size_t(key)].time : m_player->position(), half = shutter / outputFps() / 2;
    const Pace pace = this->pace();
    const double watched = pace.watched(time), from = pace.clip(watched - half), to = pace.clip(watched + half);
    if (const auto follow = followCamera()) return follow->sweep(time, from, to);
    return here().track.sweep(time, from, to);
}

CameraPose Project::poseAt(double time, int key) const {
    if (key >= 0) time = here().track.keys[size_t(key)].time;
    if (const auto follow = followCamera()) return follow->at(time);
    return key >= 0 ? here().track.keys[size_t(key)].pose : here().track.at(time);
}

void Project::viewMoved() {
    if (m_applying || m_live || !ready() || !m_player->is360()) return;
    CameraPose pose = m_view->pose();
    if (const auto follow = followCamera(); follow && follow->hold(m_player->position()) >= 1) {
        const double now = m_player->position();
        const CameraPose shown = poseAt(now, m_player->playing() ? -1 : currentKey());
        // Turning the view frames the subject. A ready-made view sets the tilt as well as the look, and
        // is not about the subject, so then the framing stays.
        const bool turned = std::abs(std::remainder(pose.yaw - shown.yaw, 360.0)) > 1e-9 || std::abs(pose.pitch - shown.pitch) > 1e-9;
        const bool look = pose.fov != shown.fov || pose.wide != shown.wide || std::abs(std::remainder(pose.roll - shown.roll, 360.0)) > 1e-9;
        if (turned && !look) {
            edit("framing", [&](Section& s) { follow->frame(pose, now, s.follow->pan, s.follow->tilt); });
            return;
        }
        if (!look) return;
        // Only the look is left for the keyframes to keep. Where they point stays as it was.
        const CameraPose under = here().track.at(now);
        pose.yaw = under.yaw;
        pose.pitch = under.pitch;
    }
    if (here().track.keys.empty()) {
        edit("view", [&](Section& s) { s.track.still = pose; });
        return;
    }
    // With keyframes, changing the view changes the keyframe here, or makes one.
    m_player->pause();
    const int key = currentKey();
    const double time = key >= 0 ? here().track.keys[size_t(key)].time : m_player->position();
    edit(QString("view %1").arg(time), [&](Section& s) {
        s.track.insert(time, pose);
    });
    if (following()) showCamera();
}

void Project::togglePlay() {
    if (!m_player->playing() && ready() && covered()) goTo(now());  // from here on it plays the video
    const bool part = !previewing() && m_shot >= 0;
    const double at = m_player->position(), start = part ? shown().trimStart : here().trimStart, end = part ? shots()[size_t(m_shot)].end : endOf(here());
    if (!m_player->playing() && ready()) {
        const bool last = !part || m_shot + 1 >= int(shots().size());
        if (at < start - 0.5 * frame() || (last && at > end - 1.5 * frame())) previewing() ? m_player->seek(start) : goTo(at < start ? now() : 0);
        else if (!last && at > end - 0.5 * frame()) goTo(shots()[size_t(m_shot) + 1].start);
    }
    m_player->toggle();
}

// ---- Trim and shape

double Project::trimEnd() const { return endOf(here()); }

// On the timeline there is nothing to see outside the trim.
void Project::clampToTrim() {
    if (previewing() || !ready()) return;
    const double at = m_player->position(), to = std::clamp(at, here().trimStart, std::max(here().trimStart, endOf(here()) - frame()));
    if (std::abs(to - at) > 0.5 * frame()) m_player->seek(to);
}

void Project::trimStartHere() {
    const double t = m_player->position() < 0.5 * frame() ? 0 : m_player->position();
    edit({}, [&](Section& s) {
        if (t > trimEnd() - 0.5 * frame()) s.trimEnd = -1;
        s.trimStart = t;
    });
}

void Project::trimEndHere() {
    const double t = m_player->position() + frame();
    edit({}, [&](Section& s) {
        if (t < s.trimStart + 0.5 * frame()) s.trimStart = 0;
        s.trimEnd = t > clipLength(s) - 0.5 * frame() ? -1 : t;
    });
}

void Project::setTrimStart(double t) {
    t = std::clamp(t, 0.0, std::max(0.0, trimEnd() - frame()));
    if (t < 0.5 * frame()) t = 0;
    if (edit("trim start", [&](Section& s) { s.trimStart = t; })) clampToTrim();
}

void Project::setTrimEnd(double t) {
    t = std::max(t, trimStart() + frame());
    if (t > clipLength(here()) - 0.5 * frame()) t = -1;
    if (edit("trim end", [&](Section& s) { s.trimEnd = t; })) clampToTrim();
}

void Project::clearTrim() {
    if (inSpace()) return;
    edit({}, [](Section& s) { s.trimStart = 0; s.trimEnd = -1; });
}

void Project::setShape(const QString& shape) {
    if (shapeAspect(shape) > 0) editAll({}, [&](ProjectState& s) { s.output.shape = shape; });
}

void Project::setOutput(const QString& shape, int lines, double fps) {
    if (const Output o{shape, lines, fps}; usable(o)) editAll({}, [&](ProjectState& s) { s.output = o; });
}

void Project::setSetting(const QString& name, const QVariant& value) {
    if (inSpace()) return;
    edit("setting " + name, [&](Section& s) { s.settings[name] = value; });
}

void Project::setSettings(const QVariantMap& values) {
    edit("", [&](Section& s) { for (auto i = values.begin(); i != values.end(); ++i) s.settings[i.key()] = i.value(); });
}

void Project::settingsEverywhere(const QString& prefix) {
    const QVariantMap mine = here().settings;
    editAll("", [&](ProjectState& s) {
        for (Section& one : s.sections) {
            if (isEmpty(one) || isLocked(s, one.onTrack)) continue;
            erase_if(one.settings, [&](const auto& i) { return i.key().startsWith(prefix); });
            for (auto i = mine.begin(); i != mine.end(); ++i)
                if (i.key().startsWith(prefix)) one.settings[i.key()] = i.value();
        }
    });
}

void Project::editSettings(const QString& name, const std::function<void(const Section&, QVariantMap&)>& change) {
    const QScopedValueRollback even(m_evenLocked, true);
    editAll(name, [&](ProjectState& s) {
        for (auto* list : {&s.media, &s.sections})
            for (Section& one : *list)
                if (!isEmpty(one)) {
                    const QVariantMap was = one.settings;
                    change(one, one.settings);
                    // What was heard in a clip is no choice of the person, so a lock doesn't keep it out.
                    if (list == &s.sections && isLocked(s, one.onTrack)) {
                        const QVariantMap now = std::exchange(one.settings, was);
                        for (auto i = now.begin(); i != now.end(); ++i)
                            if (i.key().startsWith("words.") || i.key() == "speech.heard" || i.key() == "speech.voices") one.settings[i.key()] = i.value();
                    }
                }
    });
}

// ---- Following a subject

std::shared_ptr<const FollowCamera> Project::followCamera() const {
    if (!here().follow) return nullptr;
    const Follow& f = *here().follow;
    auto& made = m_made;
    const auto stabilizer = m_player->stabilizer();
    if (!made.trail || made.path != f.path || made.stabilizer != stabilizer || made.settings != here().stabilize) {
        made.trail = makeTrail(*f.path, stabilizer.get(), here().stabilize);
        made.path = f.path;
        made.stabilizer = stabilizer;
        made.settings = here().stabilize;
        made.camera.reset();
    }
    if (!made.camera || !(made.follow == f) || made.track != here().track) {
        made.camera = std::make_shared<FollowCamera>(here().track, f, made.trail, f.path->end);
        made.follow = f;
        made.track = here().track;
    }
    return made.camera;
}

void Project::setPath(std::shared_ptr<const SubjectPath> path, bool fresh) {
    if (!path || path->points.empty()) return;
    edit({}, [&](Section& s) {
        Follow f = fresh ? Follow{} : s.follow.value_or(Follow{});
        f.path = std::move(path);
        s.follow = std::move(f);
    });
    showCamera();
}

void Project::showLive(const std::array<double, 3>& d) {
    if (!m_view || !ready()) return;
    m_live = true;
    const QScopedValueRollback guard(m_applying, true);
    const Rotation& r = m_view->bodyFromView();
    const double x = r[0] * d[0] + r[3] * d[1] + r[6] * d[2], y = r[1] * d[0] + r[4] * d[1] + r[7] * d[2];
    const double z = r[2] * d[0] + r[5] * d[1] + r[8] * d[2];
    CameraPose pose = here().track.at(m_player->position());
    pose.yaw = std::atan2(x, y) * 180 / M_PI;
    pose.pitch = std::asin(std::clamp(z, -1.0, 1.0)) * 180 / M_PI;
    m_view->setPose(pose);
}

void Project::endLive() {
    if (!std::exchange(m_live, false)) return;
    showCamera();
}

void Project::setFollowCalm(double calm) {
    if (!following()) return;
    if (edit("calm", [&](Section& s) { s.follow->calm = std::clamp(calm, 0.0, 1.0); })) showCamera();
}

void Project::resetView() {
    if (following()) centreSubject();
    else if (m_view) m_view->resetView();
}

void Project::centreSubject() {
    if (!following()) return;
    if (edit({}, [](Section& s) { s.follow->pan = s.follow->tilt = 0; })) showCamera();
}

void Project::stopFollowing() {
    if (edit({}, [](Section& s) { s.follow.reset(); })) showCamera();
}

void Project::followToKeyframes() {
    const auto camera = followCamera();
    if (!camera) return;
    if (edit({}, [&](Section& s) {
            s.track = keyframesFor(*camera, s.track, followStart(), followEnd(), m_player->duration() - frame(), frame());
            s.follow.reset();
        }))
        showCamera();
}

void Project::clearSettings(const QString& prefix) {
    edit({}, [&](Section& s) { s.settings.removeIf([&](const auto& i) { return i.key().startsWith(prefix); }); });
}

// ---- Keyframes

QVariantList Project::makeKeyTimes() const {
    QVariantList out;
    for (const auto& k : here().track.keys) out << k.time;
    return out;
}

int Project::currentKey() const { return here().track.find(m_player->position(), 0.75 * frame()); }

int Project::moveKey() const {
    int i = currentKey();
    if (i < 0) i = here().track.before(m_player->position());
    return i + 1 < keyCount() ? i : -1;
}

int Project::ease() const {
    const int i = moveKey();
    return i < 0 ? int(Ease::Smooth) : int(here().track.keys[size_t(i)].ease);
}

void Project::setEase(int ease) { setMove(moveKey(), ease); }

QVariantList Project::makeMoves() const {
    QVariantList out;
    const auto& keys = here().track.keys;
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        const MoveCurve c = keys[i].ease == Ease::Curve ? keys[i].curve : curveOf(keys[i].ease);
        out << QVariantMap{{"ease", int(keys[i].ease)}, {"curve", QVariantList(c.begin(), c.end())}, {"from", keys[i].time}, {"to", keys[i + 1].time}};
    }
    return out;
}

void Project::setMove(int i, int ease, const QVariantList& handles) {
    if (i < 0 || i + 1 >= keyCount() || ease < 0 || ease >= kEaseCount) return;
    const bool drawn = Ease(ease) == Ease::Curve && handles.size() == 4;
    const auto change = [&](Section& s) {
        Keyframe& key = s.track.keys[size_t(i)];
        // A curve starts out as what the move was before.
        if (Ease(ease) == Ease::Curve && key.ease != Ease::Curve) key.curve = curveOf(key.ease);
        if (drawn) key.curve = tidy({handles[0].toDouble(), handles[1].toDouble(), handles[2].toDouble(), handles[3].toDouble()});
        key.ease = Ease(ease);
        if (key.ease != Ease::Curve) key.curve = Keyframe{}.curve;
    };
    if (edit(drawn ? QString("curve %1").arg(i) : QString(), change)) showCamera();
}

void Project::setAllMoves(int from) {
    if (from < 0 || from >= keyCount()) return;
    const Keyframe like = here().track.keys[size_t(from)];
    const bool done = edit({}, [&](Section& s) {
        for (Keyframe& k : s.track.keys) {
            k.ease = like.ease;
            k.curve = like.curve;
        }
    });
    if (done) showCamera();
}

void Project::setTrack(CameraTrack track) {
    if (edit({}, [&](Section& s) {
            s.track = std::move(track);
            s.follow.reset();
        }))
        showCamera();
}

void Project::addKeyframe() {
    if (!m_view || !m_player->is360() || currentKey() >= 0) return;
    const double time = m_player->position();
    edit({}, [&](Section& s) {
        // While following, the view's direction is the subject's doing and not the keyframe's.
        CameraPose pose = m_view->pose();
        if (s.follow) {
            pose.yaw = s.track.at(time).yaw;
            pose.pitch = s.track.at(time).pitch;
        }
        s.track.insert(time, pose);
    });
}

void Project::removeKeyframe(int i) {
    if (i < 0 || i >= keyCount()) return;
    const bool done = edit({}, [&](Section& s) {
        // Taking away the last one leaves the view where it was.
        if (s.track.keys.size() == 1) s.track.still = s.track.keys.front().pose;
        s.track.keys.erase(s.track.keys.begin() + i);
    });
    if (done) showCamera();
}

void Project::clearKeyframes() {
    if (keyCount() == 0) return;
    const bool done = edit({}, [&](Section& s) {
        s.track.still = s.track.at(m_player->position());
        s.track.keys.clear();
    });
    if (done) showCamera();
}

void Project::moveKeyframe(int i, double t) {
    if (i < 0 || i >= keyCount()) return;
    const auto& keys = here().track.keys;
    // On the timeline a keyframe stays where it can be seen.
    const double first = previewing() ? 0 : here().trimStart, last = (previewing() ? m_player->duration() : trimEnd()) - frame();
    const double low = i > 0 ? std::max(first, keys[size_t(i - 1)].time + frame()) : first;
    const double high = i + 1 < keyCount() ? std::min(last, keys[size_t(i + 1)].time - frame()) : last;
    if (low > high) return;
    t = std::clamp(std::round(t / frame()) * frame(), low, high);
    if (edit(QString("move %1").arg(i), [&](Section& s) { s.track.keys[size_t(i)].time = t; })) showCamera();
}

void Project::goToKeyframe(int direction) {
    const double at = m_player->position(), skip = 0.75 * frame();
    const auto& keys = here().track.keys;
    double to = -1;
    for (const auto& k : keys) {
        if (!previewing() && (k.time < here().trimStart - skip || k.time > trimEnd() - 0.5 * frame())) continue;
        if (direction < 0 && k.time < at - skip) to = k.time;
        if (direction > 0 && k.time > at + skip) { to = k.time; break; }
    }
    if (to < 0) return;
    m_player->pause();
    m_player->seek(to);
}

void Project::addReadyMove(int which, double seconds, bool otherWay) {
    if (!ready() || !m_player->is360() || which < 0 || which >= kReadyMoveCount) return;
    const auto move = ReadyMove(which);
    // The subject has the say over where the view points.
    if (following() && move != ReadyMove::BarrelRoll) return;
    const Pace pace = this->pace();
    const double first = pace.watched(trimStart()), last = pace.watched(std::max(trimStart(), trimEnd() - frame()));
    seconds = std::min(std::max(seconds, 0.2), last - first);
    if (seconds < 4 * frame()) return;
    double start = pace.watched(m_player->position());
    if (move == ReadyMove::FromPlanet) start = first;
    if (move == ReadyMove::ToPlanet) start = last;
    start = std::clamp(start, first, last - seconds);
    const auto place = [&](double part) { return pace.clip(start + part * seconds); };
    if (edit({}, [&](Section& s) { s.track = withMove(s.track, move, place, otherWay, aspect()); })) showCamera();
}

void Project::applyPreset(int preset) {
    // Goes through the view, so it becomes a keyframe just as dragging would.
    if (m_view && m_player->is360() && preset >= 0 && preset < kPresetCount)
        m_view->setPose(presetPose(ViewPreset(preset), m_view->pose(), aspect()));
}

}  // namespace e360
