// The beat of the project's music, as the person uses it: where the beats lie on the timeline, and putting cuts and camera
// moves on them. Music is listened to on another thread, one piece at a time. The beats themselves are not saved, only what the
// person chose about them (see Music).
#pragma once

#include "beat/BeatFinder.h"
#include "beat/BeatFit.h"
#include "project/Project.h"

#include <QObject>
#include <QThreadPool>
#include <QVariantList>
#include <atomic>
#include <map>

namespace e360 {

class Rhythm : public QObject {
    Q_OBJECT
    // About the music whose settings show.
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(bool found READ found NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(double tempo READ tempo NOTIFY changed)   // beats a minute, as counted
    Q_PROPERTY(int perBar READ perBar NOTIFY changed)    // beats in most bars, as counted
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)  // what the last change to the cuts or moves did
    // For each piece of music, its beats on the timeline in order: a list of { times, bars }, where bars has 1 for the first of a bar.
    Q_PROPERTY(QVariantList beats READ beats NOTIFY beatsChanged)

public:
    explicit Rhythm(Project* project, QObject* parent = nullptr);
    ~Rhythm() override;

    bool running() const;
    double progress() const { return m_progress; }
    bool found() const { return !times(m_project->music(), false).empty(); }
    QString problem() const;
    double tempo() const;
    int perBar() const;
    QString message() const { return m_message; }
    QVariantList beats() const { return m_beats; }

    // The beat, or the start of a bar, closest to this time of the timeline, when it is no further than `within`; otherwise `time`.
    // Music that is dragged itself must not hold on to its own beat: give its number as `except`.
    Q_INVOKABLE double snap(double time, double within, int except = -1) const;
    // Each is one change to undo, for the music whose settings show.
    Q_INVOKABLE void moveCuts(bool toBars);
    Q_INVOKABLE void evenSections(int count, bool ofBars);  // every section lasts so many beats or bars
    Q_INVOKABLE void moveKeyframes();

signals:
    void changed();
    void beatsChanged();
    void progressChanged();
    void messageChanged();

private:
    struct Found {
        bool known = false;
        Beats beats;
        QString error;
    };
    const Music* musicAt(int index) const;
    const Found* foundFor(int index) const;
    Beats onTimeline(int index) const;
    std::vector<double> times(int index, bool bars) const;
    void look();
    void listen(const QString& file, std::shared_ptr<const SoundFile> sound);
    void say(const QString& message);
    void stretch(const std::vector<Nudge>& by, const QString& none);
    std::vector<Room> rooms(bool stretchEmpty) const;

    Project* m_project;
    std::map<QString, Found> m_found;  // by file, since the program started
    QVariantList m_beats;
    QString m_message, m_listening;
    double m_progress = 0;
    int m_about = -1;  // the music that the message is about
    std::atomic<bool> m_cancel{false};
    QThreadPool m_pool;
};

}  // namespace e360
