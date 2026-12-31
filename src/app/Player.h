// Plays one clip, and runs on into the next when told what follows. Decoding runs on its own thread; this object lives
// on the GUI thread. Every time is in seconds of the clip on screen.
#pragma once

#include "app/AudioOut.h"
#include "app/DecodeThread.h"
#include "app/PlayClock.h"
#include "media/ClipReader.h"
#include "media/SoundFile.h"
#include "media/Stabilizer.h"
#include "render/SphereView.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <map>
#include <memory>

namespace e360 {

class Player : public QObject {
    Q_OBJECT
    Q_PROPERTY(e360::SphereView* view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY clipChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY clipChanged)
    Q_PROPERTY(bool is360 READ is360 NOTIFY clipChanged)
    Q_PROPERTY(bool photo READ photo NOTIFY clipChanged)
    Q_PROPERTY(QString title READ title NOTIFY clipChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY clipChanged)
    Q_PROPERTY(QStringList details READ details NOTIFY detailsChanged)
    Q_PROPERTY(QString error READ error NOTIFY clipChanged)
    Q_PROPERTY(double duration READ duration NOTIFY clipChanged)
    Q_PROPERTY(double fps READ fps NOTIFY clipChanged)
    Q_PROPERTY(bool hasProxy READ hasProxy NOTIFY clipChanged)
    Q_PROPERTY(bool usingProxy READ usingProxy WRITE setUsingProxy NOTIFY clipChanged)
    Q_PROPERTY(bool usingLight READ usingLight NOTIFY clipChanged)  // playing from a light copy
    Q_PROPERTY(bool lensSwapped READ lensSwapped WRITE setLensSwapped NOTIFY clipChanged)
    // "reading", "ready", or "none" when the clip has no motion data.
    Q_PROPERTY(QString motion READ motion NOTIFY stabilizeChanged)
    Q_PROPERTY(bool steady READ steady WRITE setSteady NOTIFY stabilizeChanged)
    Q_PROPERTY(bool level READ level WRITE setLevel NOTIFY stabilizeChanged)
    Q_PROPERTY(bool lockDirection READ lockDirection WRITE setLockDirection NOTIFY stabilizeChanged)
    Q_PROPERTY(double smoothness READ smoothness WRITE setSmoothness NOTIFY stabilizeChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)

public:
    explicit Player(QObject* parent = nullptr);
    ~Player() override;

    SphereView* view() const { return m_view; }
    void setView(SphereView* v);
    bool loading() const { return m_loading; }
    bool loaded() const { return m_clip != nullptr; }
    bool is360() const { return m_clip && m_clip->projection != Projection::Flat; }
    bool photo() const { return m_clip && m_clip->photo; }
    QString title() const;
    QString summary() const;
    QStringList details() const;
    QString error() const { return m_error; }
    double duration() const { return m_clip ? m_clip->duration : 0; }
    double fps() const { return m_clip ? m_clip->fps : 0; }
    bool hasProxy() const { return m_proxy.has_value(); }
    bool usingProxy() const { return m_now.file != m_now.clip && !m_now.light; }
    bool usingLight() const { return m_now.light; }
    bool usingOriginal() const { return m_now.file == m_now.clip; }
    void setUsingProxy(bool on);
    bool lensSwapped() const { return m_lensSwapped; }
    void setLensSwapped(bool on);
    double position() const { return m_position; }
    bool playing() const { return m_playing; }
    double volume() const { return m_volume; }
    void setVolume(double v);

    // Part of a clip, as the timeline knows it.
    struct Part {
        QString clip;
        bool lensSwapped = false;
        double from = 0;
        double to = -1;  // the first moment left out, or -1 for the end of the clip. A real time when `out` is used.
        Joint in, out;   // how it takes over from the part before, and the next one from it
        double at = -1;      // where on the timeline it starts, or -1 when it isn't on one
        double volume = 1;
        Speed speed;             // needs a real time in `to` when it isn't 1
        SoundCleaning clean;
    };

    // Starts afresh with this clip: forgets the view and everything known about other clips.
    Q_INVOKABLE void open(const QUrl& file) { open(file, false, 0); }
    void open(const QUrl& file, bool lensSwapped, double at);
    void close();  // back to showing nothing
    // Goes to a moment of any clip. Quick when it is the one on screen or the one before it. The old picture stays
    // until the new one is there.
    void show(const QString& clip, bool lensSwapped, double at, bool scrubbing = false);
    // Which part of the clip on screen to play, and its neighbours. When playing gets to its end, `crossed` is sent and
    // the next part becomes the clip of this player.
    void setCourse(const Part& now, const std::optional<Part>& before, const std::optional<Part>& next);
    // Says which light copy to play a clip from, or nothing. When its answers change, call filesChanged().
    void setLightCopies(std::function<std::filesystem::path(const std::filesystem::path&)> find) { m_findLight = std::move(find); }
    void readAgain();     // opens the clip on screen afresh, for example to decode it in another way
    void setLimits(int megabytes, int keepOpen);  // see DecodeThread
    const std::function<std::filesystem::path(const std::filesystem::path&)>& lightCopies() const { return m_findLight; }
    void filesChanged();  // lets go of files that are no longer wanted; waits for a pause
    // What plays along with the timeline, such as music. May be empty.
    void setMusic(SoundBed music) { m_music = std::move(music); }
    // The picture of the part before or after, while one turns into the other. Null otherwise.
    const std::shared_ptr<const Shown>& beside() const { return m_beside; }
    // The picture on screen is the one that was asked for.
    bool settled() const { return !m_loading && !m_waitingFrame; }
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void toggle() { m_playing ? pause() : play(); }
    // While the timeline is being dragged pass scrubbing = true: quicker, and shows the nearest keyframe.
    Q_INVOKABLE void seek(double seconds, bool scrubbing = false);
    Q_INVOKABLE void step(int frames);
    // Shows pictures of this clip that someone else has decoded. Only while paused.
    void show(const FrameSet& frames);

    std::shared_ptr<const ClipInfo> clip() const { return m_clip; }
    const std::filesystem::path& file() const { return m_path; }  // the original, also while the preview file plays

    QString motion() const;
    bool steady() const { return m_stabilize.steady; }
    bool level() const { return m_stabilize.level; }
    bool lockDirection() const { return m_stabilize.lockDirection; }
    double smoothness() const { return m_stabilize.smoothness; }
    void setSteady(bool on) { change(&StabilizeSettings::steady, on); }
    void setLevel(bool on) { change(&StabilizeSettings::level, on); }
    void setLockDirection(bool on) { change(&StabilizeSettings::lockDirection, on); }
    void setSmoothness(double v) { change(&StabilizeSettings::smoothness, qBound(0.0, v, 1.0)); }
    // For export and project files: safe to copy and use on another thread. Null without motion data.
    std::shared_ptr<const Stabilizer> stabilizer() const { return stabilizerFor(m_path); }
    std::shared_ptr<const Stabilizer> stabilizerFor(const std::filesystem::path& clip) const;
    // Reads a clip's motion ahead of time; stabilizeChanged says when any clip is done.
    void readMotion(const std::filesystem::path& clip, CameraModel camera, bool urgent = false);
    // When someone has read it already. Null for a clip without motion data.
    void giveMotion(const std::filesystem::path& clip, std::shared_ptr<const Stabilizer> motion) { m_motions[clip] = {std::move(motion), {}, true}; }
    bool motionRead(const std::filesystem::path& clip) const;
    const StabilizeSettings& stabilizeSettings() const { return m_stabilize; }
    void setStabilizeSettings(const StabilizeSettings& s);

    // How playback has gone since the clip was opened, for the speed test.
    struct Health {
        int shown = 0, skipped = 0, stalls = 0;
        bool sound = false;       // a sound device is playing
        double soundOffset = 0;   // furthest the picture has been from the sound, in seconds
    };
    AudioOut& audio() { return m_audio; }  // for tests; times are as the clip's until playing runs into another part
    const Health& health() const { return m_health; }

signals:
    void viewChanged();
    void clipChanged();
    void crossed();    // playing has run on into the next part; clipChanged follows
    void clipShown();  // the first picture of another clip is about to be drawn
    void presented();  // a picture is about to be drawn; position() is its time
    void detailsChanged();
    void positionChanged();
    void playingChanged();
    void volumeChanged();
    void stabilizeChanged();

private:
    template <class T> void change(T StabilizeSettings::*field, T value) {
        StabilizeSettings s = m_stabilize;
        s.*field = value;
        setStabilizeSettings(s);
    }
    struct Motion {
        std::shared_ptr<const Stabilizer> stabilizer;
        QString note;  // why there is none
        bool read = false;
    };
    const Motion* motionOf(const std::filesystem::path& clip) const;
    Stretch stretch(const std::filesystem::path& clip, bool lensSwapped, double from, double to, const Pace& pace = {});
    void cross(const DecodeThread::Frame& f);
    void stabilize();
    void reopen(double at, bool anew = false);
    void onOpened(int job, std::shared_ptr<const ClipInfo> clip, const QString& error);
    void tick();
    void present(const FrameSet& f, std::shared_ptr<const Shown> beside = {});
    double clock() const { return m_clock.at(wall()); }  // in playing time, see DecodeThread::Frame
    double wall() const { return double(m_elapsed.nsecsElapsed()) / 1e9; }
    void startClock(double from);
    void stopClock();
    void moveSound();
    void addMusic(double from);
    void clearSound();

    QPointer<SphereView> m_view;
    std::unique_ptr<DecodeThread> m_thread;
    AudioOut m_audio;
    SoundBed m_music;
    int64_t m_musicTo = 0;  // how far it has been added, in samples of playing time
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    PlayClock m_clock;
    Health m_health;
    std::shared_ptr<const ClipInfo> m_clip;
    std::filesystem::path m_path;
    std::optional<std::filesystem::path> m_proxy;
    std::function<std::filesystem::path(const std::filesystem::path&)> m_findLight;
    Stretch m_now;
    std::optional<Stretch> m_before, m_next;
    std::shared_ptr<const Shown> m_beside;
    double m_shift = 0;    // from clip time to playing time
    bool m_stale = false;  // the course changed, so what has been decoded is no use for playing
    StabilizeSettings m_stabilize;
    QThreadPool m_motionPool;
    std::map<std::filesystem::path, Motion> m_motions;
    QString m_error;
    double m_position = 0, m_volume = 1, m_reopenAt = 0;
    int m_job = 0, m_stretches = 0;
    bool m_loading = false, m_playing = false, m_playWhenOpen = false, m_clockRunning = false, m_waitingFrame = false;
    bool m_preferProxy = false, m_lensSwapped = false;
    bool m_filesChanged = false;  // while playing
};

}  // namespace e360
