#include "app/Player.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <limits>

namespace e360 {

namespace {
QString toQString(const std::filesystem::path& p) { return QString::fromStdU16String(p.u16string()); }
std::filesystem::path toPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }
}  // namespace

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
    connect(this, &Player::playingChanged, this, [this] { if (m_filesChanged) filesChanged(); }, Qt::QueuedConnection);
}

Player::~Player() {
    m_motionPool.clear();
    m_motionPool.waitForDone();
    m_thread.reset();
}

void Player::setView(SphereView* v) {
    if (m_view == v) return;
    m_view = v;
    emit viewChanged();
}

QString Player::title() const { return QFileInfo(toQString(m_path)).fileName(); }

QString Player::summary() const {
    if (!m_clip) return {};
    const ClipInfo& c = *m_clip;
    if (c.photo) return tr("%1 · %2 × %3").arg(is360() ? tr("360 photo") : tr("Photo")).arg(c.width).arg(c.height);
    QString kind = tr("Video");
    if (c.projection == Projection::Equirect) kind = tr("360 panorama");
    if (c.sphere) kind = QString::fromUtf8(cameraModelName(c.sphere->camera));
    const bool pair = c.sphere && !c.sphere->sideBySide;
    return tr("%1 · %2%3 × %4 · %5 fps%6")
        .arg(kind, pair ? QStringLiteral("2 × ") : QString())
        .arg(c.width)
        .arg(c.height)
        .arg(QString::number(c.fps, 'g', 4), m_clip->light ? tr(" · light copy") : usingProxy() ? tr(" · preview file") : QString());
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
    if (const Motion* m = motionOf(m_path); m && m->stabilizer)
        for (const auto& n : m->stabilizer->notes()) out << QString::fromStdString(n);
    else if (m && !m->note.isEmpty()) out << tr("No motion data: %1").arg(m->note);
    return out;
}

void Player::open(const QUrl& file, bool lensSwapped, double at) {
    m_motionPool.clear();
    m_motions.clear();
    m_preferProxy = false;
    m_path.clear();
    if (m_view) m_view->resetView();
    show(file.toLocalFile(), lensSwapped, at);
}

void Player::close() {
    pause();
    stopClock();
    clearSound();
    m_timer.stop();
    m_motionPool.clear();
    m_motions.clear();
    ++m_job;  // an answer still on its way is no longer wanted
    m_loading = m_waitingFrame = m_stale = false;
    m_clip.reset();
    m_path.clear();
    m_proxy.reset();
    m_preferProxy = m_lensSwapped = false;
    m_now = {};
    m_before.reset();
    m_next.reset();
    m_beside.reset();
    m_error.clear();
    m_position = m_shift = 0;
    if (m_view) {
        m_view->show(nullptr);
        m_view->resetView();
    }
    emit clipChanged();
    emit stabilizeChanged();
    emit positionChanged();
}

void Player::show(const QString& clip, bool lensSwapped, double at, bool scrubbing) {
    const auto path = toPath(clip);
    if (path == m_path && lensSwapped == m_lensSwapped && (m_clip || m_loading)) return seek(at, scrubbing);
    m_path = path;
    m_proxy = findProxy(m_path);
    m_lensSwapped = lensSwapped;
    m_now = {};
    m_now.to = -1;
    m_before.reset();
    m_next.reset();
    emit stabilizeChanged();
    reopen(at);
}

Stretch Player::stretch(const std::filesystem::path& clip, bool lensSwapped, double from, double to, const Pace& pace) {
    Stretch s{++m_stretches, clip, clip, false, lensSwapped, from, to, {}, {}, pace};
    if (const auto light = m_findLight ? m_findLight(clip) : std::filesystem::path(); !light.empty()) {
        s.file = light;
        s.light = true;
    } else if (m_preferProxy)
        if (const auto proxy = findProxy(clip)) s.file = *proxy;
    return s;
}

void Player::setCourse(const Part& part, const std::optional<Part>& before, const std::optional<Part>& next) {
    if (toPath(part.clip) != m_path) return;  // comes again when that clip is here
    // A neighbour that hasn't changed keeps its number, so that nothing is read again.
    const auto keep = [&](const std::optional<Part>& p, std::optional<Stretch>& mine) {
        std::optional<Stretch> s;
        if (p) {
            s = stretch(toPath(p->clip), p->lensSwapped, p->from, p->to, Pace(p->from, p->to, p->speed));
            s->in = p->in;
            s->out = p->out;
            s->clean = p->clean;
            if (mine && mine->samePart(*s)) s = mine;
            s->at = p->at;
            s->volume = p->volume;
        }
        const bool changed = (s ? s->id : 0) != (mine ? mine->id : 0);
        mine = s;
        return changed;
    };
    const bool moved = keep(before, m_before) | keep(next, m_next);
    Stretch now = m_now;
    now.from = part.from;
    now.to = part.to;
    now.in = part.in;
    now.out = part.out;
    now.pace = Pace(part.from, part.to, part.speed);
    now.clean = part.clean;
    now.at = m_now.at = part.at;
    now.volume = m_now.volume = part.volume;
    if (now.samePart(m_now) && !moved) return;
    const auto beside = [&](const Stretch& s) {
        const double at = s.pace.watched(m_position);
        return (s.in.half > 0 && at < s.from + s.in.half) || (s.out.half > 0 && at > s.pace.watched(s.to) - s.out.half);
    };
    const bool mixed = beside(now) || beside(m_now);
    m_now = now;
    if (m_loading) return;
    if (m_thread->change({m_now, m_before, m_next}) && !(mixed && !m_playing)) return;
    m_stale = true;
    if (m_playing || mixed) seek(m_position);
}

void Player::filesChanged() {
    if (m_path.empty()) return;
    m_filesChanged = false;
    const auto same = [this](const Stretch& s) { return stretch(s.clip, s.lensSwapped, s.from, s.to).file == s.file; };
    if (same(m_now) && (!m_before || same(*m_before)) && (!m_next || same(*m_next))) return;
    m_filesChanged = m_playing;
    if (m_playing) return;
    const bool play = m_playWhenOpen;
    reopen(m_position, true);
    m_playWhenOpen = play;
}

void Player::readAgain() {
    if (!m_path.empty()) reopen(m_position, true);
}

void Player::setLimits(int megabytes, int keepOpen) { m_thread->setLimits(megabytes, keepOpen); }

void Player::reopen(double at, bool anew) {
    pause();
    m_filesChanged = false;
    stopClock();
    clearSound();
    m_loading = true;
    m_error.clear();
    m_position = m_reopenAt = at;
    // The same parts again, but from other files.
    const auto again = [this](Stretch& s, const std::filesystem::path& clip, bool swapped) {
        Stretch fresh = stretch(clip, swapped, s.from, s.to, s.pace);
        fresh.in = s.in;
        fresh.out = s.out;
        fresh.at = s.at;
        fresh.volume = s.volume;
        fresh.clean = s.clean;
        s = fresh;
    };
    again(m_now, m_path, m_lensSwapped);
    for (auto* s : {&m_before, &m_next})
        if (*s) again(**s, (*s)->clip, (*s)->lensSwapped);
    m_thread->open(++m_job, m_now, anew);
    emit clipChanged();
}

void Player::onOpened(int job, std::shared_ptr<const ClipInfo> clip, const QString& error) {
    if (job != m_job) return;
    m_loading = false;
    m_clip = std::move(clip);
    m_error = error;
    if (!m_clip && m_view) m_view->show(nullptr);
    m_position = m_clip ? std::clamp(m_reopenAt, 0.0, m_clip->duration) : 0;
    m_health = {};
    if (m_view) m_view->routes()->direct = m_view->routes()->memory = 0;
    if (m_clip && m_clip->sphere) readMotion(m_path, m_clip->sphere->camera, true);
    const bool play = std::exchange(m_playWhenOpen, false);
    emit clipChanged();
    emit positionChanged();
    if (m_clip && !m_loading) {
        seek(m_reopenAt);
        if (play) this->play();
    }
}

const Player::Motion* Player::motionOf(const std::filesystem::path& clip) const {
    const auto it = m_motions.find(clip);
    return it == m_motions.end() ? nullptr : &it->second;
}

QString Player::motion() const {
    const Motion* m = motionOf(m_path);
    return !m ? "none" : !m->read ? "reading" : m->stabilizer ? "ready" : "none";
}

std::shared_ptr<const Stabilizer> Player::stabilizerFor(const std::filesystem::path& clip) const {
    const Motion* m = motionOf(clip);
    return m ? m->stabilizer : nullptr;
}

bool Player::motionRead(const std::filesystem::path& clip) const {
    const Motion* m = motionOf(clip);
    return m && m->read;
}

// Runs beside playback, because a long clip takes seconds. The preview file shares its clip's motion.
void Player::readMotion(const std::filesystem::path& clip, CameraModel camera, bool urgent) {
    if (motionOf(clip)) return;
    m_motions[clip];
    emit stabilizeChanged();
    m_motionPool.setMaxThreadCount(1);
    m_motionPool.start([this, clip, camera] {
        std::string error;
        auto s = Stabilizer::load(clip, camera, error);
        QMetaObject::invokeMethod(this, [this, clip, s, error] {
            const auto it = m_motions.find(clip);
            if (it == m_motions.end() || it->second.read) return;  // another project was opened meanwhile
            it->second = {s, QString::fromStdString(error), true};
            if (clip == m_path) stabilize();
            emit stabilizeChanged();
            emit detailsChanged();
        }, Qt::QueuedConnection);
    }, urgent ? 1 : 0);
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
    if (shown && shown->clip != m_clip) return;  // still the clip before; present() comes back here
    const auto stabilizer = this->stabilizer();
    m_view->setBodyFromView(stabilizer && shown ? stabilizer->bodyFromView(shown->frames.time, m_stabilize) : kNoRotation);
}

void Player::setUsingProxy(bool on) {
    if (on == usingProxy() || (on && !m_proxy)) return;
    m_preferProxy = on;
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
    if (m_loading) m_playWhenOpen = true;
    if (!m_clip || m_playing || m_loading) return;
    if (m_now.to < 0 && !m_next && m_position >= m_clip->duration - 1.5 / m_clip->fps) seek(0);
    else if (m_stale) seek(m_position);
    m_playing = true;
    m_timer.start();
    emit playingChanged();
}

void Player::pause() {
    m_playWhenOpen = false;
    if (!m_playing) return;
    m_playing = false;
    stopClock();
    emit playingChanged();
}

void Player::seek(double seconds, bool scrubbing) {
    if (m_loading) {
        m_position = m_reopenAt = std::max(0.0, seconds);
        emit positionChanged();
        return;
    }
    if (!m_clip) return;
    seconds = std::clamp(seconds, 0.0, m_clip->duration);
    stopClock();
    clearSound();
    m_shift = 0;
    m_stale = false;
    // Someone may look at what lies beyond the end of the part. From there, only the clip itself goes on.
    if (m_now.to >= 0 && seconds > m_now.to - 0.5 / m_clip->fps) {
        Stretch beyond = m_now;
        beyond.to = -1;
        beyond.out = {};
        m_thread->seek({beyond, m_before, {}}, seconds, !scrubbing);
        m_stale = true;
    } else {
        m_thread->seek({m_now, m_before, m_next}, seconds, !scrubbing);
    }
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
    addMusic(from);
    m_health.sound = (m_clip->hasAudio || m_next || (m_music && m_now.at >= 0)) && m_audio.start(from);
    m_clock.start(from, wall(), m_health.sound);
    m_clockRunning = true;
}

void Player::stopClock() {
    m_clockRunning = false;
    m_audio.stop();
}

void Player::moveSound() {
    for (auto& s : m_thread->takeSound()) {
        // The volume comes in here, close to the speakers, so that a change is heard at once.
        double volume = m_now.volume;
        for (const auto* other : {&m_before, &m_next})
            if (*other && (*other)->id == s.stretch) volume = (*other)->volume;
        if (volume != 1)
            for (int16_t& v : s.samples) v = louder(v, volume);
        m_audio.append(s.due, std::move(s.samples), s.line);
    }
}

void Player::clearSound() {
    m_audio.clear();
    m_musicTo = std::numeric_limits<int64_t>::min();
}

// Keeps the music a little ahead of what is heard. `from` is in playing time.
void Player::addMusic(double from) {
    constexpr double kAhead = 0.4;
    constexpr int64_t kLeast = 2048;
    if (!m_music || m_now.at < 0) return;
    const auto samples = [](double seconds) { return int64_t(std::llround(seconds * SoundFile::kRate)); };
    const int64_t first = std::max(m_musicTo, samples(from)), count = samples(from + kAhead) - first;
    if (count < kLeast) return;
    std::vector<int32_t> sum(size_t(count) * 2);
    m_music(first + samples(m_now.at - m_now.from - m_shift), sum.data(), count);
    std::vector<int16_t> out(sum.size());
    for (size_t i = 0; i < sum.size(); ++i) out[i] = int16_t(std::clamp(sum[i], -32768, 32767));
    m_audio.append(double(first) / SoundFile::kRate, std::move(out), -1);
    m_musicTo = first + count;
}

// The next part takes over. Everyone hears of it before its first picture is drawn.
void Player::cross(const DecodeThread::Frame& f) {
    if (!m_next || m_next->id != f.stretch) return;
    m_before = m_now;
    m_now = *std::exchange(m_next, {});
    m_shift = f.shift;
    m_clip = f.clip;
    m_path = m_now.clip;
    m_position = f.set.time;
    m_lensSwapped = m_now.lensSwapped;
    m_proxy = findProxy(m_path);
    if (m_clip->sphere) readMotion(m_path, m_clip->sphere->camera, true);
    emit crossed();
    emit stabilizeChanged();
    emit clipChanged();
}

void Player::present(const FrameSet& f, std::shared_ptr<const Shown> beside) {
    m_beside = std::move(beside);
    if (m_view) {
        const bool other = !m_view->shown() || m_view->shown()->clip != m_clip;
        m_view->show(std::make_shared<Shown>(Shown{m_clip, f}));
        if (other) emit clipShown();
    }
    stabilize();
    m_position = f.time;
    emit positionChanged();
    emit presented();
}

static std::shared_ptr<const Shown> besideOf(const DecodeThread::Frame& f) {
    return f.beside ? std::make_shared<Shown>(Shown{f.besideClip, *f.beside}) : nullptr;
}

void Player::tick() {
    if (!m_clip) return;
    if (m_waitingFrame) {
        // The first frame after a seek is shown whatever its time.
        auto [waiting, ended] = m_thread->state();
        if (!waiting && !ended) return;
        const double wanted = m_position;
        int unused = 0;
        if (auto f = m_thread->take(m_now.pace.watched(wanted + 0.6 / m_clip->fps), unused)) {
            cross(*f);
            present(f->set, besideOf(*f));
        }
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
        if (!m_thread->plenty() && !ended) return;
        startClock(m_now.pace.watched(m_position) + m_shift);
    }
    if (m_health.sound && !m_clock.follow(m_audio.heard(), wall())) m_audio.skipTo(clock());

    const double now = clock();
    addMusic(now);
    auto frame = m_thread->take(now, m_health.skipped);
    if (frame) {
        cross(*frame);
        present(frame->set, besideOf(*frame));
        ++m_health.shown;
        // Decoding can't keep up: refill the queue and restart the clock from here, or sound would run away.
        if (now - frame->due() > 0.25) {
            ++m_health.stalls;
            stopClock();
        } else if (m_health.sound && m_clock.hasSound()) {
            const double off = std::abs(m_audio.heard() - frame->due());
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
