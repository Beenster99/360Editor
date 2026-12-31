// Music and other sound that lies under the video.
#pragma once

#include "media/SoundFile.h"

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <map>
#include <memory>

namespace e360 {

struct Music {
    QString file;
    double start = 0;     // on the timeline
    double from = 0;      // seconds of the file that are left out at its beginning
    double seconds = -1;  // how long it plays, or -1 for as long as the file and the video last
    double volume = 1;    // 1 is as recorded
    double fadeIn = 0, fadeOut = 2;
    // Its beat, for the timeline to hold on to: whether it is wanted, counted half (-1) or twice (1) as fast as it was heard,
    // and how many beats later than heard each bar begins.
    bool beat = false;
    int beatRate = 0, beatShift = 0;
    bool operator==(const Music&) const = default;
};

// One piece of it, ready to be heard. In samples.
struct MusicPiece {
    std::shared_ptr<const SoundFile> sound;
    int64_t at = 0, from = 0, length = 0, fadeIn = 0, fadeOut = 0;
    double volume = 1;
    QString file;
    bool operator==(const MusicPiece&) const = default;
    void add(int64_t first, int32_t* sum, int64_t count) const;
};

// Reads the sound files of a project, one at a time on another thread, and keeps them.
class SoundLibrary : public QObject {
    Q_OBJECT

public:
    struct Entry {
        bool known = false;
        QString error;
        std::shared_ptr<const SoundFile> sound;  // null until it has been read
    };
    explicit SoundLibrary(QObject* parent = nullptr);
    ~SoundLibrary() override;
    // What is known of a file without reading it all.
    struct Brief {
        bool known = false;
        QString error;
        double seconds = 0;
    };
    const Entry& entry(const QString& file) const;
    const Brief& brief(const QString& file) const;
    // Reads those on the timeline, looks how long the others are, and forgets all else.
    void keep(const QStringList& timeline, const QStringList& others);

signals:
    void changed();

private:
    std::map<QString, Entry> m_entries;
    std::map<QString, Brief> m_briefs;
    std::atomic<bool> m_quit{false};
    QThreadPool m_pool;
};

bool isSoundFile(const QString& file);  // by its name

}  // namespace e360
