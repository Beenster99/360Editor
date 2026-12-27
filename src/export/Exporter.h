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

class Player;

class Exporter : public QObject {
    Q_OBJECT
    // What to export. The project sets these.
    Q_PROPERTY(double start READ start WRITE setStart NOTIFY settingsChanged)
    Q_PROPERTY(double end READ end WRITE setEnd NOTIFY settingsChanged)  // 0 means the end of the clip
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY settingsChanged)  // "16:9", "9:16" or "1:1"
    // How. Each is an index into the list of the same name.
    Q_PROPERTY(QStringList sizes READ sizes NOTIFY settingsChanged)
    Q_PROPERTY(QStringList rates READ rates CONSTANT)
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
    // False until the clip and its motion data have been read.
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
    explicit Exporter(Player* player, QObject* parent = nullptr);
    ~Exporter() override;

    // Used by the next export. It runs on another thread, so it must hold its own copy of everything it needs.
    // Without one, the export keeps the view that is on screen when it starts.
    void setCamera(CameraPath camera) { m_camera = std::move(camera); }

    double start() const { return m_start; }
    void setStart(double v) { change(m_start, v); }
    double end() const { return m_end; }
    void setEnd(double v) { change(m_end, v); }
    QString shape() const { return m_shape; }
    void setShape(const QString& v) { change(m_shape, v); }
    QStringList sizes() const;
    QStringList rates() const;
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
    double seconds() const;
    double megabytes() const;

    bool ready() const;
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
    void starting();  // the moment to call setCamera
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

    Player* m_player;
    CameraPath m_camera;
    double m_start = 0, m_end = 0;
    QString m_shape = "16:9";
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
