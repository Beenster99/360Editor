// The exports as the interface sees them: choices for the next ones, and a queue that makes one after the other.
// The work is in ExportJob. Everything an export needs is copied when it joins the queue, so the edit can go on, or
// another project be opened, while it waits and while it runs.
#pragma once

#include "export/ExportJob.h"

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <memory>
#include <thread>

namespace e360 {

class Exporter : public QObject {
    Q_OBJECT
    // How. Each is an index into the list of the same name.
    Q_PROPERTY(QStringList sizes READ sizes NOTIFY settingsChanged)
    Q_PROPERTY(QStringList rates READ rates CONSTANT)
    Q_PROPERTY(QList<int> sizeLines READ sizeLines CONSTANT)    // the shorter side of each size
    Q_PROPERTY(QList<double> rateValues READ rateValues CONSTANT)  // 0 for the same as the footage
    Q_PROPERTY(int size READ size WRITE setSize NOTIFY settingsChanged)
    Q_PROPERTY(int rate READ rate WRITE setRate NOTIFY settingsChanged)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY settingsChanged)  // smaller, standard, best
    Q_PROPERTY(QStringList formats READ formats CONSTANT)
    Q_PROPERTY(int format READ format WRITE setFormat NOTIFY settingsChanged)
    Q_PROPERTY(QString suffix READ suffix NOTIFY settingsChanged)            // of the file, with its dot
    Q_PROPERTY(bool hasQuality READ hasQuality NOTIFY settingsChanged)       // ProRes has only one
    Q_PROPERTY(bool sound READ sound WRITE setSound NOTIFY settingsChanged)
    // The shapes to make, one file for each: "16:9", "9:16", "1:1" and "360". Never empty.
    Q_PROPERTY(QStringList shapes READ shapes NOTIFY settingsChanged)
    Q_PROPERTY(bool canSphere READ canSphere NOTIFY settingsChanged)  // there is 360 footage to make a 360 video of
    // Instead of a finished video: a folder for another editor, with a video of each section and a timeline.
    Q_PROPERTY(bool handoff READ handoff WRITE setHandoff NOTIFY settingsChanged)
    // One wide video with the settings that YouTube asks for. The other choices come back when it is off again.
    Q_PROPERTY(bool youtube READ youtube WRITE setYoutube NOTIFY settingsChanged)
    Q_PROPERTY(double megabits READ megabits NOTIFY settingsChanged)  // of picture, each second
    Q_PROPERTY(double seconds READ seconds NOTIFY settingsChanged)
    Q_PROPERTY(double megabytes READ megabytes NOTIFY settingsChanged)  // an estimate, of all files together
    // False until every clip and its motion data have been read.
    Q_PROPERTY(bool ready READ ready NOTIFY settingsChanged)
    Q_PROPERTY(QString missing READ missing NOTIFY settingsChanged)  // see Subject
    Q_PROPERTY(double emptyAt READ emptyAt NOTIFY settingsChanged)  // see Subject
    // In the order they are made. Each has: name, folder, detail, state (waiting, running, done, failed or stopped), problem, file.
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int waiting READ waiting NOTIFY queueChanged)
    // How the one that is being made is going.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // -1 until it can be told
    Q_PROPERTY(QString encoder READ encoder NOTIFY progressChanged)

public:
    explicit Exporter(QObject* parent = nullptr);
    ~Exporter() override;

    // What to export, as far as the choices depend on it. The owner keeps this up to date.
    struct Subject {
        double seconds = 0;
        double fps = 0;
        QString shape = "16:9";  // the project's own
        QString name;            // for the file
        bool ready = false;
        int lines = 2160;  // what the project asks for: the shorter side, and the frame rate or 0 for that of the footage
        double rate = 0;
        bool sphere = false;  // some of it is 360 footage
        int sections = 1;
        QString missing = {};  // the name of a clip that can't be opened, which is why it isn't ready
        double emptyAt = -1;   // where the first empty space on the timeline is, or -1
        bool operator==(const Subject&) const = default;
    };
    void setSubject(const Subject& s);
    // Back to the shape, size and frame rate of the project, after choosing others for one export.
    Q_INVOKABLE void matchProject();
    // The same, and for YouTube if that was chosen last time.
    Q_INVOKABLE void startAfresh();
    // Asked for the parts, in order, when an export joins the queue. It runs on another thread, so they must hold their
    // own copy of everything they need. `shape` is one of those above.
    void setParts(std::function<std::vector<ExportPart>(const QString& shape)> parts) { m_parts = std::move(parts); }
    // May set a warning for the person to see at the end.
    void setMusic(std::function<SoundBed(std::string& warning)> music) { m_music = std::move(music); }
    // Asked for everything when a folder for another editor joins the queue. The settings have no parts yet.
    void setHandoff(std::function<ExportTask(const ExportSettings& base, const QString& folder)> handoff) { m_makeHandoff = std::move(handoff); }
    void setOverlays(std::function<OverlaysAt(const QString& shape)> overlays) { m_overlays = std::move(overlays); }

    QStringList sizes() const;
    QStringList rates() const;
    QList<int> sizeLines() const;
    QList<double> rateValues() const;
    int size() const { return m_size; }
    void setSize(int v) { change(m_size, v); }
    int rate() const { return m_rate; }
    void setRate(int v) { change(m_rate, v); }
    int quality() const { return m_quality; }
    void setQuality(int v) { change(m_quality, v); }
    QStringList formats() const;
    int format() const;
    void setFormat(int index);
    VideoCodec codec() const { return m_youtube ? VideoCodec::H264 : m_codec; }
    void setCodec(VideoCodec v) { change(m_codec, v); }
    QString suffix() const { return QString::fromLatin1(fileSuffix(codec())); }
    bool hasQuality() const { return !m_youtube && m_codec != VideoCodec::ProRes; }
    bool sound() const { return m_sound || m_youtube; }
    void setSound(bool v) { change(m_sound, v); }
    QStringList shapes() const { return m_shapes; }
    Q_INVOKABLE void setShape(const QString& shape, bool wanted);  // the last one stays
    bool handoff() const { return m_handoff; }
    void setHandoff(bool v);
    bool youtube() const { return m_youtube; }
    void setYoutube(bool v);
    Q_INVOKABLE void chooseYoutube(bool v);  // and remembers it for the next time
    double megabits() const { return double(bitRate(m_shapes.first())) / 1e6; }
    bool canSphere() const { return m_subject.sphere; }
    double seconds() const { return m_subject.seconds; }
    double megabytes() const;
    bool ready() const { return m_subject.ready; }
    QString missing() const { return m_subject.missing; }
    double emptyAt() const { return m_subject.emptyAt; }

    QString folder() const;  // where files go unless the person says otherwise: the Videos folder, or the one set here
    void setFolder(const QString& folder) { m_folder = folder; }
    // An unused name in that folder.
    Q_INVOKABLE QUrl suggestedFile() const;
    // What add() makes when asked for this file: the file itself, or one beside it for each shape.
    // For another editor it is a folder, in the same place. Each has: file, name, detail.
    Q_INVOKABLE QVariantList filesFor(const QUrl& file) const;
    Q_INVOKABLE double freeMegabytes(const QUrl& file) const;  // -1 when unknown

    QVariantList queue() const;
    int waiting() const;
    Q_INVOKABLE void add(const QUrl& file);  // to the end of the queue, with the choices as they are now
    // For YouTube only: queues the video in a new folder inside `place`, both by this name, and starts. `dress` gives the task what
    // else goes in there; it must set `finish`. Returns the folder.
    QUrl addYoutube(const QUrl& place, const QString& name, const std::function<void(ExportTask&)>& dress);
    Q_INVOKABLE void start();                // makes everything that waits
    Q_INVOKABLE void run(const QUrl& file) { add(file); start(); }
    Q_INVOKABLE void cancel();               // stops the one being made; the others go on waiting
    Q_INVOKABLE void remove(int index);      // stops it first, if it is being made, and goes on with the next
    Q_INVOKABLE void again(int index);       // one that failed or was stopped waits again
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE void giveUp();               // stops, and forgets what waits

    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    double secondsLeft() const { return m_secondsLeft; }
    QString encoder() const { return m_encoder; }
    // About the last one that ended.
    QString error() const { return m_error; }
    QString warning() const { return m_warning; }
    QUrl result() const { return m_result; }

    void setEncoder(const std::string& name) { m_forcedEncoder = name; }  // for tests

signals:
    void settingsChanged();
    void queueChanged();
    void runningChanged();
    void progressChanged();
    void finished(bool ok);  // one export; `running` is false for a moment, also when another follows

private:
    enum class State { Waiting, Running, Done, Failed, Stopped };
    struct Job {
        int id = 0;
        std::shared_ptr<const ExportTask> task;  // null once it is done
        QUrl file;
        QString name, detail, problem;
        State state = State::Waiting;
    };
    template <class T>
    void change(T& member, const T& v) {
        if (member == v) return;
        member = v;
        emit settingsChanged();
    }
    QSize pixels(const QString& shape, int size) const;
    int64_t bitRate(const QString& shape) const;
    double fps() const;
    QString detailOf(const QString& shape) const;
    ExportSettings settingsFor(const QString& shape) const;  // with everything but a name
    bool promised(const QUrl& file) const;  // a job in the queue will write it
    void next();
    void onProgress(int64_t done, int64_t total, const QString& encoder);
    void onFinished(const ExportResult& r);

    Subject m_subject;
    std::function<std::vector<ExportPart>(const QString&)> m_parts;
    std::function<OverlaysAt(const QString&)> m_overlays;
    std::function<SoundBed(std::string&)> m_music;
    std::function<ExportTask(const ExportSettings&, const QString&)> m_makeHandoff;
    bool m_handoff = false, m_youtube = false;
    std::pair<int, QStringList> m_before;  // size and shapes, before choosing YouTube
    int m_size = 0, m_rate = 0, m_quality = 1;
    VideoCodec m_codec = VideoCodec::H265;
    bool m_sound = true;
    QStringList m_shapes{"16:9"};
    std::string m_forcedEncoder;
    QString m_folder;

    std::vector<Job> m_queue;
    int m_lastId = 0, m_current = 0;  // the id of the one being made
    bool m_going = false;   // carry on with the next when one ends
    bool m_forget = false;  // take the current one off the list when it has stopped

    std::unique_ptr<QOffscreenSurface> m_surface;
    std::thread m_thread;
    std::atomic<bool> m_cancel = false;
    bool m_running = false;
    double m_progress = 0, m_secondsLeft = -1;
    QElapsedTimer m_elapsed;
    QString m_encoder, m_error, m_warning;
    QUrl m_result;
};

}  // namespace e360
