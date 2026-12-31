// Tracking as the person sees it: pick a subject in the preview, watch it being followed, keep the result in the
// project. The work runs on its own thread with its own reader, on the original file even while the preview file plays.
#pragma once

#include "project/Project.h"
#include "track/SubjectTracker.h"

#include <QElapsedTimer>
#include <QObject>
#include <QVariantList>
#include <atomic>
#include <mutex>
#include <optional>
#include <thread>

namespace e360 {

class Tracker : public QObject {
    Q_OBJECT
    // Tracking needs a 360 clip whose motion data has been read.
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    // Waiting for the person to click the subject or drag a box round it.
    Q_PROPERTY(bool picking READ picking WRITE setPicking NOTIFY stateChanged)
    // Whose place is being tracked: 0 is the view's own subject, 1 and 2 are the people of voice tracking.
    Q_PROPERTY(int person READ person NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // -1 until it can be told
    Q_PROPERTY(bool hidden READ hidden NOTIFY progressChanged)              // the subject is out of sight just now
    Q_PROPERTY(double subjectHeight READ subjectHeight NOTIFY progressChanged)  // as a part of the preview's height
    // How the last tracking went, when there is something to say.
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY stateChanged)
    Q_PROPERTY(bool onProcessor READ onProcessor NOTIFY stateChanged)  // no graphics card could be used, so it is slow

public:
    Tracker(Player* player, Project* project, QObject* parent = nullptr);
    ~Tracker() override;

    bool ready() const { return m_player->is360() && !m_player->loading() && m_player->motion() != "reading"; }
    bool picking() const { return m_picking; }
    void setPicking(bool on);
    int person() const { return m_person; }
    Q_INVOKABLE void pickFor(int person);  // as `picking`, for someone who speaks. Ends in trackedPerson
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    double secondsLeft() const { return m_secondsLeft; }
    bool hidden() const { return m_hidden; }
    double subjectHeight() const { return m_subjectHeight; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    bool onProcessor() const { return m_device == "Processor"; }

    // Starts at the picture on screen. Points are in the preview's pixels; the same point twice is a click.
    Q_INVOKABLE void pick(double x0, double y0, double x1, double y1);
    void track(std::vector<Direction> prompt);  // body directions: one, or the corners of a box
    Q_INVOKABLE void stop();                    // keeps what has been tracked so far
    // Where the model is. By default the "tracker" folder beside the program.
    void setModelFolder(const std::filesystem::path& folder) { m_folder = folder; }
    void useProcessor(bool on) { m_forceProcessor = on; }

    struct Result {
        std::string error, device;
        std::string cardProblem;  // why the graphics card was not used
        bool cancelled = false, lost = false;
        std::vector<SubjectPath::Point> points;
        double end = 0;
        int looks = 0;
        double seconds = 0;  // spent looking, without starting up
    };
    const Result& result() const { return m_result; }

signals:
    void readyChanged();
    void stateChanged();
    void progressChanged();
    void finished();
    void trackedPerson(int person, std::shared_ptr<const SubjectPath> path);

private:
    struct Job {
        std::filesystem::path clip, folder;
        ReaderOptions reader;
        std::shared_ptr<const Stabilizer> motion;
        std::vector<Direction> prompt;
        double start = 0, end = 0;
        bool processor = false;
    };
    struct News { FrameSet frames; Sighting sighting; };
    Result work(const Job& job);
    void report(const FrameSet& frames, const Sighting& sighting);
    void onNews();
    void onFinished();
    void say(const QString& message, bool failed);

    Player* m_player;
    Project* m_project;
    std::filesystem::path m_folder;
    std::unique_ptr<SubjectModel> m_model;  // kept for next time; the worker's own while it runs
    std::thread m_thread;
    std::atomic<bool> m_cancel{false}, m_discard{false};
    std::mutex m_mutex;
    std::optional<News> m_news;  // the latest, if the window has not shown it yet
    QElapsedTimer m_elapsed;
    Result m_result;
    std::string m_device, m_cardProblem;
    QString m_message;
    int m_person = 0;
    double m_start = 0, m_end = 0, m_progress = 0, m_secondsLeft = -1, m_subjectHeight = 0;
    bool m_picking = false, m_running = false, m_hidden = false, m_failed = false, m_forceProcessor = false;
    bool m_showing = false;  // the position is changing because of us
};

}  // namespace e360
