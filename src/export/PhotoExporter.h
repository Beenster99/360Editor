// Exporting photos as the window sees it: choices, progress and result. The work is in PhotoJob.
#pragma once

#include "export/PhotoJob.h"

#include <QObject>
#include <QSize>
#include <QUrl>
#include <thread>

namespace e360 {

class PhotoExporter : public QObject {
    Q_OBJECT
    // What there is to export.
    Q_PROPERTY(int count READ count NOTIFY settingsChanged)      // photos the choices below cover
    Q_PROPERTY(int leftOut READ leftOut NOTIFY settingsChanged)  // ordinary ones, while exporting whole 360 photos
    Q_PROPERTY(int all READ all NOTIFY settingsChanged)          // photos in the project
    Q_PROPERTY(QString current READ current NOTIFY settingsChanged)  // the name of the one being looked at, or empty
    Q_PROPERTY(bool ready READ ready NOTIFY settingsChanged)     // every photo has been looked at
    // How.
    Q_PROPERTY(bool onlyCurrent READ onlyCurrent WRITE setOnlyCurrent NOTIFY settingsChanged)
    Q_PROPERTY(bool sphere READ sphere WRITE setSphere NOTIFY settingsChanged)
    Q_PROPERTY(QStringList sizes READ sizes NOTIFY settingsChanged)
    Q_PROPERTY(int size READ size WRITE setSize NOTIFY settingsChanged)
    Q_PROPERTY(bool png READ png WRITE setPng NOTIFY settingsChanged)
    Q_PROPERTY(QUrl folder READ folder WRITE setFolder NOTIFY settingsChanged)
    // How it is going.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(int done READ done NOTIFY progressChanged)
    Q_PROPERTY(int total READ total NOTIFY progressChanged)
    Q_PROPERTY(bool finished READ finished NOTIFY runningChanged)
    Q_PROPERTY(int written READ written NOTIFY runningChanged)
    Q_PROPERTY(QStringList problems READ problems NOTIFY runningChanged)

public:
    explicit PhotoExporter(QObject* parent = nullptr);
    ~PhotoExporter() override;

    struct Subject {
        int all = 0, spheres = 0;
        QString current;
        bool currentSphere = false;
        double aspect = 16.0 / 9;
        bool ready = true;
        bool operator==(const Subject&) const = default;
    };
    void setSubject(const Subject& s) { change(m_subject, s); }
    // Asked for the photos when an export starts: every one, or only the one being looked at.
    void setPhotos(std::function<std::vector<PhotoPart>(bool onlyCurrent, bool onlySpheres)> photos) { m_photos = std::move(photos); }

    int count() const;
    int leftOut() const;
    int all() const { return m_subject.all; }
    QString current() const { return m_subject.current; }
    bool ready() const { return m_subject.ready; }
    bool onlyCurrent() const { return m_onlyCurrent && !m_subject.current.isEmpty(); }
    void setOnlyCurrent(bool v) { change(m_onlyCurrent, v); }
    bool sphere() const { return m_sphere; }
    void setSphere(bool v) { change(m_sphere, v); }
    QStringList sizes() const;
    int size() const { return m_size; }
    void setSize(int v);
    bool png() const { return m_png; }
    void setPng(bool v) { change(m_png, v); }
    QUrl folder() const { return m_folder; }
    void setFolder(const QUrl& v) { change(m_folder, v); }

    bool running() const { return m_running; }
    int done() const { return m_done; }
    int total() const { return m_total; }
    bool finished() const { return m_finished; }
    int written() const { return m_result.written; }
    QStringList problems() const { return m_result.problems; }

    Q_INVOKABLE void run();
    Q_INVOKABLE void cancel() { m_cancel = true; }
    Q_INVOKABLE void clearResult();

signals:
    void settingsChanged();
    void runningChanged();
    void progressChanged();

private:
    template <class T> void change(T& member, const T& v) {
        if (member == v) return;
        member = v;
        emit settingsChanged();
    }

    Subject m_subject;
    std::function<std::vector<PhotoPart>(bool, bool)> m_photos;
    bool m_onlyCurrent = false, m_sphere = false, m_png = false;
    int m_size = 1;
    QUrl m_folder;
    std::unique_ptr<QOffscreenSurface> m_surface;
    std::thread m_thread;
    std::atomic<bool> m_cancel = false;
    bool m_running = false, m_finished = false;
    int m_done = 0, m_total = 0;
    PhotoResult m_result;
};

}  // namespace e360
