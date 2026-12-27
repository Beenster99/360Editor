// Suggesting camera moves, as the person sees it: look through the clip once, then make keyframes, again for every change of
// taste. Looking runs on its own thread with its own reader, on the small preview file where there is one.
#pragma once

#include "reframe/Chooser.h"
#include "speech/VoiceSwitch.h"

#include <QElapsedTimer>
#include <QObject>
#include <atomic>
#include <thread>

namespace e360 {

class AutoReframe : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // -1 until it can be told
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(bool onProcessor READ onProcessor NOTIFY changed)
    Q_PROPERTY(bool looked READ looked NOTIFY changed)  // the part at the playhead has been looked through
    Q_PROPERTY(QString found READ found NOTIFY changed) // what there was, in words
    // people, riders, vehicles, animals, me, speech, lively: what was chosen, or the usual.
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)

public:
    AutoReframe(Player* player, Project* project, VoiceSwitch* voice, QObject* parent = nullptr);
    ~AutoReframe() override;

    bool ready() const { return m_voice->ready(); }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    double secondsLeft() const { return m_secondsLeft; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    bool onProcessor() const { return m_device == "Processor"; }
    bool looked() const;
    QString found() const;
    QVariantMap settings() const;
    void setModelFolder(const std::filesystem::path& folder) { m_folder = folder; }
    void useProcessor(bool on) { m_forceProcessor = on; }

    // Looks through the clip if that hasn't been done, then makes the keyframes in place of those within the trim.
    Q_INVOKABLE void suggest();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void set(const QString& name, const QVariant& value) { m_project->setSetting("reframe." + name, value); }

    // What was seen in a part of a clip.
    struct View {
        QString clip;
        double start = 0, end = 0;
        std::vector<Subject> subjects;
    };
    const View& view() const { return m_view; }

signals:
    void changed();
    void progressChanged();
    void finished();

private:
    struct Job {
        std::filesystem::path clip, folder;
        ReaderOptions reader;
        std::shared_ptr<const Stabilizer> motion;
        double start = 0, end = 0;
        bool processor = false;
    };
    std::vector<Subject> work(const Job& job, std::string& error);
    void make();
    int carrierIn(const View& view) const;
    void say(const QString& message, bool failed);

    Player* m_player;
    Project* m_project;
    VoiceSwitch* m_voice;
    std::filesystem::path m_folder;
    std::unique_ptr<ThingFinder> m_finder;  // kept for next time; the worker's own while it runs
    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    QElapsedTimer m_elapsed;
    View m_view;
    std::string m_device;
    QString m_message;
    double m_progress = 0, m_secondsLeft = -1;
    bool m_running = false, m_failed = false, m_making = false, m_forceProcessor = false;
};

}  // namespace e360
