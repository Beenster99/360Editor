// The edit in progress: trim, picture shape, keyframes, undo and the project file.
// Sits between the player and the preview: it moves the view while the clip plays, and turns
// what the person does to the view into keyframes.
#pragma once

#include "app/Player.h"
#include "project/ProjectState.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <vector>

namespace e360 {

class Project : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY changed)
    Q_PROPERTY(double aspect READ aspect NOTIFY changed)
    // Clip seconds. trimEnd is the first moment left out, and always a real time.
    Q_PROPERTY(double trimStart READ trimStart WRITE setTrimStart NOTIFY changed)
    Q_PROPERTY(double trimEnd READ trimEnd WRITE setTrimEnd NOTIFY changed)
    Q_PROPERTY(bool trimmed READ trimmed NOTIFY changed)
    Q_PROPERTY(QVariantList keyTimes READ keyTimes NOTIFY changed)
    Q_PROPERTY(int keyCount READ keyCount NOTIFY changed)
    // The keyframe under the playhead, or -1.
    Q_PROPERTY(int currentKey READ currentKey NOTIFY placeChanged)
    // The keyframe that starts the move the playhead is in, or -1 outside any move.
    Q_PROPERTY(int moveKey READ moveKey NOTIFY placeChanged)
    Q_PROPERTY(int ease READ ease WRITE setEase NOTIFY placeChanged)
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
    // Mention this in a binding that calls setting(), so that it follows undo and opening another project.
    Q_PROPERTY(int settingsVersion READ settingsVersion NOTIFY changed)

public:
    explicit Project(Player* player, QObject* parent = nullptr);

    // The camera at any time in the clip. It holds its own copy, so another thread may keep and call it.
    CameraFunction camera() const;

    const ProjectState& state() const { return m_state; }
    QString shape() const { return m_state.shape; }
    void setShape(const QString& shape);
    double aspect() const { return shapeAspect(m_state.shape); }
    double trimStart() const { return m_state.trimStart; }
    void setTrimStart(double seconds);
    double trimEnd() const;
    void setTrimEnd(double seconds);
    bool trimmed() const { return m_state.trimStart > 0 || m_state.trimEnd >= 0; }
    QVariantList keyTimes() const;
    int keyCount() const { return int(m_state.track.keys.size()); }
    int currentKey() const;
    int moveKey() const;
    int ease() const;
    void setEase(int ease);
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    bool canSave() const { return m_player->loaded() || hasFile(); }
    bool dirty() const;
    bool hasFile() const { return !m_file.isEmpty(); }
    QString name() const;

    // Opens a project or a clip. A clip starts a new project.
    Q_INVOKABLE void open(const QUrl& file);
    // Answers clipMissing with the footage's new place.
    Q_INVOKABLE void locateClip(const QUrl& file);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QUrl& file);
    Q_INVOKABLE QUrl suggestedFile() const;

    Q_INVOKABLE void togglePlay();  // stays inside the trim
    Q_INVOKABLE void trimStartHere() { setTrimStart(m_player->position()); }
    Q_INVOKABLE void trimEndHere() { setTrimEnd(m_player->position() + frame()); }
    Q_INVOKABLE void clearTrim();

    Q_INVOKABLE void addKeyframe();
    Q_INVOKABLE void removeKeyframe(int index);
    Q_INVOKABLE void moveKeyframe(int index, double seconds);  // never past its neighbours
    Q_INVOKABLE void goToKeyframe(int direction);              // -1 the one before, 1 the one after
    Q_INVOKABLE void applyPreset(int preset);                  // a ViewPreset

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    bool following() const { return m_state.follow.has_value(); }
    double followStart() const { return following() ? m_state.follow->path->points.front().time : 0; }
    double followEnd() const { return following() ? m_state.follow->path->end : 0; }
    double followCalm() const { return following() ? m_state.follow->calm : Follow{}.calm; }
    void setFollowCalm(double calm);
    bool subjectCentred() const { return !following() || (m_state.follow->pan == 0 && m_state.follow->tilt == 0); }
    // Follows a new path. Framing and calmness carry over from the one before.
    void setPath(std::shared_ptr<const SubjectPath> path);
    // While tracking runs: turns the view to the subject without changing the project. Call endLive when done.
    void showLive(const std::array<double, 3>& bodyDirection);
    void endLive();
    Q_INVOKABLE void centreSubject();
    Q_INVOKABLE void resetView();          // or centres the subject, while following
    Q_INVOKABLE void stopFollowing();      // forgets the path
    Q_INVOKABLE void followToKeyframes();  // the same moves as keyframes, to edit by hand

    // Per-clip settings of other features, saved and undone with everything else.
    // Watch `changed` to follow them. Values must be ones JSON can hold.
    Q_INVOKABLE QVariant setting(const QString& name, const QVariant& fallback = {}) const {
        return m_state.settings.value(name, fallback);
    }
    int settingsVersion() const { return m_settingsVersion; }
    void clearSettings(const QString& prefix);  // back to their fallbacks, as one change
    Q_INVOKABLE void setSetting(const QString& name, const QVariant& value);

signals:
    void changed();
    void placeChanged();
    void failed(const QString& message);
    void clipMissing(const QString& path);

private:
    double frame() const { return m_player->fps() > 0 ? 1 / m_player->fps() : 1.0 / 30; }
    bool ready() const { return m_player->loaded() && !m_player->loading(); }
    // Makes one undoable change. Changes with the same name in quick succession undo together.
    template <class F> bool edit(const QString& name, F&& change);
    void start(ProjectState state, const QString& file);
    void restore(std::vector<ProjectState>& from, std::vector<ProjectState>& to);
    void showCamera();
    void viewMoved();
    void onPosition();
    void onClip();
    // The camera while following, made when first needed after a change. Null when not following.
    std::shared_ptr<const FollowCamera> followCamera() const;
    CameraPose poseAt(double time, int key) const;
    void takePlayerSettings();  // lens order and stabilisation, which the person changes on the player
    void givePlayerSettings();
    void stateChanged();

    Player* m_player;
    QPointer<SphereView> m_view;
    ProjectState m_state, m_saved;
    std::vector<ProjectState> m_undo, m_redo;
    QString m_file, m_missingFile, m_lastEdit;
    std::optional<ProjectState> m_missing;  // loaded, but waiting for its footage to be found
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
    bool m_live = false;  // tracking is running and turns the view
    int m_settingsVersion = 0;
    bool m_applying = false;   // we are moving the view or player ourselves
    bool m_goToStart = false;  // jump to the trimmed start once the clip is open
};

}  // namespace e360
