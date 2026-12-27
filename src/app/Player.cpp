#include "app/Player.h"

#include <QFileInfo>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>

namespace e360 {

// Owns the reader. Keeps a short queue of decoded frames ahead of the player and
// answers only the newest seek, so dragging the timeline never builds up a backlog.
class DecodeThread : public QThread {
public:
    // Eight 8K frame pairs take about 350 MB.
    static constexpr size_t kAhead = 8;

    struct Sound {
        double time;
        std::vector<int16_t> samples;
    };

    using Opened = std::function<void(int, std::shared_ptr<const ClipInfo>, QString)>;
    explicit DecodeThread(Opened opened) : m_opened(std::move(opened)) { start(); }
    ~DecodeThread() override {
        {
            std::lock_guard lock(m_mutex);
            m_quit = true;
        }
        m_wake.notify_all();
        wait();
    }

    void open(int job, std::filesystem::path path, ReaderOptions options) {
        std::lock_guard lock(m_mutex);
        m_open = OpenRequest{job, std::move(path), options};
        m_seek.reset();
        discard();
        m_wake.notify_all();
    }

    void seek(double seconds, bool exact) {
        std::lock_guard lock(m_mutex);
        m_seek = SeekRequest{seconds, exact};
        discard();
        m_wake.notify_all();
    }

    // The newest frame due at `now`, dropping any older ones and counting them in `skipped`.
    std::optional<FrameSet> take(double now, int& skipped) {
        std::lock_guard lock(m_mutex);
        std::optional<FrameSet> out;
        while (!m_frames.empty() && m_frames.front().time <= now) {
            if (out) ++skipped;
            out = std::move(m_frames.front());
            m_frames.pop_front();
        }
        if (out) m_wake.notify_all();
        return out;
    }
    std::vector<Sound> takeSound() {
        std::lock_guard lock(m_mutex);
        return std::exchange(m_sound, {});
    }
    // How many frames wait, and whether no more will come.
    std::pair<size_t, bool> state() {
        std::lock_guard lock(m_mutex);
        return {m_frames.size(), m_ended && !m_seek};
    }

protected:
    void run() override {
        std::unique_ptr<ClipReader> reader;
        std::unique_lock lock(m_mutex);
        for (;;) {
            m_wake.wait(lock, [&] {
                return m_quit || m_open || (reader && (m_seek || (!m_ended && m_frames.size() < kAhead)));
            });
            if (m_quit) return;
            if (m_open) {
                const OpenRequest request = *std::exchange(m_open, {});
                lock.unlock();
                std::string error;
                reader.reset();
                reader = ClipReader::open(request.path, request.options, error);
                std::shared_ptr<const ClipInfo> info;
                if (reader) info = std::make_shared<ClipInfo>(reader->info());
                m_opened(request.job, info, QString::fromStdString(error));
                lock.lock();
                continue;
            }
            const auto request = std::exchange(m_seek, {});
            const int generation = m_generation;
            lock.unlock();
            if (request) reader->seek(request->seconds, request->exact);
            auto frame = reader->next();
            Sound sound;
            sound.samples = reader->takeAudio(sound.time);
            lock.lock();
            if (generation != m_generation) continue;  // overtaken by another seek or clip
            if (frame) m_frames.push_back(std::move(*frame));
            else m_ended = true;
            if (!sound.samples.empty()) m_sound.push_back(std::move(sound));
        }
    }

private:
    struct OpenRequest { int job; std::filesystem::path path; ReaderOptions options; };
    struct SeekRequest { double seconds; bool exact; };

    void discard() {
        ++m_generation;
        m_frames.clear();
        m_sound.clear();
        m_ended = false;
    }

    Opened m_opened;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::optional<OpenRequest> m_open;
    std::optional<SeekRequest> m_seek;
    std::deque<FrameSet> m_frames;
    std::vector<Sound> m_sound;
    int m_generation = 0;
    bool m_ended = false, m_quit = false;
};

Player::Player(QObject* parent) : QObject(parent) {
    m_thread = std::make_unique<DecodeThread>([this](int job, std::shared_ptr<const ClipInfo> clip, QString error) {
        QMetaObject::invokeMethod(this, [=, this] { onOpened(job, clip, error); }, Qt::QueuedConnection);
    });
    connect(this, &Player::clipChanged, this, &Player::detailsChanged);
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(4);
    m_elapsed.start();
    connect(this, &Player::playingChanged, this, &Player::detailsChanged);
    connect(&m_timer, &QTimer::timeout, this, &Player::tick);
}

Player::~Player() {
    m_motionPool.waitForDone();
    m_thread.reset();
}

void Player::setView(SphereView* v) {
    if (m_view == v) return;
    m_view = v;
    emit viewChanged();
}

QString Player::title() const { return QFileInfo(QString::fromStdU16String(m_path.u16string())).fileName(); }

QString Player::summary() const {
    if (!m_clip) return {};
    const ClipInfo& c = *m_clip;
    QString kind = tr("Video");
    if (c.projection == Projection::Equirect) kind = tr("360 panorama");
    if (c.sphere) kind = QString::fromUtf8(cameraModelName(c.sphere->camera));
    const bool pair = c.sphere && !c.sphere->sideBySide;
    return tr("%1 · %2%3 × %4 · %5 fps%6")
        .arg(kind, pair ? QStringLiteral("2 × ") : QString())
        .arg(c.width)
        .arg(c.height)
        .arg(QString::number(c.fps, 'g', 4), m_usingProxy ? tr(" · preview file") : QString());
}

QStringList Player::details() const {
    QStringList out;
    if (!m_clip) return out;
    out << tr("Video format: %1").arg(QString::fromStdString(m_clip->videoCodec));
    out << tr("Decoder: %1").arg(QString::fromStdString(m_clip->decoder));
    if (m_view) {
        const PictureRoutes& r = *m_view->routes();
        if (r.direct + r.memory > 0)
            out << (r.direct > r.memory ? tr("Pictures stay on the graphics card") : tr("Pictures are copied through memory"));
    }
    for (const auto& w : m_clip->warnings) out << QString::fromStdString(w);
    if (m_clip->sphere)
        for (const auto& n : m_clip->sphere->notes) out << QString::fromStdString(n);
    if (m_stabilizer)
        for (const auto& n : m_stabilizer->notes()) out << QString::fromStdString(n);
    else if (!m_motionNote.isEmpty()) out << tr("No motion data: %1").arg(m_motionNote);
    return out;
}

void Player::open(const QUrl& file) {
    m_path = std::filesystem::path(file.toLocalFile().toStdU16String());
    m_proxy = findProxy(m_path);
    m_usingProxy = false;
    m_lensSwapped = false;
    m_position = 0;
    m_motionPath.clear();
    m_stabilizer.reset();
    m_motionNote.clear();
    m_readingMotion = false;
    emit stabilizeChanged();
    if (m_view) m_view->resetView();
    reopen(0);
}

void Player::reopen(double at) {
    pause();
    stopClock();
    m_audio.clear();
    m_loading = true;
    m_error.clear();
    m_reopenAt = at;
    ReaderOptions options;
    options.sphere.swapLenses = m_lensSwapped;
    options.keepOnCard = true;
    m_thread->open(++m_job, m_usingProxy ? *m_proxy : m_path, options);
    emit clipChanged();
}

void Player::onOpened(int job, std::shared_ptr<const ClipInfo> clip, const QString& error) {
    if (job != m_job) return;
    m_loading = false;
    m_clip = std::move(clip);
    m_error = error;
    if (!m_clip && m_view) m_view->show(nullptr);
    m_position = 0;
    m_health = {};
    if (m_view) m_view->routes()->direct = m_view->routes()->memory = 0;
    emit clipChanged();
    emit positionChanged();
    if (m_clip) {
        readMotion();
        seek(m_reopenAt);
    }
}

// Runs beside playback, because a long clip takes seconds. The preview file shares its clip's motion.
void Player::readMotion() {
    if (!m_clip->sphere || m_motionPath == m_path) return;
    m_motionPath = m_path;
    m_readingMotion = true;
    emit stabilizeChanged();
    m_motionPool.setMaxThreadCount(1);
    m_motionPool.clear();
    m_motionPool.start([this, path = m_path, camera = m_clip->sphere->camera] {
        std::string error;
        auto s = Stabilizer::load(path, camera, error);
        QMetaObject::invokeMethod(this, [this, path, s, error] {
            if (path != m_motionPath) return;  // another clip was opened meanwhile
            m_readingMotion = false;
            m_stabilizer = s;
            m_motionNote = QString::fromStdString(error);
            stabilize();
            emit stabilizeChanged();
            emit detailsChanged();
        }, Qt::QueuedConnection);
    });
}

void Player::setStabilizeSettings(const StabilizeSettings& s) {
    if (s == m_stabilize) return;
    m_stabilize = s;
    stabilize();
    emit stabilizeChanged();
}

void Player::stabilize() {
    if (!m_view) return;
    const auto& shown = m_view->shown();
    m_view->setBodyFromView(m_stabilizer && shown ? m_stabilizer->bodyFromView(shown->frames.time, m_stabilize)
                                                  : kNoRotation);
}

void Player::setUsingProxy(bool on) {
    if (on == m_usingProxy || (on && !m_proxy)) return;
    m_usingProxy = on;
    reopen(m_position);
}

void Player::setLensSwapped(bool on) {
    if (on == m_lensSwapped) return;
    m_lensSwapped = on;
    reopen(m_position);
}

void Player::setVolume(double v) {
    v = std::clamp(v, 0.0, 1.0);
    if (v == m_volume) return;
    m_volume = v;
    m_audio.setVolume(v);
    emit volumeChanged();
}

void Player::play() {
    if (!m_clip || m_playing) return;
    if (m_position >= m_clip->duration - 1.5 / m_clip->fps) seek(0);
    m_playing = true;
    m_timer.start();
    emit playingChanged();
}

void Player::pause() {
    if (!m_playing) return;
    m_playing = false;
    stopClock();
    emit playingChanged();
}

void Player::seek(double seconds, bool scrubbing) {
    if (!m_clip) return;
    seconds = std::clamp(seconds, 0.0, m_clip->duration);
    stopClock();
    m_audio.clear();
    m_thread->seek(seconds, !scrubbing);
    m_waitingFrame = true;
    m_timer.start();
    m_position = seconds;
    emit positionChanged();
}

void Player::step(int frames) {
    if (!m_clip) return;
    pause();
    seek(m_position + frames / m_clip->fps);
}

void Player::show(const FrameSet& frames) {
    if (m_clip && !m_playing && !m_loading && !m_waitingFrame) present(frames);
}

void Player::startClock(double from) {
    m_health.sound = m_clip->hasAudio && m_audio.start(from);
    m_clock.start(from, wall(), m_health.sound);
    m_clockRunning = true;
}

void Player::stopClock() {
    m_clockRunning = false;
    m_audio.stop();
}

void Player::moveSound() {
    for (auto& s : m_thread->takeSound()) m_audio.append(s.time, std::move(s.samples));
}

void Player::present(const FrameSet& f) {
    if (m_view) m_view->show(std::make_shared<Shown>(Shown{m_clip, f}));
    stabilize();
    m_position = f.time;
    emit positionChanged();
}

void Player::tick() {
    if (!m_clip) return;
    if (m_waitingFrame) {
        // The first frame after a seek is shown whatever its time.
        auto [waiting, ended] = m_thread->state();
        if (!waiting && !ended) return;
        const double wanted = m_position;
        int unused = 0;
        if (auto f = m_thread->take(wanted + 0.6 / m_clip->fps, unused)) present(*f);
        m_waitingFrame = false;
        if (!m_playing) {
            m_timer.stop();
            return;
        }
    }
    if (!m_playing) {
        m_timer.stop();
        return;
    }
    moveSound();
    if (!m_clockRunning) {
        // Let a few frames build up so playback starts smoothly.
        auto [waiting, ended] = m_thread->state();
        if (waiting < DecodeThread::kAhead - 1 && !ended) return;
        startClock(m_position);
    }
    if (m_health.sound && !m_clock.follow(m_audio.heard(), wall())) m_audio.skipTo(clock());

    const double now = clock();
    auto frame = m_thread->take(now, m_health.skipped);
    if (frame) {
        present(*frame);
        ++m_health.shown;
        // Decoding can't keep up: refill the queue and restart the clock from here, or sound would run away.
        if (now - frame->time > 0.25) {
            ++m_health.stalls;
            stopClock();
        } else if (m_health.sound && m_clock.hasSound()) {
            const double off = std::abs(m_audio.heard() - frame->time);
            m_health.soundOffset = std::max(m_health.soundOffset, off);
        }
        return;
    }
    if (auto [waiting, ended] = m_thread->state(); !waiting && ended) {
        m_playing = false;
        stopClock();
        m_timer.stop();
        emit playingChanged();
    }
}

}  // namespace e360
