// Finding highlights, as the person sees it: look through the clips once, choose the best moments, again for every change of
// taste, and put them on the timeline as ordinary sections. Looking runs on its own thread with its own readers.
#pragma once

#include "highlights/Picker.h"
#include "speech/VoiceSwitch.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QVariantList>
#include <atomic>
#include <map>
#include <thread>

namespace e360 {

class Highlights : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)      // there is something to look through
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // -1 until it can be told
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(bool onProcessor READ onProcessor NOTIFY changed)
    Q_PROPERTY(bool looked READ looked NOTIFY changed)    // every clip that counts has been looked through
    // Each has: clip (its path), media (its place in the list), name, start, end (clip time), why (in words), picture, on, used (some
    // of it is on the timeline).
    Q_PROPERTY(QVariantList moments READ moments NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)       // how many there are, and how many are on
    Q_PROPERTY(int chosen READ chosen NOTIFY changed)
    Q_PROPERTY(double seconds READ seconds NOTIFY changed)  // of those that are on
    // bends, company, speech, sound, scenery: what counts. turn: the view turns to whoever it is about. all: every clip, or
    // only the one at the playhead. together and each: seconds.
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)

public:
    Highlights(Player* player, Project* project, QObject* parent = nullptr);
    ~Highlights() override;

    bool ready() const { return !m_running && !wanted().isEmpty(); }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    double secondsLeft() const { return m_secondsLeft; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    bool onProcessor() const { return m_device == "Processor"; }
    bool looked() const;
    QVariantList moments() const;
    int count() const { return int(m_moments.size()); }
    int chosen() const;
    double seconds() const;
    QVariantMap settings() const { return m_settings; }
    void setModelFolder(const std::filesystem::path& folder) { m_models = folder; }
    void useProcessor(bool on) { m_forceProcessor = on; }
    // What was found out about clips is kept here, so that a long one needs looking through only once. Without it, until the program ends.
    void keepIn(const QString& folder) { m_folder = folder; }

    Q_INVOKABLE void find();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void set(const QString& name, const QVariant& value);
    Q_INVOKABLE void toggle(int index);  // chooses a moment, or leaves it out
    Q_INVOKABLE void chooseAll(bool on);
    Q_INVOKABLE void show(int index);    // in its clip, marked with Start here and End here
    Q_INVOKABLE void add();              // those that are on, one after the other at the end of the timeline; they are off then
    std::optional<Section> sectionOf(int index) const;  // what add() makes of a moment
    std::shared_ptr<const Stabilizer> motionOf(const QString& clip) const;  // null without motion data, or when it wasn't looked through

signals:
    void changed();
    void progressChanged();
    void finished();

private:
    struct Known {
        Evidence seen;
        std::shared_ptr<const Stabilizer> motion;
    };
    struct Found {
        QString clip;
        Moment moment;
        QString picture;  // the name it has in m_pictures
        bool on = false;
    };
    struct Job;
    QStringList wanted() const;  // the clips that count
    void work(const std::vector<Job>& jobs);
    void pick();
    void say(const QString& message, bool failed);
    int mediaOf(const QString& clip) const;
    // Where the view should be for a moment, when that isn't simply ahead.
    std::optional<Aim> aimOf(const Found& f) const;
    std::optional<CameraTrack> trackOf(const Found& f) const;
    void draw();  // the small pictures that are still missing

    Player* m_player;
    Project* m_project;
    std::filesystem::path m_models;
    QString m_folder;
    std::unique_ptr<ThingFinder> m_finder;  // kept for next time; the worker's own while it runs
    std::thread m_thread;
    std::atomic<bool> m_cancel{false}, m_quit{false};
    QElapsedTimer m_elapsed;
    QThreadPool m_painter;
    std::map<QString, std::shared_ptr<const Known>> m_known;
    std::vector<Found> m_moments;
    QHash<QString, QString> m_pictures;
    QSet<QString> m_drawing;
    QStringList m_scope;  // what m_moments was chosen from
    QVariantMap m_settings;
    std::string m_device;
    QString m_message;
    double m_progress = 0, m_secondsLeft = -1;
    bool m_running = false, m_failed = false, m_forceProcessor = false;
};

// The evidence as bytes, to keep it in a file. Nothing when they are damaged or from another version.
QByteArray packEvidence(const Evidence& e);
std::optional<Evidence> unpackEvidence(const QByteArray& bytes);

}  // namespace e360
