// Music and other sound that lies under the video, and the sound that was split from a clip.
#pragma once

#include "clean/SoundCleaner.h"
#include "media/Pace.h"
#include "media/SoundFile.h"

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <map>
#include <memory>
#include <optional>

namespace e360 {

struct Music {
    QString file;
    double start = 0;     // on the timeline
    double from = 0;      // seconds of the file that are left out at its beginning. For a clip's sound, the watched time it begins at
    double seconds = -1;  // how long it plays, or -1 for as long as the file and the video last
    double volume = 1;    // 1 is as recorded
    double fadeIn = 0, fadeOut = 2;
    // Its beat, for the timeline to hold on to: whether it is wanted, counted half (-1) or twice (1) as fast as it was heard,
    // and how many beats later than heard each bar begins.
    bool beat = false;
    int beatRate = 0, beatShift = 0;
    // The sound of a clip, split from its picture. The sections it came from have the same number as their setting `soundLink`.
    int link = 0;  // 0 for music
    int track = 4;  // see Tracks.h
    // It goes on at the speed its section had, whose trim this was. Only for a speed other than 1.
    Speed speed = {};
    double paceFrom = 0, paceTo = 0;
    SoundCleaning clean = {};
    QString label = {};  // its colour on the timeline, or empty
    Pace pace() const { return speed.plain() ? Pace() : Pace(paceFrom, paceTo, speed); }
    QString key() const;  // the same for all that can share what was read
    bool operator==(const Music&) const = default;
};

// One piece of it, ready to be heard. In samples.
struct MusicPiece {
    std::shared_ptr<const SoundFile> sound;
    int64_t at = 0, from = 0, length = 0, fadeIn = 0, fadeOut = 0;
    double volume = 1;
    QString file;
    bool clip = false;  // it was split from one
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
        std::optional<SoundSpan> span;           // how much of a clip that is, or is being read
        bool reading = false;
        std::shared_ptr<std::atomic<bool>> stop;
    };
    // `need` is the part of a clip that is heard, in its own time.
    struct Wanted {
        Music music;
        std::optional<SoundSpan> need = {};
    };
    explicit SoundLibrary(QObject* parent = nullptr);
    ~SoundLibrary() override;
    // What is known of a file without reading it all.
    struct Brief {
        bool known = false;
        QString error;
        double seconds = 0;
    };
    const Entry& entry(const Music& music) const;
    const Brief& brief(const QString& file) const;
    // Reads those on the timeline, looks how long the others are, and forgets all else.
    void keep(const std::vector<Wanted>& timeline, const QStringList& others);

signals:
    void changed();

private:
    void read(const QString& key, const Music& music);
    std::map<QString, Entry> m_entries;
    std::map<QString, Brief> m_briefs;
    QThreadPool m_pool;
};

bool isSoundFile(const QString& file);  // by its name

}  // namespace e360
