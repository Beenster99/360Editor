// The export as the interface sees it: choices, progress and result. The work is in ExportJob.
#pragma once

#include "export/ExportJob.h"

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QUrl>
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
    Q_PROPERTY(double seconds READ seconds NOTIFY settingsChanged)
    Q_PROPERTY(double megabytes READ megabytes NOTIFY settingsChanged)  // an estimate
    // False until every clip and its motion data have been read.
    Q_PROPERTY(bool ready READ ready NOTIFY settingsChanged)
    // How it is going.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // -1 until it can be told
    Q_PROPERTY(QString encoder READ encoder NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY runningChanged)
    Q_PROPERTY(QString warning READ warning NOTIFY runningChanged)
    Q_PROPERTY(QUrl result READ result NOTIFY runningChanged)  // the finished file, empty until there is one

public:
    explicit Exporter(QObject* parent = nullptr);
    ~Exporter() override;

    // What to export, as far as the choices depend on it. The owner keeps this up to date.
    struct Subject {
        double seconds = 0;
        double fps = 0;
        QString shape = "16:9";  // "16:9", "9:16" or "1:1"
        QString name;            // for the file
        bool ready = false;
        int lines = 2160;  // what the project asks for: the shorter side, and the frame rate or 0 for that of the footage
        double rate = 0;
        bool operator==(const Subject&) const = default;
    };
    void setSubject(const Subject& s);
    // Back to the size and frame rate of the project, after choosing others for one export.
    Q_INVOKABLE void matchProject();
    // Asked for the parts, in order, when an export starts. It runs on another thread, so they must hold their own
    // copy of everything they need.
    void setParts(std::function<std::vector<ExportPart>()> parts) { m_parts = std::move(parts); }
    // May set a warning for the person to see at the end.
    void setMusic(std::function<SoundBed(std::string& warning)> music) { m_music = std::move(music); }
    void setOverlays(std::function<OverlaysAt()> overlays) { m_overlays = std::move(overlays); }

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
    VideoCodec codec() const { return m_codec; }
    void setCodec(VideoCodec v) { change(m_codec, v); }
    QString suffix() const { return QString::fromLatin1(fileSuffix(m_codec)); }
    bool hasQuality() const { return m_codec != VideoCodec::ProRes; }
    bool sound() const { return m_sound; }
    void setSound(bool v) { change(m_sound, v); }
    double seconds() const { return m_subject.seconds; }
    double megabytes() const;

    bool ready() const { return m_subject.ready; }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    double secondsLeft() const { return m_secondsLeft; }
    QString encoder() const { return m_encoder; }
    QString error() const { return m_error; }
    QString warning() const { return m_warning; }
    QUrl result() const { return m_result; }

    // An unused name in the Videos folder.
    Q_INVOKABLE QUrl suggestedFile() const;
    Q_INVOKABLE double freeMegabytes(const QUrl& file) const;  // -1 when unknown
    Q_INVOKABLE void run(const QUrl& file);
    Q_INVOKABLE void cancel() { m_cancel = true; }
    Q_INVOKABLE void clearResult();

    void setEncoder(const std::string& name) { m_forcedEncoder = name; }  // for tests

signals:
    void settingsChanged();
    void runningChanged();
    void progressChanged();
    void finished(bool ok);

private:
    template <class T>
    void change(T& member, const T& v) {
        if (member == v) return;
        member = v;
        emit settingsChanged();
    }
    QSize pixels(int size) const;
    int64_t bitRate() const;
    double fps() const;
    void onProgress(int64_t done, int64_t total, const QString& encoder);
    void onFinished(const ExportResult& r);

    Subject m_subject;
    std::function<std::vector<ExportPart>()> m_parts;
    std::function<OverlaysAt()> m_overlays;
    std::function<SoundBed(std::string&)> m_music;
    int m_size = 0, m_rate = 0, m_quality = 1;
    VideoCodec m_codec = VideoCodec::H265;
    bool m_sound = true;
    std::string m_forcedEncoder;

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
