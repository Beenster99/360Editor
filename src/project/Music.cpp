#include "project/Music.h"

#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace e360 {

void MusicPiece::add(int64_t first, int32_t* sum, int64_t count) const {
    if (!sound || volume <= 0) return;
    const int64_t have = std::min(length, sound->length() - from);
    for (int64_t i = std::max(first, at); i < std::min(first + count, at + have); ++i) {
        const int64_t in = i - at, left = have - in;
        double level = volume;
        if (in < fadeIn) level *= double(in) / double(fadeIn);
        if (left < fadeOut) level *= double(left) / double(fadeOut);
        for (int64_t c = 0; c < 2; ++c) sum[(i - first) * 2 + c] += int32_t(std::lround(sound->samples[size_t((from + in) * 2 + c)] * level));
    }
}

SoundLibrary::SoundLibrary(QObject* parent) : QObject(parent) { m_pool.setMaxThreadCount(1); }

SoundLibrary::~SoundLibrary() {
    m_quit = true;
    m_pool.clear();
    m_pool.waitForDone();
}

const SoundLibrary::Entry& SoundLibrary::entry(const QString& file) const {
    static const Entry none;
    const auto it = m_entries.find(file);
    return it == m_entries.end() ? none : it->second;
}

void SoundLibrary::keep(const QStringList& files) {
    std::erase_if(m_entries, [&](const auto& e) { return !files.contains(e.first); });
    for (const QString& file : files) {
        if (!m_entries.try_emplace(file).second) continue;
        m_pool.start([this, file] {
            std::string error;
            const auto sound = SoundFile::read(std::filesystem::path(file.toStdU16String()), m_quit, error);
            QMetaObject::invokeMethod(this, [this, file, sound, error] {
                const auto it = m_entries.find(file);
                if (it == m_entries.end() || it->second.known) return;
                it->second = {true, QString::fromStdString(error), sound};
                emit changed();
            }, Qt::QueuedConnection);
        });
    }
}

bool isSoundFile(const QString& file) {
    static const QStringList kinds{"mp3", "wav", "m4a", "aac", "flac", "ogg", "opus", "wma", "aif", "aiff"};
    return kinds.contains(QFileInfo(file).suffix().toLower());
}

}  // namespace e360
