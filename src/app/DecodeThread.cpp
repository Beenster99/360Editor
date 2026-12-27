#include "app/DecodeThread.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace e360 {

constexpr double kPrepareAhead = 2;  // seconds before the end of a stretch at which the next one is opened

DecodeThread::DecodeThread(Opened opened) : m_opened(std::move(opened)) { start(); }

DecodeThread::~DecodeThread() {
    {
        std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    wait();
}

void DecodeThread::open(int job, Stretch stretch) {
    std::lock_guard lock(m_mutex);
    m_open = OpenRequest{job, std::move(stretch)};
    m_seek.reset();
    discard();
    m_wake.notify_all();
}

void DecodeThread::seek(Stretch stretch, std::optional<Stretch> next, double seconds, bool exact) {
    std::lock_guard lock(m_mutex);
    m_seek = SeekRequest{std::move(stretch), std::move(next), seconds, exact};
    discard();
    m_wake.notify_all();
}

bool DecodeThread::change(const Stretch& stretch, const std::optional<Stretch>& next) {
    std::lock_guard lock(m_mutex);
    if (m_open) return true;  // a seek follows
    if (m_seek) {
        if (m_seek->stretch.id != stretch.id || m_seek->stretch.to != stretch.to) return false;
        m_seek->next = next;
        return true;
    }
    if (m_now.id == stretch.id) {
        if (m_now.to != stretch.to) return false;
        m_next = next;
        m_wake.notify_all();
        return true;
    }
    return next && m_now.id == next->id;  // already in the next one, and that is still what follows
}

std::optional<DecodeThread::Frame> DecodeThread::take(double now, int& skipped) {
    std::lock_guard lock(m_mutex);
    std::optional<Frame> out;
    while (!m_frames.empty() && m_frames.front().due() <= now) {
        if (out) ++skipped;
        out = std::move(m_frames.front());
        m_frames.pop_front();
    }
    if (out) m_wake.notify_all();
    return out;
}

std::vector<DecodeThread::Sound> DecodeThread::takeSound() {
    std::lock_guard lock(m_mutex);
    return std::exchange(m_sound, {});
}

std::pair<size_t, bool> DecodeThread::state() {
    std::lock_guard lock(m_mutex);
    return {m_frames.size(), ended() && !m_seek};
}

void DecodeThread::discard() {
    ++m_generation;
    m_frames.clear();
    m_sound.clear();
    m_done = false;
}

DecodeThread::Source DecodeThread::openSource(const Stretch& s, std::string& error) {
    ReaderOptions options;
    options.sphere.swapLenses = s.lensSwapped;
    options.keepOnCard = true;
    Source out{s.file, s.lensSwapped, ClipReader::open(s.file, options, error), nullptr};
    if (out.reader) out.info = std::make_shared<ClipInfo>(out.reader->info());
    return out;
}

// Makes m_source the clip of this stretch.
bool DecodeThread::use(const Stretch& s, std::string& error) {
    if (m_source.fits(s)) return true;
    if (m_spare.fits(s)) {
        std::swap(m_source, m_spare);
        return true;
    }
    if (m_source.reader) m_spare = std::move(m_source);
    m_source = {};
    m_source = openSource(s, error);
    return m_source.reader != nullptr;
}

DecodeThread::Prepared DecodeThread::prepare(const Stretch& s) {
    Prepared p;
    std::string unused;
    p.source = openSource(s, unused);
    if (!p.source.reader || !p.source.reader->seek(s.from, true)) return p;
    p.frame = p.source.reader->next();
    p.samples = p.source.reader->takeAudio(p.soundTime);
    return p;
}

void DecodeThread::prepareSoon(const Stretch& next) {
    if (m_coming.valid() && m_comingId == next.id) return;
    m_spare = {};  // three clips open at once could be too much for the graphics card
    m_comingId = next.id;
    m_coming = std::async(std::launch::async, [next] { return prepare(next); });
}

void DecodeThread::cutSound(std::vector<int16_t>& samples, double time, double end) {
    if (!std::isfinite(end)) return;
    const auto keep = int64_t(std::llround((end - time) * ClipReader::kAudioRate));
    if (keep < int64_t(samples.size() / 2)) samples.resize(size_t(std::max<int64_t>(0, keep)) * 2);
}

void DecodeThread::run() {
    std::unique_lock lock(m_mutex);
    for (;;) {
        m_wake.wait(lock, [&] {
            return m_quit || m_open || m_seek || (m_source.reader && (m_done ? !ended() : m_frames.size() < kAhead));
        });
        if (m_quit) return;
        if (m_open) {
            const OpenRequest request = *std::exchange(m_open, {});
            m_done = true;
            m_next.reset();
            lock.unlock();
            std::string error;
            use(request.stretch, error);
            m_opened(request.job, m_source.info, QString::fromStdString(error));
            lock.lock();
            continue;
        }
        const auto request = std::exchange(m_seek, {});
        if (request) {
            m_now = request->stretch;
            m_next = request->next;
            m_exact = request->exact;
            m_shift = 0;
            m_done = false;
        }
        const int generation = m_generation;
        const Stretch now = m_now;
        const std::optional<Stretch> next = m_next;
        const double shift = m_shift;
        const bool crossing = m_done, exact = m_exact;
        lock.unlock();

        if (request) {
            std::string unused;
            const bool usable = use(now, unused) && m_source.reader->seek(request->seconds, request->exact);
            m_soundTo = request->seconds;
            if (!usable) {
                lock.lock();
                if (generation == m_generation) {
                    m_done = true;
                    m_next.reset();
                }
                continue;
            }
        }
        const double end = now.to >= 0 ? now.to : std::numeric_limits<double>::infinity();

        if (crossing) {
            prepareSoon(*next);
            Prepared p = m_coming.get();
            const double stop = next->to >= 0 ? next->to : std::numeric_limits<double>::infinity();
            const double after = shift + (now.to >= 0 ? std::min(now.to, m_source.info->duration) : m_source.info->duration) - next->from;
            lock.lock();
            if (generation != m_generation || !m_next || m_next->id != next->id) continue;
            m_next.reset();
            if (!p.frame) continue;  // it can't be read, so playing ends here
            m_spare = std::move(m_source);
            m_source = std::move(p.source);
            m_now = *next;
            m_shift = after;
            m_done = false;
            m_soundTo = p.samples.empty() ? next->from : p.soundTime + double(p.samples.size() / 2) / ClipReader::kAudioRate;
            m_frames.push_back({std::move(*p.frame), after, next->id, m_source.info});
            cutSound(p.samples, p.soundTime, stop);
            if (!p.samples.empty()) m_sound.push_back({p.soundTime + after, std::move(p.samples)});
            continue;
        }

        const ClipInfo& info = *m_source.info;
        auto frame = m_source.reader->next();
        double soundTime = 0;
        auto samples = m_source.reader->takeAudio(soundTime);
        if (!samples.empty()) m_soundTo = soundTime + double(samples.size() / 2) / ClipReader::kAudioRate;
        const bool over = !frame || frame->time >= end - 0.25 / info.fps;
        // A clip that was only split plays straight on.
        const bool runsOn = frame && over && next && next->file == now.file && next->lensSwapped == now.lensSwapped &&
                            std::abs(next->from - now.to) < 0.5 / info.fps;
        // Sound is stored a little behind the pictures, so what belongs to the last of them may still be to come.
        const bool done = !frame || !info.hasAudio || !exact || m_soundTo >= end || frame->time > end + 1;
        if (!runsOn && !(next && next->file == now.file && std::abs(next->from - now.to) < 0.5 / info.fps)) {
            cutSound(samples, soundTime, end);
            if (exact && next && frame && frame->time > std::min(end, info.duration) - kPrepareAhead) prepareSoon(*next);
        }

        lock.lock();
        if (generation != m_generation) continue;  // overtaken by another seek or clip
        if (!over) {
            m_frames.push_back({std::move(*frame), shift, now.id, m_source.info});
        } else if (runsOn && m_next && m_next->id == next->id) {
            m_now = *next;
            m_next.reset();
            m_frames.push_back({std::move(*frame), shift, next->id, m_source.info});
        } else if (done) {
            m_done = true;
        }
        if (!samples.empty()) m_sound.push_back({soundTime + shift, std::move(samples)});
    }
}

}  // namespace e360
