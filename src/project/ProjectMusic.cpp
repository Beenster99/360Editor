// Music on the timeline, and how loud each section is.
#include "project/Project.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kShortestMusic = 0.2, kLoudest = 2;

double Project::musicLength(const Music& m) const {
    const auto& sound = m_sounds.entry(m.file).sound;
    const double have = sound ? std::max(0.0, sound->seconds() - m.from) : 0;
    // Left alone, it stops with the video.
    return m.seconds < 0 ? std::min(have, std::max(0.0, timelineLength() - m.start)) : sound ? std::min(m.seconds, have) : m.seconds;
}

QVariantList Project::makeMusics() const {
    QVariantList out;
    for (const Music& m : m_state.music) {
        const auto& e = m_sounds.entry(m.file);
        const double length = musicLength(m);
        out << QVariantMap{{"name", QFileInfo(m.file).completeBaseName()}, {"start", m.start}, {"seconds", std::max(length, kShortestMusic)}, {"from", m.from},
                           {"whole", e.sound ? e.sound->seconds() : 0.0}, {"volume", m.volume}, {"fadeIn", m.fadeIn}, {"fadeOut", m.fadeOut},
                           {"problem", e.error}, {"reading", !e.known}, {"beat", m.beat}, {"beatRate", m.beatRate}, {"beatShift", m.beatShift}};
    }
    return out;
}

QVariantList Project::musicPeaks(int i, double from, double to, int count) const {
    QVariantList out;
    if (i < 0 || i >= int(m_state.music.size()) || count <= 0 || to <= from) return out;
    const auto& sound = m_sounds.entry(m_state.music[size_t(i)].file).sound;
    if (!sound) return out;
    const auto& peaks = sound->peaks;
    const double step = (to - from) / count * SoundFile::kPeaksASecond, first = from * SoundFile::kPeaksASecond;
    out.reserve(count);
    for (int k = 0; k < count; ++k) {
        const auto a = size_t(std::clamp(first + k * step, 0.0, double(peaks.size()))), b = std::min(peaks.size(), std::max(a + 1, size_t(std::max(0.0, first + (k + 1) * step))));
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

QVariantList Project::makeSounds() const {
    QVariantList out;
    for (const QString& file : m_state.sounds) {
        const auto& e = m_sounds.entry(file);
        const auto& b = m_sounds.brief(file);
        const bool used = std::any_of(m_state.music.begin(), m_state.music.end(), [&](const Music& m) { return m.file == file; });
        out << QVariantMap{{"file", file}, {"url", QUrl::fromLocalFile(file)}, {"name", QFileInfo(file).fileName()}, {"length", e.sound ? e.sound->seconds() : b.seconds}, {"used", used},
                           {"problem", e.error.isEmpty() ? b.error : e.error}, {"reading", !b.known},
                           {"current", m_music >= 0 && !previewing() && m_state.music[size_t(m_music)].file == file}};
    }
    return out;
}

void Project::showAdded() {
    if (previewing()) backToTimeline();
    selectMusic(int(m_state.music.size()) - 1);
}

void Project::removeSound(const QString& file) {
    if (std::any_of(m_state.music.begin(), m_state.music.end(), [&](const Music& m) { return m.file == file; })) return;
    editAll({}, [&](ProjectState& s) { s.sounds.removeAll(file); });
}

void Project::showSound(const QString& file) {
    int first = -1;
    for (int i = 0; i < int(m_state.music.size()); ++i)
        if (m_state.music[size_t(i)].file == file && (first < 0 || m_state.music[size_t(i)].start < m_state.music[size_t(first)].start)) first = i;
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
            if (!s.music.empty()) m.start = previewing() ? std::min(m_back, timelineLength()) : now();
            s.music.push_back(m);
        }
    });
    showAdded();
}

void Project::addSound(const Music& sound) {
    if (m_state.sections.empty()) return;
    editAll({}, [&](ProjectState& s) { s.music.push_back(sound); });
    showAdded();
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
        const auto& sound = m_sounds.entry(m.file).sound;
        const double whole = sound ? sound->seconds() : 0;
        m.start = number("start", m.start, 0, std::max(0.0, timelineLength() - kShortestMusic));
        m.from = number("from", m.from, 0, std::max(m.from, whole - kShortestMusic));
        if (v.contains("seconds")) m.seconds = std::clamp(v["seconds"].toDouble(), kShortestMusic, std::max(kShortestMusic, whole - m.from));
        m.volume = number("volume", m.volume, 0, kLoudest);
        m.fadeIn = number("fadeIn", m.fadeIn, 0, 10);
        m.fadeOut = number("fadeOut", m.fadeOut, 0, 10);
        m.beat = v.value("beat", m.beat).toBool();
        m.beatRate = std::clamp(v.value("beatRate", m.beatRate).toInt(), -1, 1);
        m.beatShift = std::clamp(v.value("beatShift", m.beatShift).toInt(), 0, 15);
    });
}

std::shared_ptr<const SoundFile> Project::soundOf(int i) const {
    return i < 0 || i >= int(m_state.music.size()) ? nullptr : m_sounds.entry(m_state.music[size_t(i)].file).sound;
}

std::vector<MusicPiece> Project::musicPieces() const {
    std::vector<MusicPiece> pieces;
    const auto samples = [](double seconds) { return int64_t(std::llround(seconds * SoundFile::kRate)); };
    for (const Music& m : m_state.music) {
        const auto& sound = m_sounds.entry(m.file).sound;
        const double length = std::min(musicLength(m), timelineLength() - m.start);
        if (!sound || length <= 0) continue;
        // The fades give way to each other in a short piece.
        const double fit = std::min(1.0, length / std::max(1e-6, m.fadeIn + m.fadeOut));
        pieces.push_back({sound, samples(m.start), samples(m.from), samples(length), samples(m.fadeIn * fit), samples(m.fadeOut * fit), m.volume, m.file});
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
        if (!m_sounds.entry(m.file).error.isEmpty()) out << QFileInfo(m.file).fileName();
    return out;
}

double Project::volumeOf(const Section& s) const {
    return s.settings.value("muted", false).toBool() ? 0 : std::clamp(s.settings.value("volume", 1.0).toDouble(), 0.0, kLoudest);
}

SoundCleaning Project::cleaningOf(const Section& s) {
    if (s.settings.value("muted", false).toBool()) return {};
    const auto part = [&](const char* name) { const double v = s.settings.value(name).toDouble(); return v > 0 ? std::min(v, 1.0) : 0; };
    return {part("clean.wind"), part("clean.others")};
}

void Project::soundEverywhere() {
    const QVariant volume = setting("volume", 1.0), muted = setting("muted", false), wind = setting("clean.wind", 0.0), others = setting("clean.others", 0.0);
    editAll({}, [&](ProjectState& s) {
        for (Section& x : s.sections) {
            x.settings["volume"] = volume;
            x.settings["muted"] = muted;
            x.settings["clean.wind"] = wind;
            x.settings["clean.others"] = others;
        }
    });
}

}  // namespace e360
