#include "project/Music.h"

#include "media/SoundPacer.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace e360 {

void MusicPiece::add(int64_t first, int32_t* sum, int64_t count) const {
    if (!sound || volume <= 0) return;
    const int64_t have = std::min(length, sound->length() - from);
    for (int64_t i = std::max({first, at, at - from}); i < std::min(first + count, at + have); ++i) {
        const int64_t in = i - at, left = have - in;
        double level = volume;
        if (in < fadeIn) level *= double(in) / double(fadeIn);
        if (left < fadeOut) level *= double(left) / double(fadeOut);
        for (int64_t c = 0; c < 2; ++c) sum[(i - first) * 2 + c] += int32_t(std::lround(sound->samples[size_t((from + in) * 2 + c)] * level));
    }
}

QString Music::key() const {
    if (!link) return file;
    QStringList how{file};
    for (double v : {speed.start, speed.end, paceFrom, paceTo, clean.wind, clean.others}) how << QString::number(v, 'g', 12);
    return how.join('\n');
}

// The sound of part of a clip as it is to be heard, in watched time.
static std::shared_ptr<const SoundFile> clipSound(const Music& m, const SoundSpan& span, const std::atomic<bool>& cancel, std::string& error) {
    auto sound = SoundFile::readClip(std::filesystem::path(m.file.toStdU16String()), span, cancel, error);
    if (!sound || sound->samples.empty()) return sound;
    double time = double(sound->first) / SoundFile::kRate;
    bool changed = false;
    if (m.clean.any()) {
        SoundCleaner cleaner(m.clean);
        std::vector<int16_t> cleaned;
        cleaned.reserve(sound->samples.size());
        double at = 0;
        const auto take = [&](double behind) { const auto more = cleaner.take(at, behind); cleaned.insert(cleaned.end(), more.begin(), more.end()); };
        for (size_t i = 0, step = size_t(SoundFile::kRate) * 2; i < sound->samples.size() && !cancel; i += step) {
            const auto from = sound->samples.begin() + ptrdiff_t(i);
            cleaner.push({from, from + ptrdiff_t(std::min(step, sound->samples.size() - i))}, time + double(i / 2) / SoundFile::kRate);
            take(1);
        }
        if (cancel) return nullptr;
        cleaner.finish();
        take(0);
        sound->samples = std::move(cleaned);
        changed = true;
    }
    if (!m.speed.plain()) {
        sound->samples = SoundPacer(m.pace()).pace(std::move(sound->samples), time, true);
        sound->first = std::llround(time * SoundFile::kRate);
        changed = true;
    }
    if (changed) sound->findPeaks();
    return sound;
}

SoundLibrary::SoundLibrary(QObject* parent) : QObject(parent) { m_pool.setMaxThreadCount(2); }

SoundLibrary::~SoundLibrary() {
    for (auto& [key, e] : m_entries)
        if (e.stop) *e.stop = true;
    m_pool.clear();
    m_pool.waitForDone();
}

const SoundLibrary::Entry& SoundLibrary::entry(const Music& music) const {
    static const Entry none;
    const auto it = m_entries.find(music.key());
    return it == m_entries.end() ? none : it->second;
}

const SoundLibrary::Brief& SoundLibrary::brief(const QString& file) const {
    static const Brief none;
    const auto it = m_briefs.find(file);
    return it == m_briefs.end() ? none : it->second;
}

void SoundLibrary::keep(const std::vector<Wanted>& all, const QStringList& others) {
    std::erase_if(m_briefs, [&](const auto& b) { return !others.contains(b.first); });
    for (const QString& file : others) {
        if (!m_briefs.try_emplace(file).second) continue;
        // Before any whole file that waits: this is quick.
        m_pool.start([this, file] {
            std::string error;
            const double seconds = SoundFile::secondsOf(std::filesystem::path(file.toStdU16String()), error);
            QMetaObject::invokeMethod(this, [this, file, seconds, error] {
                const auto it = m_briefs.find(file);
                if (it == m_briefs.end() || it->second.known) return;
                it->second = {true, QString::fromStdString(error), seconds};
                emit changed();
            }, Qt::QueuedConnection);
        }, 1);
    }
    std::map<QString, Wanted> wanted;
    for (const Wanted& w : all) {
        const auto [it, fresh] = wanted.try_emplace(w.music.key(), w);
        if (!fresh && w.need) it->second.need = SoundSpan{std::min(it->second.need->from, w.need->from), std::max(it->second.need->to, w.need->to)};
    }
    std::erase_if(m_entries, [&](const auto& e) {
        if (wanted.contains(e.first)) return false;
        if (e.second.stop) *e.second.stop = true;
        return true;
    });
    for (const auto& [key, w] : wanted) {
        const auto [it, fresh] = m_entries.try_emplace(key);
        Entry& e = it->second;
        if (w.need) {
            if (e.span && w.need->from >= e.span->from - 1e-6 && w.need->to <= e.span->to + 1e-6) continue;
            // What there is goes on being heard while more is read.
            e.known = false;
            if (e.reading) continue;  // its end brings us back here
            // Some more on both sides, so that drawing out an end is heard at once. Cleaning is slow, so less of it then.
            const double spare = w.music.clean.any() ? 5 : 30;
            const SoundSpan had = e.span.value_or(*w.need);
            e.span = SoundSpan{std::min(had.from, std::max(0.0, w.need->from - spare)), std::max(had.to, w.need->to + spare)};
        } else if (!fresh) {
            continue;
        }
        read(key, w.music);
    }
}

void SoundLibrary::read(const QString& key, const Music& music) {
    Entry& e = m_entries[key];
    e.reading = true;
    e.stop = std::make_shared<std::atomic<bool>>(false);
    m_pool.start([this, key, music, span = e.span, stop = e.stop] {
        std::string error;
        const auto sound = span ? clipSound(music, *span, *stop, error) : SoundFile::read(std::filesystem::path(music.file.toStdU16String()), *stop, error);
        QMetaObject::invokeMethod(this, [this, key, sound, error, stop] {
            const auto it = m_entries.find(key);
            if (it == m_entries.end() || it->second.stop != stop) return;
            Entry& e = it->second;
            e.known = true;
            e.reading = false;
            e.error = QString::fromStdString(error);
            e.sound = sound;
            emit changed();
        }, Qt::QueuedConnection);
    });
}

bool isSoundFile(const QString& file) {
    static const QStringList kinds{"mp3", "wav", "m4a", "aac", "flac", "ogg", "opus", "wma", "aif", "aiff"};
    return kinds.contains(QFileInfo(file).suffix().toLower());
}

}  // namespace e360
