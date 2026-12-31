#include "app/DecodeThread.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace e360 {

// How much more of a clip's sound has to be read before all of it up to some moment has come out.
static double late(const Stretch& s) { return (s.pace.plain() ? 0 : 0.1) + (s.clean.any() ? SoundCleaner::kDelay : 0); }

constexpr double kPrepareAhead = 2;  // seconds before the next stretch is needed at which it is opened

DecodeThread::DecodeThread(Opened opened) : m_opened(std::move(opened)) { start(); }

DecodeThread::~DecodeThread() {
    {
        std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    wait();
}

void DecodeThread::open(int job, Stretch stretch, bool anew) {
    std::lock_guard lock(m_mutex);
    m_open = OpenRequest{job, std::move(stretch), anew || (m_open && m_open->anew)};
    m_seek.reset();
    discard();
    m_wake.notify_all();
}

void DecodeThread::seek(Course course, double seconds, bool exact) {
    std::lock_guard lock(m_mutex);
    m_seek = SeekRequest{std::move(course), seconds, exact};
    discard();
    m_wake.notify_all();
}

bool DecodeThread::change(const Course& c) {
    std::lock_guard lock(m_mutex);
    if (m_open) return true;  // a seek follows
    const auto id = [](const std::optional<Stretch>& s) { return s ? s->id : 0; };
    // Whether what was planned for `was` still holds.
    const auto holds = [&](const Stretch& was, const std::optional<Stretch>& before) {
        return was.to == c.now.to && was.in == c.now.in && was.out == c.now.out && was.pace == c.now.pace && was.clean == c.now.clean &&
               (!was.in.both() || (was.from == c.now.from && id(before) == id(c.before)));
    };
    if (m_seek) {
        if (m_seek->course.now.id != c.now.id || !holds(m_seek->course.now, m_seek->course.before)) return false;
        m_seek->course = c;
        return true;
    }
    if (m_now.id == c.now.id) {
        if (!holds(m_now, m_before) || (m_now.out.both() && m_next && id(m_next) != id(c.next))) return false;
        m_before = c.before;
        m_next = c.next;
        m_wake.notify_all();
        return true;
    }
    return c.next && m_now.id == c.next->id;  // already in the next one, and that is still what follows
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

void DecodeThread::setLimits(int megabytes, int keepOpen) {
    std::lock_guard lock(m_mutex);
    m_megabytes = megabytes;
    m_keepOpen = size_t(std::max(0, keepOpen));
    m_wake.notify_all();
}

size_t DecodeThread::room() const {
    // More of them only on request: every change to the edit throws away those that wait.
    const size_t most = m_megabytes <= kMegabytes ? kAhead : kAhead * size_t(m_megabytes) / size_t(kMegabytes);
    if (m_frames.empty()) return most;
    int64_t bytes = 1;
    const auto add = [&](const FrameSet& f) {
        for (const auto& p : f.picture)
            if (p) bytes += int64_t(p->width()) * p->height() * (p->tenBit() ? 6 : 3) / 2;
    };
    add(m_frames.back().set);
    if (m_frames.back().beside) add(*m_frames.back().beside);
    // With fewer than three, playing would wait for every single frame.
    return std::clamp(size_t(int64_t(m_megabytes) * 1'000'000 / bytes), size_t(3), most);
}

size_t DecodeThread::depth() {
    std::lock_guard lock(m_mutex);
    return room();
}

bool DecodeThread::plenty() {
    std::lock_guard lock(m_mutex);
    return m_frames.size() + 1 >= std::min(room(), kAhead);
}

void DecodeThread::discard() {
    ++m_generation;
    m_frames.clear();
    m_sound.clear();
    m_done = false;
}

std::optional<FrameSet> DecodeThread::Feed::next() {
    std::optional<FrameSet> f;
    do {
        if (ahead) f = std::exchange(ahead, {});
        else f = over ? std::nullopt : source.reader->next();
        over = over || !f;
    } while (f && f->time < skipTo);
    skipTo = -1;
    return f;
}

const std::optional<FrameSet>& DecodeThread::Feed::at(double t) {
    const double close = t + 0.4 / source.info->fps;
    if (!ahead) ahead = next();
    while (ahead && (!held || ahead->time <= close)) {
        held = std::exchange(ahead, {});  // next() gives `ahead` first when it holds something
        ahead = next();
    }
    return held;
}

std::vector<int16_t> DecodeThread::Feed::takeSound(double& time) {
    auto samples = source.reader->takeAudio(time);
    if (!early.empty()) {
        early.insert(early.end(), samples.begin(), samples.end());
        samples = std::exchange(early, {});
        time = earlyTime;
    }
    if (!samples.empty()) soundTo = time + double(samples.size() / 2) / ClipReader::kAudioRate;
    return samples;
}

DecodeThread::Source DecodeThread::openSource(const Stretch& s, std::string& error) {
    ReaderOptions options;
    options.sphere.swapLenses = s.lensSwapped;
    options.keepOnCard = true;
    ReaderOptions first = options;
    if (s.light) first.lightOf = s.clip;
    Source out{s.file, s.lensSwapped, ClipReader::open(s.file, first, error), nullptr};
    // A light copy that is damaged or gone is no reason to show nothing.
    if (!out.reader && s.light) out.reader = ClipReader::open(s.clip, options, error);
    if (out.reader) out.info = std::make_shared<ClipInfo>(out.reader->info());
    return out;
}

// One that is open already, or a new one.
DecodeThread::Source DecodeThread::obtain(const Stretch& s, std::string& error) {
    for (size_t i = m_idle.size(); i-- > 0;)
        if (m_idle[i].fits(s)) {
            Source found = std::move(m_idle[i]);
            m_idle.erase(m_idle.begin() + ptrdiff_t(i));
            return found;
        }
    // More than a few open at once could be too much for the graphics card.
    while (m_idle.size() > m_keepOpen) m_idle.erase(m_idle.begin());
    return openSource(s, error);
}

void DecodeThread::rest(Feed& f) {
    if (f.source.reader) m_idle.push_back(std::move(f.source));
    f = {};
    // One more than that for now: a seek puts everything here first, and takes back what it needs.
    while (m_idle.size() > m_keepOpen + 1) m_idle.erase(m_idle.begin());
}

DecodeThread::Feed DecodeThread::prepare(const Stretch& s, int line) {
    Feed f;
    std::string unused;
    f.source = openSource(s, unused);
    const double from = std::max(0.0, s.pace.clip(soundOf(s).first()));
    if (!f.source.reader || !f.source.reader->seek(from, true)) return {};
    f.id = s.id;
    f.line = line;
    f.soundTo = from;
    f.ahead = f.source.reader->next();
    if (!f.ahead) return {};
    f.early = f.source.reader->takeAudio(f.earlyTime);
    return f;
}

void DecodeThread::prepareSoon(const Stretch& next) {
    if (m_coming.valid() && m_comingId == next.id) return;
    m_idle.clear();
    m_comingId = next.id;
    m_coming = std::async(std::launch::async, [next, line = ++m_lines] { return prepare(next, line); });
}

void DecodeThread::bringSide(const Stretch& s, double t, bool exact) {
    if (m_side.id == s.id) return;
    rest(m_side);
    if (exact && m_coming.valid() && m_comingId == s.id) {
        m_side = m_coming.get();
        m_side.id = s.id;  // also when it failed, so that it isn't tried for every frame
        return;
    }
    std::string unused;
    m_side.source = obtain(s, unused);
    m_side.id = s.id;
    m_side.line = ++m_lines;
    if (m_side.source.reader) t = std::min(t, m_side.source.info->duration - 1.2 / m_side.source.info->fps);
    m_side.soundTo = t = std::max(0.0, t);
    if (m_side.source.reader && !m_side.source.reader->seek(t, exact)) m_side.source = {};
}

SectionSound DecodeThread::soundOf(const Stretch& s) {
    return {s.from, s.to >= 0 ? s.pace.watched(s.to) : std::numeric_limits<double>::infinity(), s.in, s.out};
}

// Takes the sound that was read along with the pictures, and gives it its level and place.
void DecodeThread::hear(Feed& f, const Stretch& s, double shift, std::vector<Sound>& out, bool last) {
    double time = 0;
    auto samples = f.takeSound(time);
    if (s.clean.any()) {
        if (!f.cleaner) f.cleaner = std::make_unique<SoundCleaner>(s.clean);
        f.cleaner->push(samples, time);
        if (f.over) f.cleaner->finish();
        // Pictures come first while few are waiting; the sound catches up before playing starts.
        const bool wait = last || f.over || state().first >= std::min(depth(), kAhead) / 2;
        samples = f.cleaner->take(time, wait ? 0 : 1);
    }
    if (!s.pace.plain()) {
        if (!f.pacer) f.pacer.emplace(s.pace);
        samples = f.pacer->pace(std::move(samples), time, f.over);
    }
    soundOf(s).shape(samples, time);
    if (!samples.empty()) out.push_back({time + shift, std::move(samples), f.line, s.id});
}

void DecodeThread::run() {
    std::unique_lock lock(m_mutex);
    for (;;) {
        m_wake.wait(lock, [&] {
            return m_quit || m_open || m_seek || (m_main.source.reader && (m_done ? !ended() : m_frames.size() < room()));
        });
        if (m_quit) return;
        if (m_open) {
            const OpenRequest request = *std::exchange(m_open, {});
            m_done = true;
            m_next.reset();
            lock.unlock();
            std::string error;
            rest(m_side);
            rest(m_main);
            if (request.anew) {
                m_coming = {};
                m_comingId = 0;
                m_idle.clear();
            }
            m_main.source = obtain(request.stretch, error);
            m_opened(request.job, m_main.source.info, QString::fromStdString(error));
            lock.lock();
            continue;
        }
        const auto request = std::exchange(m_seek, {});
        if (request) {
            m_now = request->course.now;
            m_before = request->course.before;
            m_next = request->course.next;
            m_exact = request->exact;
            m_shift = 0;
            m_lastDue = -1e9;
            m_done = false;
        }
        const int generation = m_generation;
        const Stretch now = m_now;
        const std::optional<Stretch> before = m_before, next = m_next;
        const double shift = m_shift;
        const bool crossing = m_done, exact = m_exact;
        lock.unlock();

        if (request) {
            std::string unused;
            rest(m_side);
            rest(m_main);
            m_main.source = obtain(now, unused);
            m_main.id = now.id;
            m_main.line = ++m_lines;
            m_main.soundTo = request->seconds;
            if (!m_main.source.reader || !m_main.source.reader->seek(request->seconds, request->exact)) {
                lock.lock();
                if (generation == m_generation) {
                    m_done = true;
                    m_next.reset();
                }
                continue;
            }
        }
        const ClipInfo& info = *m_main.source.info;
        const double end = now.to >= 0 ? now.to : std::numeric_limits<double>::infinity();

        if (crossing) {
            const double after = shift + now.pace.watched(std::min(end, info.duration)) - next->from;
            const bool both = now.out.both();
            Feed coming;
            if (both) {
                bringSide(*next, next->from, true);
            } else {
                prepareSoon(*next);
                coming = m_coming.get();
            }
            lock.lock();
            if (generation != m_generation || !m_next || m_next->id != next->id) continue;
            m_next.reset();
            if (!(both ? m_side : coming).source.reader) continue;  // it can't be read, so playing ends here
            if (both) {
                // The two change places: the one that was playing now shows beside the other.
                std::swap(m_main, m_side);
                m_main.skipTo = next->from - 0.5 / m_main.source.info->fps;
            } else {
                rest(m_side);
                rest(m_main);
                m_main = std::move(coming);
            }
            m_before = now;
            m_now = *next;
            m_shift = after;
            m_done = false;
            continue;
        }

        auto frame = m_main.next();
        std::vector<Sound> sound;
        const bool over = !frame || frame->time >= end - 0.25 / info.fps;
        // A clip that was only split plays straight on.
        const bool sameClip = next && now.pace.plain() && next->pace.plain() && now.clean == next->clean && !now.out.both() && next->file == now.file && next->lensSwapped == now.lensSwapped &&
                              std::abs(next->from - now.to) < 0.5 / info.fps;
        const bool runsOn = frame && over && sameClip;
        if (sameClip && !runsOn) {
            Stretch whole = now;  // what lies past the cut is wanted too
            whole.to = -1;
            whole.out = {};
            hear(m_main, now.out.half > 0 ? now : whole, shift, sound);
        } else {
            hear(m_main, runsOn ? *next : now, shift, sound, over);
        }

        std::optional<FrameSet> beside;
        const double watched = frame ? now.pace.watched(frame->time) : 0, watchedEnd = now.pace.watched(std::min(end, info.duration));
        // Many times faster than filmed, most pictures would never be seen.
        const bool tooMany = !over && !now.pace.plain() && exact && watched + shift - m_lastDue < 1 / 75.0;
        if (!over && !tooMany) {
            const bool leaving = now.out.both() && next && watched > watchedEnd - now.out.half;
            const bool arriving = !leaving && now.in.both() && before && watched < now.from + now.in.half;
            if (leaving) m_main.held = frame;  // to hold on to when the clip has no more
            if (leaving || arriving) {
                const Stretch& other = leaving ? *next : *before;
                // From this one's watched time to the other's.
                const double offset = leaving ? other.from - watchedEnd : other.pace.watched(other.to) - now.from, t = other.pace.clip(watched + offset);
                bringSide(other, t, exact);
                if (m_side.source.reader) {
                    if (exact) m_side.at(t);
                    else if (!m_side.held) m_side.held = m_side.next();
                    beside = m_side.held;
                    hear(m_side, other, shift - offset, sound);
                }
            } else if (m_side.id) {
                // Sound is stored a little behind the pictures, so the last of it may still be to come.
                const double last = before ? before->pace.clip(soundOf(*before).last()) : 0;
                if (exact && before && m_side.id == before->id && m_side.source.reader && m_side.source.info->hasAudio && !m_side.over &&
                    m_side.soundTo < last + late(*before) && watched < now.from + now.in.half + 1) {
                    m_side.held = m_side.next();
                    hear(m_side, *before, shift - (before->pace.watched(before->to) - now.from), sound);
                } else {
                    rest(m_side);
                }
            }
        }
        const auto besideClip = beside ? m_side.source.info : nullptr;

        const bool done = !frame || !info.hasAudio || !exact || now.out.both() || m_main.soundTo >= end + late(now) || frame->time > end + 1;
        if (!sameClip && exact && next && frame && !m_side.id && watched > watchedEnd - now.out.half - kPrepareAhead)
            prepareSoon(*next);
        // It goes on beside the next one, from exactly here.
        if (over && now.out.both()) m_main.ahead = frame;

        lock.lock();
        if (generation != m_generation) continue;  // overtaken by another seek or clip
        if (tooMany) {
            // It has done its part by bringing its sound.
        } else if (!over) {
            m_lastDue = watched + shift;
            m_frames.push_back({std::move(*frame), shift, watched, now.id, m_main.source.info, std::move(beside), besideClip});
        } else if (runsOn && m_next && m_next->id == next->id) {
            m_before = now;
            m_now = *next;
            m_next.reset();
            m_main.id = next->id;
            m_frames.push_back({std::move(*frame), shift, watched, next->id, m_main.source.info, {}, nullptr});
        } else if (done) {
            m_done = true;
        }
        for (Sound& s : sound) m_sound.push_back(std::move(s));
    }
}

}  // namespace e360
