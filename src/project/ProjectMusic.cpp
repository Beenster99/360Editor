// Music on the timeline, the sound that was split from clips, and how loud each section is.
#include "project/Project.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kShortestMusic = 0.2, kLoudest = 2;

SoundSpan Project::musicReach(const Music& m) const {
    if (m.link) {
        const Pace pace = m.pace();
        const double length = m_library.facts(m.file).duration;
        return {pace.watched(0), length > 0 ? pace.watched(length) : m.from + m.seconds};
    }
    const auto& sound = m_sounds.entry(m).sound;
    return {0, sound ? sound->seconds() : 0};
}

double Project::musicLength(const Music& m) const {
    if (m.link) return std::clamp(musicReach(m).to - m.from, 0.0, m.seconds);
    const auto& sound = m_sounds.entry(m).sound;
    const double have = sound ? std::max(0.0, sound->seconds() - m.from) : 0;
    // Left alone, it stops with the video.
    return m.seconds < 0 ? std::min(have, std::max(0.0, timelineLength() - m.start)) : sound ? std::min(m.seconds, have) : m.seconds;
}

QVariantList Project::makeMusics() const {
    QVariantList out;
    const auto lanes = soundLanes();
    for (size_t i = 0; i < m_state.music.size(); ++i) {
        const Music& m = m_state.music[i];
        const auto& e = m_sounds.entry(m);
        const double length = musicLength(m);
        const SoundSpan reach = musicReach(m);
        out << QVariantMap{{"name", QFileInfo(m.file).completeBaseName()}, {"start", m.start}, {"seconds", std::max(length, kShortestMusic)}, {"from", m.from},
                           {"low", reach.from}, {"whole", reach.to - reach.from}, {"volume", m.volume}, {"fadeIn", m.fadeIn}, {"fadeOut", m.fadeOut},
                           {"problem", e.error}, {"reading", !e.known && !e.sound}, {"beat", m.beat}, {"beatRate", m.beatRate}, {"beatShift", m.beatShift},
                           {"link", m.link}, {"label", m.label}, {"row", lanes[i]}, {"track", m.track}, {"wind", m.clean.wind}, {"others", m.clean.others}};
    }
    return out;
}

// The row of each in its track: they share one, as long as they don't lie over each other.
std::vector<int> Project::soundLanes() const {
    std::vector<Lying> all;
    for (const Music& m : m_state.music) all.push_back({m.track, m.start, m.start + std::max(kShortestMusic, m.seconds < 0 ? musicLength(m) : m.seconds)});
    return rowsOf(all);
}

QVariantList Project::musicPeaks(int i, double from, double to, int count) const {
    QVariantList out;
    if (i < 0 || i >= int(m_state.music.size()) || count <= 0 || to <= from) return out;
    const auto& sound = m_sounds.entry(m_state.music[size_t(i)]).sound;
    if (!sound) return out;
    const auto& peaks = sound->peaks;
    const double step = (to - from) / count * SoundFile::kPeaksASecond, first = (from - double(sound->first) / SoundFile::kRate) * SoundFile::kPeaksASecond;
    out.reserve(count);
    for (int k = 0; k < count; ++k) {
        const auto a = size_t(std::clamp(first + k * step, 0.0, double(peaks.size()))), b = std::min(peaks.size(), std::max(first + k * step < 0 ? a : a + 1, size_t(std::max(0.0, first + (k + 1) * step))));
        int most = 0;
        for (size_t p = a; p < b; ++p) most = std::max(most, int(peaks[p]));
        out << most / 255.0;
    }
    return out;
}

void Project::selectMusic(int i) {
    i = i < 0 || i >= int(m_state.music.size()) ? -1 : i;
    if (i == m_music) return;
    m_music = i;
    if (i >= 0) m_title = -1;
    m_lastEdit.clear();
    emit changed();
}

// The sound of a clip is not in the media base, even when the same file is there as music.
bool Project::isUsed(const QString& file) const {
    return std::any_of(m_state.music.begin(), m_state.music.end(), [&](const Music& m) { return !m.link && m.file == file; });
}

QVariantList Project::makeSounds() const {
    QVariantList out;
    for (const QString& file : m_state.sounds) {
        Music plain;
        plain.file = file;
        const auto& e = m_sounds.entry(plain);
        const auto& b = m_sounds.brief(file);
        const bool used = isUsed(file);
        out << QVariantMap{{"file", file}, {"url", QUrl::fromLocalFile(file)}, {"name", QFileInfo(file).fileName()}, {"length", e.sound ? e.sound->seconds() : b.seconds}, {"used", used},
                           {"problem", e.error.isEmpty() ? b.error : e.error}, {"reading", !b.known},
                           {"current", m_music >= 0 && !previewing() && !m_state.music[size_t(m_music)].link && m_state.music[size_t(m_music)].file == file}};
    }
    return out;
}

void Project::showAdded() {
    if (previewing()) backToTimeline();
    selectMusic(int(m_state.music.size()) - 1);
}

void Project::removeSound(const QString& file) {
    if (isUsed(file)) return;
    editAll({}, [&](ProjectState& s) { s.sounds.removeAll(file); });
}

void Project::showSound(const QString& file) {
    int first = -1;
    for (int i = 0; i < int(m_state.music.size()); ++i)
        if (const Music& m = m_state.music[size_t(i)]; !m.link && m.file == file && (first < 0 || m.start < m_state.music[size_t(first)].start)) first = i;
    if (first < 0) return;
    if (previewing()) backToTimeline();
    const Music& m = m_state.music[size_t(first)];
    if (now() < m.start || now() >= m.start + musicLength(m)) goTo(m.start);
    selectMusic(first);
}

void Project::addMusic(const QList<QUrl>& files) {
    if (m_state.sections.empty()) return;
    editAll({}, [&](ProjectState& s) {
        for (const QUrl& f : files) {
            Music m;
            m.file = f.toLocalFile();
            if (m.file.isEmpty()) continue;
            // The first goes under the whole video. Another begins where the person is.
            if (std::any_of(s.music.begin(), s.music.end(), [](const Music& x) { return !x.link; })) m.start = previewing() ? std::min(m_back, timelineLength()) : now();
            m.track = freeTrack(s, TrackKind::Audio);
            s.music.push_back(m);
        }
    });
    showAdded();
}

void Project::addSound(const Music& sound) {
    if (m_state.sections.empty()) return;
    if (const Track* t = trackOf(m_state.tracks, sound.track); t && t->locked && t->kind == TrackKind::Audio) return void(emit refused(trackName(t->id)));
    const bool added = editAll({}, [&](ProjectState& s) {
        s.music.push_back(sound);
        const Track* t = trackOf(s.tracks, sound.track);
        if (!t || t->kind != TrackKind::Audio) s.music.back().track = freeTrack(s, TrackKind::Audio);
    });
    if (added) showAdded();
}

void Project::removeMusic(int i) {
    if (i < 0 || i >= int(m_state.music.size())) return;
    editAll({}, [&](ProjectState& s) { s.music.erase(s.music.begin() + i); });
    selectMusic(-1);
}

void Project::setMusic(int i, const QVariantMap& v) {
    if (i < 0 || i >= int(m_state.music.size())) return;
    editAll(QString("music %1 %2").arg(i).arg(v.keys().join(' ')), [&](ProjectState& s) {
        Music& m = s.music[size_t(i)];
        const auto number = [&](const char* name, double was, double low, double high) { return std::clamp(v.value(name, was).toDouble(), low, high); };
        const SoundSpan reach = musicReach(m);
        if (const Track* t = trackOf(s.tracks, v.value("track", 0).toInt()); t && t->kind == TrackKind::Audio && !t->locked) m.track = t->id;
        // A clip's sound may begin before the video does, where its picture was trimmed.
        if (!m.link || v.contains("start")) m.start = number("start", m.start, 0, std::max(0.0, timelineLength() - kShortestMusic));
        m.from = number("from", m.from, std::min(m.from, reach.from), std::max(m.from, reach.to - kShortestMusic));
        if (v.contains("seconds")) m.seconds = std::clamp(v["seconds"].toDouble(), kShortestMusic, std::max(kShortestMusic, reach.to - m.from));
        if (m.link) m.clean = {number("wind", m.clean.wind, 0, 1), number("others", m.clean.others, 0, 1)};
        m.volume = number("volume", m.volume, 0, kLoudest);
        m.fadeIn = number("fadeIn", m.fadeIn, 0, 10);
        m.fadeOut = number("fadeOut", m.fadeOut, 0, 10);
        m.beat = v.value("beat", m.beat).toBool();
        m.beatRate = std::clamp(v.value("beatRate", m.beatRate).toInt(), -1, 1);
        m.beatShift = std::clamp(v.value("beatShift", m.beatShift).toInt(), 0, 15);
    });
}

bool Project::canCutMusic(int i, double at) const {
    if (previewing() || i < 0 || i >= int(m_state.music.size())) return false;
    const Music& m = m_state.music[size_t(i)];
    return at > m.start + 0.02 && at < m.start + musicLength(m) - 0.02;
}

void Project::cutMusic(int i, double at) {
    if (!canCutMusic(i, at)) return;
    editAll({}, [&](ProjectState& s) {
        Music& m = s.music[size_t(i)];
        Music rest = m;
        const double length = musicLength(m);
        // Music that ends with the video goes on doing that.
        if (m.seconds >= 0) rest.seconds = length - (at - m.start);
        rest.start = at;
        rest.from += at - m.start;
        rest.fadeIn = 0;
        // The beat counts on from the start of the piece, which is now elsewhere.
        rest.beat = false;
        rest.beatRate = rest.beatShift = 0;
        m.seconds = at - m.start;
        m.fadeOut = 0;
        s.music.insert(s.music.begin() + i + 1, rest);
    });
    selectMusic(i + 1);
}

bool Project::canSplitSound(int i) const {
    if (previewing() || i < 0 || i >= sectionCount()) return false;
    const Section& s = m_state.sections[size_t(i)];
    const ClipFacts& f = m_library.facts(s.clip);
    return f.usable() && f.hasAudio && !soundLink(s);
}

void Project::splitSound(int i) {
    if (!canSplitSound(i)) return;
    const Section& s = m_state.sections[size_t(i)];
    Music m;
    m.file = s.clip;
    m.link = 1;
    for (const Section& x : m_state.sections) m.link = std::max(m.link, soundLink(x) + 1);
    for (const Music& x : m_state.music) m.link = std::max(m.link, x.link + 1);
    if (!s.speed.plain()) {
        m.speed = s.speed;
        m.paceFrom = s.trimStart;
        m.paceTo = endOf(s);
    }
    m.volume = volumeOf(s);
    m.clean = cleaningOf(s);
    // It is heard as before: while the section shows beside another, it also was, and it came and went with the picture.
    const SectionJob shows = job(i);
    const Joint in = shows.in, out = shows.out;
    const SoundSpan reach = musicReach(m);
    m.from = std::max(reach.from, s.trimStart - (in.both() ? in.half : 0));
    const double end = std::min(reach.to, s.trimStart + lengthOf(s) + (out.both() ? out.half : 0));
    m.start = startOf(i) + m.from - s.trimStart;
    m.seconds = std::max(kShortestMusic, end - m.from);
    m.fadeIn = in.both() ? 2 * in.half : in.half;
    m.fadeOut = out.both() ? 2 * out.half : out.half;
    editAll({}, [&](ProjectState& state) {
        state.sections[size_t(i)].settings["soundLink"] = m.link;
        // On a track of its own: the first where nothing lies in its way, or a new one. Music has the first track for itself.
        int track = 0;
        for (const Track& t : state.tracks) {
            if (t.kind != TrackKind::Audio || t.locked || t.hidden || track) continue;
            const auto clashes = [&](const Music& x) { return x.track == t.id && (!x.link || (x.start < m.start + m.seconds && x.start + x.seconds > m.start)); };
            const bool sounds = std::any_of(state.music.begin(), state.music.end(), [&](const Music& x) { return x.track == t.id; });
            if (sounds && std::none_of(state.music.begin(), state.music.end(), clashes)) track = t.id;
        }
        m.track = track ? track : e360::addTrack(state.tracks, TrackKind::Audio);
        state.music.push_back(m);
    });
    selectMusic(int(m_state.music.size()) - 1);
}

static void join(ProjectState& s, const std::function<bool(int link)>& which) {
    for (Section& x : s.sections)
        if (const int link = Project::soundLink(x); link && which(link)) x.settings.remove("soundLink");
    std::erase_if(s.music, [&](const Music& m) { return m.link && which(m.link); });
}

void Project::joinSound(int link) {
    if (link <= 0) return;
    if (editAll({}, [&](ProjectState& s) { join(s, [&](int l) { return l == link; }); })) selectMusic(-1);
}

void Project::forgetSplitSounds(ProjectState& s) {
    join(s, [](int) { return true; });
}

std::shared_ptr<const SoundFile> Project::soundOf(int i) const {
    return i < 0 || i >= int(m_state.music.size()) ? nullptr : m_sounds.entry(m_state.music[size_t(i)]).sound;
}

std::vector<MusicPiece> Project::musicPieces() const {
    std::vector<MusicPiece> pieces;
    const auto samples = [](double seconds) { return int64_t(std::llround(seconds * SoundFile::kRate)); };
    shots();
    std::vector<Music> all;
    for (const Music& m : m_state.music)
        if (const Track* t = trackOf(m_state.tracks, m.track); !t || !t->hidden) all.push_back(m);
    all.insert(all.end(), m_under.begin(), m_under.end());
    for (const Music& m : all) {
        const auto& sound = m_sounds.entry(m).sound;
        const double length = std::min(musicLength(m), timelineLength() - m.start);
        if (!sound || length <= 0) continue;
        // The fades give way to each other in a short piece.
        const double fit = std::min(1.0, length / std::max(1e-6, m.fadeIn + m.fadeOut));
        pieces.push_back({sound, samples(m.start), samples(m.from) - sound->first, samples(length), samples(m.fadeIn * fit), samples(m.fadeOut * fit), m.volume, m.file, m.link != 0});
    }
    return pieces;
}

SoundBed Project::soundBed() const {
    auto pieces = musicPieces();
    if (pieces.empty()) return {};
    return [pieces = std::move(pieces)](int64_t from, int32_t* sum, int64_t count) {
        for (const MusicPiece& p : pieces) p.add(from, sum, count);
    };
}

QStringList Project::unreadableMusic() const {
    QStringList out;
    for (const Music& m : m_state.music)
        if (!m_sounds.entry(m).error.isEmpty()) out << QFileInfo(m.file).fileName();
    return out;
}

double Project::volumeOf(const Section& s) const {
    return s.settings.value("muted", false).toBool() || soundLink(s) ? 0 : std::clamp(s.settings.value("volume", 1.0).toDouble(), 0.0, kLoudest);
}

SoundCleaning Project::cleaningOf(const Section& s) {
    if (s.settings.value("muted", false).toBool() || soundLink(s)) return {};
    const auto part = [&](const char* name) { const double v = s.settings.value(name).toDouble(); return v > 0 ? std::min(v, 1.0) : 0; };
    return {part("clean.wind"), part("clean.others")};
}

void Project::soundEverywhere() {
    const QVariant volume = setting("volume", 1.0), muted = setting("muted", false), wind = setting("clean.wind", 0.0), others = setting("clean.others", 0.0);
    editAll({}, [&](ProjectState& s) {
        for (Section& x : s.sections) {
            if (isEmpty(x) || isLocked(s, x.onTrack)) continue;
            x.settings["volume"] = volume;
            x.settings["muted"] = muted;
            x.settings["clean.wind"] = wind;
            x.settings["clean.others"] = others;
        }
    });
}

}  // namespace e360
