#include "project/Project.h"

#include <QFileInfo>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace e360 {

constexpr qint64 kSameEditMs = 1000;
constexpr size_t kUndoSteps = 500;

Project::Project(Player* player, QObject* parent) : QObject(parent), m_player(player) {
    const auto watchView = [this] {
        if (m_view) m_view->disconnect(this);
        m_view = m_player->view();
        if (m_view) connect(m_view, &SphereView::poseChanged, this, &Project::viewMoved);
    };
    connect(player, &Player::viewChanged, this, watchView);
    connect(player, &Player::positionChanged, this, &Project::onPosition);
    connect(player, &Player::clipChanged, this, &Project::onClip);
    connect(player, &Player::stabilizeChanged, this, [this] {
        takePlayerSettings();
        if (following()) showCamera();  // the motion data has arrived, or the view it is relative to has changed
    });
    watchView();
}

CameraFunction Project::camera() const {
    if (auto follow = followCamera()) return [follow](double seconds) { return follow->at(seconds); };
    return [track = m_state.track](double seconds) { return track.at(seconds); };
}

template <class F> bool Project::edit(const QString& name, F&& change) {
    if (!ready()) return false;
    ProjectState before = m_state;
    change(m_state);
    if (m_state == before) return false;
    const bool same = !name.isEmpty() && name == m_lastEdit && m_sinceEdit.elapsed() < kSameEditMs;
    if (!same || m_undo.empty()) m_undo.push_back(std::move(before));
    if (m_undo.size() > kUndoSteps) m_undo.erase(m_undo.begin());
    m_redo.clear();
    m_lastEdit = name;
    m_sinceEdit.start();
    stateChanged();
    return true;
}

void Project::stateChanged() {
    ++m_settingsVersion;
    emit changed();
    emit placeChanged();
}

void Project::restore(std::vector<ProjectState>& from, std::vector<ProjectState>& to) {
    if (from.empty() || !ready()) return;
    to.push_back(std::move(m_state));
    m_state = std::move(from.back());
    from.pop_back();
    m_lastEdit.clear();
    givePlayerSettings();
    showCamera();
    stateChanged();
}

void Project::undo() { restore(m_undo, m_redo); }
void Project::redo() { restore(m_redo, m_undo); }

bool Project::dirty() const {
    if (hasFile()) return m_state != m_saved;
    // Looking around a clip that was never made into a project is not work worth asking about.
    ProjectState s = m_state;
    s.track.still = m_saved.track.still;
    return s != m_saved;
}

QString Project::name() const { return QFileInfo(m_file).completeBaseName(); }

// ---- Opening and saving

void Project::open(const QUrl& url) {
    const QString file = url.toLocalFile();
    if (QFileInfo(file).suffix().compare("360project", Qt::CaseInsensitive) != 0) {
        ProjectState fresh;
        fresh.clip = file;
        fresh.stabilize = m_player->stabilizeSettings();  // carries over to the next clip
        start(std::move(fresh), {});
        return;
    }
    QString error;
    auto loaded = loadProject(file, error);
    if (!loaded) {
        emit failed(error);
        return;
    }
    if (!QFileInfo::exists(loaded->clip)) {
        m_missing = std::move(loaded);
        m_missingFile = file;
        emit clipMissing(m_missing->clip);
        return;
    }
    start(std::move(*loaded), file);
}

void Project::locateClip(const QUrl& file) {
    if (!m_missing) return;
    ProjectState s = std::move(*m_missing);
    const ProjectState asSaved = s;
    s.clip = file.toLocalFile();
    start(std::move(s), m_missingFile);
    m_saved = asSaved;  // the new place still has to be saved
    stateChanged();
}

void Project::start(ProjectState state, const QString& file) {
    m_missing.reset();
    m_state = std::move(state);
    m_saved = m_state;
    m_file = file;
    m_undo.clear();
    m_redo.clear();
    m_lastEdit.clear();
    m_goToStart = m_state.trimStart > 0;
    {
        const QScopedValueRollback guard(m_applying, true);
        m_player->open(QUrl::fromLocalFile(m_state.clip));
    }
    givePlayerSettings();
    stateChanged();
}

bool Project::save() { return hasFile() && saveAs(QUrl::fromLocalFile(m_file)); }

bool Project::saveAs(const QUrl& url) {
    QString file = url.toLocalFile(), error;
    if (QFileInfo(file).suffix().compare("360project", Qt::CaseInsensitive) != 0) file += ".360project";
    if (!saveProject(file, m_state, error)) {
        emit failed(error);
        return false;
    }
    m_file = file;
    m_saved = m_state;
    m_lastEdit.clear();
    emit changed();
    return true;
}

QUrl Project::suggestedFile() const {
    if (hasFile()) return QUrl::fromLocalFile(m_file);
    return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + '/' +
                               QFileInfo(m_state.clip).completeBaseName() + ".360project");
}

// ---- Following the player and the view

void Project::givePlayerSettings() {
    const QScopedValueRollback guard(m_applying, true);
    m_player->setLensSwapped(m_state.lensSwapped);
    m_player->setStabilizeSettings(m_state.stabilize);
}

void Project::takePlayerSettings() {
    if (m_applying || !ready()) return;
    // A drag of the slider is one undo; each tick box is its own.
    const auto now = m_player->stabilizeSettings();
    edit(now.smoothness != m_state.stabilize.smoothness ? "smoothness" : "", [&](ProjectState& s) {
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
    if (ready()) {
        showCamera();
        // Queued, because the player goes to the start of the clip itself once we return.
        if (std::exchange(m_goToStart, false))
            QMetaObject::invokeMethod(this, [this] { if (ready()) m_player->seek(m_state.trimStart); }, Qt::QueuedConnection);
    }
    stateChanged();
}

void Project::onPosition() {
    showCamera();
    emit placeChanged();
    // Stop on the last frame inside the trim. Queued, because the player is in the middle of showing it.
    if (m_player->playing() && m_state.trimEnd >= 0 && m_player->position() > m_state.trimEnd - 1.25 * frame())
        QMetaObject::invokeMethod(m_player, [p = m_player] { p->pause(); }, Qt::QueuedConnection);
}

void Project::showCamera() {
    if (!m_view || !ready() || m_live) return;
    const QScopedValueRollback guard(m_applying, true);
    // Standing on a keyframe shows exactly that keyframe, even if the frame's own time differs a little.
    const int key = m_player->playing() ? -1 : currentKey();
    m_view->setPose(poseAt(m_player->position(), key));
}

CameraPose Project::poseAt(double time, int key) const {
    if (key >= 0) time = m_state.track.keys[size_t(key)].time;
    if (const auto follow = followCamera()) return follow->at(time);
    return key >= 0 ? m_state.track.keys[size_t(key)].pose : m_state.track.at(time);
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
            edit("framing", [&](ProjectState& s) { follow->frame(pose, now, s.follow->pan, s.follow->tilt); });
            return;
        }
        if (!look) return;
        // Only the look is left for the keyframes to keep. Where they point stays as it was.
        const CameraPose under = m_state.track.at(now);
        pose.yaw = under.yaw;
        pose.pitch = under.pitch;
    }
    if (m_state.track.keys.empty()) {
        edit("view", [&](ProjectState& s) { s.track.still = pose; });
        return;
    }
    // With keyframes, changing the view changes the keyframe here, or makes one.
    m_player->pause();
    const int here = currentKey();
    const double time = here >= 0 ? m_state.track.keys[size_t(here)].time : m_player->position();
    edit(QString("view %1").arg(time), [&](ProjectState& s) {
        const int from = s.track.before(time);
        s.track.insert({time, pose, from >= 0 ? s.track.keys[size_t(from)].ease : Ease::Smooth});
    });
    if (following()) showCamera();
}

void Project::togglePlay() {
    const double at = m_player->position();
    if (!m_player->playing() && trimmed() && (at < trimStart() - 0.5 * frame() || at > trimEnd() - 1.5 * frame()))
        m_player->seek(trimStart());
    m_player->toggle();
}

// ---- Trim and shape

double Project::trimEnd() const {
    const double end = m_player->duration();
    return m_state.trimEnd < 0 ? end : std::min(m_state.trimEnd, end);
}

void Project::setTrimStart(double t) {
    t = std::clamp(t, 0.0, std::max(0.0, trimEnd() - frame()));
    if (t < 0.5 * frame()) t = 0;
    edit("trim start", [&](ProjectState& s) { s.trimStart = t; });
}

void Project::setTrimEnd(double t) {
    t = std::max(t, trimStart() + frame());
    if (t > m_player->duration() - 0.5 * frame()) t = -1;
    edit("trim end", [&](ProjectState& s) { s.trimEnd = t; });
}

void Project::clearTrim() {
    edit({}, [](ProjectState& s) { s.trimStart = 0; s.trimEnd = -1; });
}

void Project::setShape(const QString& shape) {
    if (shapeAspect(shape) > 0) edit({}, [&](ProjectState& s) { s.shape = shape; });
}

void Project::setSetting(const QString& name, const QVariant& value) {
    edit("setting " + name, [&](ProjectState& s) { s.settings[name] = value; });
}

// ---- Following a subject

std::shared_ptr<const FollowCamera> Project::followCamera() const {
    if (!m_state.follow) return nullptr;
    const Follow& f = *m_state.follow;
    auto& made = m_made;
    const auto stabilizer = m_player->stabilizer();
    if (!made.trail || made.path != f.path || made.stabilizer != stabilizer || made.settings != m_state.stabilize) {
        made.trail = makeTrail(*f.path, stabilizer.get(), m_state.stabilize);
        made.path = f.path;
        made.stabilizer = stabilizer;
        made.settings = m_state.stabilize;
        made.camera.reset();
    }
    if (!made.camera || !(made.follow == f) || made.track != m_state.track) {
        made.camera = std::make_shared<FollowCamera>(m_state.track, f, made.trail, f.path->end);
        made.follow = f;
        made.track = m_state.track;
    }
    return made.camera;
}

void Project::setPath(std::shared_ptr<const SubjectPath> path) {
    if (!path || path->points.empty()) return;
    edit({}, [&](ProjectState& s) {
        Follow f = s.follow.value_or(Follow{});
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
    CameraPose pose = m_state.track.at(m_player->position());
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
    if (edit("calm", [&](ProjectState& s) { s.follow->calm = std::clamp(calm, 0.0, 1.0); })) showCamera();
}

void Project::resetView() {
    if (following()) centreSubject();
    else if (m_view) m_view->resetView();
}

void Project::centreSubject() {
    if (!following()) return;
    if (edit({}, [](ProjectState& s) { s.follow->pan = s.follow->tilt = 0; })) showCamera();
}

void Project::stopFollowing() {
    if (edit({}, [](ProjectState& s) { s.follow.reset(); })) showCamera();
}

void Project::followToKeyframes() {
    const auto camera = followCamera();
    if (!camera) return;
    if (edit({}, [&](ProjectState& s) {
            s.track = keyframesFor(*camera, s.track, followStart(), followEnd(), m_player->duration() - frame(), frame());
            s.follow.reset();
        }))
        showCamera();
}

void Project::clearSettings(const QString& prefix) {
    edit({}, [&](ProjectState& s) { s.settings.removeIf([&](const auto& i) { return i.key().startsWith(prefix); }); });
}

// ---- Keyframes

QVariantList Project::keyTimes() const {
    QVariantList out;
    for (const auto& k : m_state.track.keys) out << k.time;
    return out;
}

int Project::currentKey() const { return m_state.track.find(m_player->position(), 0.75 * frame()); }

int Project::moveKey() const {
    int i = currentKey();
    if (i < 0) i = m_state.track.before(m_player->position());
    return i + 1 < keyCount() ? i : -1;
}

int Project::ease() const {
    const int i = moveKey();
    return i < 0 ? int(Ease::Smooth) : int(m_state.track.keys[size_t(i)].ease);
}

void Project::setEase(int ease) {
    const int i = moveKey();
    if (i < 0 || ease < 0 || ease >= kEaseCount) return;
    if (edit({}, [&](ProjectState& s) { s.track.keys[size_t(i)].ease = Ease(ease); })) showCamera();
}

void Project::addKeyframe() {
    if (!m_view || !m_player->is360() || currentKey() >= 0) return;
    const double time = m_player->position();
    edit({}, [&](ProjectState& s) {
        const int from = s.track.before(time);
        // While following, the view's direction is the subject's doing and not the keyframe's.
        CameraPose pose = m_view->pose();
        if (s.follow) {
            pose.yaw = s.track.at(time).yaw;
            pose.pitch = s.track.at(time).pitch;
        }
        s.track.insert({time, pose, from >= 0 ? s.track.keys[size_t(from)].ease : Ease::Smooth});
    });
}

void Project::removeKeyframe(int i) {
    if (i < 0 || i >= keyCount()) return;
    const bool done = edit({}, [&](ProjectState& s) {
        // Taking away the last one leaves the view where it was.
        if (s.track.keys.size() == 1) s.track.still = s.track.keys.front().pose;
        s.track.keys.erase(s.track.keys.begin() + i);
    });
    if (done) showCamera();
}

void Project::moveKeyframe(int i, double t) {
    if (i < 0 || i >= keyCount()) return;
    const auto& keys = m_state.track.keys;
    const double low = i > 0 ? keys[size_t(i - 1)].time + frame() : 0;
    const double high = i + 1 < keyCount() ? keys[size_t(i + 1)].time - frame() : m_player->duration() - frame();
    if (low > high) return;
    t = std::clamp(std::round(t / frame()) * frame(), low, high);
    if (edit(QString("move %1").arg(i), [&](ProjectState& s) { s.track.keys[size_t(i)].time = t; })) showCamera();
}

void Project::goToKeyframe(int direction) {
    const double at = m_player->position(), skip = 0.75 * frame();
    const auto& keys = m_state.track.keys;
    double to = -1;
    for (const auto& k : keys) {
        if (direction < 0 && k.time < at - skip) to = k.time;
        if (direction > 0 && k.time > at + skip) { to = k.time; break; }
    }
    if (to < 0) return;
    m_player->pause();
    m_player->seek(to);
}

void Project::applyPreset(int preset) {
    // Goes through the view, so it becomes a keyframe just as dragging would.
    if (m_view && m_player->is360() && preset >= 0 && preset < kPresetCount)
        m_view->setPose(presetPose(ViewPreset(preset), m_view->pose(), aspect()));
}

}  // namespace e360
