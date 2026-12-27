// The light copies of the project's large clips: finds them, makes them one after the other in the background, and tells the
// player to use them. They live in a folder of the program, never beside the clips. Exports don't know about them.
#pragma once

#include "app/Player.h"
#include "light/LightCopy.h"
#include "project/Project.h"

#include <QObject>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <memory>

namespace e360 {

class LightCopies : public QObject {
    Q_OBJECT
    // Of the project's clips: how many are large enough to gain from a copy, and how many of those have one.
    Q_PROPERTY(int large READ large NOTIFY changed)
    Q_PROPERTY(int ready READ ready NOTIFY changed)
    Q_PROPERTY(double megabytesToMake READ megabytesToMake NOTIFY changed)  // about
    Q_PROPERTY(bool making READ making NOTIFY changed)
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed)      // held back while something else needs the graphics card
    Q_PROPERTY(QString clip READ clip NOTIFY changed)         // the one being copied, by name
    Q_PROPERTY(int left READ left NOTIFY changed)             // how many are still to do, with that one
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)  // of that one
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // the same; -1 until it can be told
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The person's choices, for every project.
    Q_PROPERTY(bool use READ use WRITE setUse NOTIFY changed)
    Q_PROPERTY(bool automatic READ automatic WRITE setAutomatic NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)     // for display
    // Of all light copies, also those of other projects.
    Q_PROPERTY(double megabytes READ megabytes NOTIFY changed)
    Q_PROPERTY(bool deleting READ deleting NOTIFY changed)

public:
    LightCopies(Player* player, Project* project, QObject* parent = nullptr);
    ~LightCopies() override;

    int large() const { return m_large; }
    int ready() const { return m_ready; }
    double megabytesToMake() const { return m_toMake / 1e6; }
    bool making() const { return !m_queue.isEmpty(); }
    bool waiting() const { return making() && m_busy; }
    QString clip() const;
    int left() const { return int(m_queue.size()); }
    double progress() const { return m_progress; }
    double secondsLeft() const;
    QString error() const { return m_error; }
    bool use() const { return m_use; }
    void setUse(bool on);
    bool automatic() const { return m_automatic; }
    void setAutomatic(bool on);
    QString folder() const;
    double megabytes() const { return m_bytes / 1e6; }
    bool deleting() const { return m_deleting.isActive(); }

    Q_INVOKABLE void make();  // for every large clip of the project that has none
    Q_INVOKABLE void stop();
    Q_INVOKABLE void deleteAll();
    // Where new ones go from now on. The ones there are stay where they are, and stay in use.
    Q_INVOKABLE void setFolder(const QUrl& folder);
    Q_INVOKABLE bool has(const QString& clip) const { return m_known.contains(clip); }

    // Holds the work while on.
    void setBusy(bool on);
    // For tests: what counts as large, and see WriterOptions::encoder.
    void setLarge(int64_t pixels) { m_least = pixels; look(); }
    void setEncoder(const std::string& name) { m_encoder = name; }

signals:
    void changed();
    void progressChanged();

private:
    QString nameFor(const QString& clip) const;  // empty when the clip isn't there
    QString findCopy(const QString& clip) const;  // in the folders
    void look();   // which of the project's clips have a copy
    void count();  // how much room all copies take
    void next();
    void onDone(const LightCopyResult& result);
    void deleteSome();

    Player* m_player;
    Project* m_project;
    int64_t m_least = 8'000'000;  // 4K video and up
    std::string m_encoder;
    std::unique_ptr<QOffscreenSurface> m_surface;
    QStringList m_folders;  // the first is where new ones go
    QMap<QString, QString> m_known;  // from the clip to its copy
    QStringList m_missing;           // large clips without one
    QSet<QString> m_refused;         // not tried again by itself
    QStringList m_queue;             // the first one is being made
    std::unique_ptr<QThread> m_thread;
    std::shared_ptr<WorkGate> m_gate;
    QTimer m_deleting;
    int m_deleteTries = 0;
    QString m_error;
    double m_progress = 0, m_bytes = 0, m_toMake = 0, m_worked = 0;  // m_worked: seconds, without those spent waiting
    QElapsedTimer m_since;
    int m_large = 0, m_ready = 0;
    bool m_use = true, m_automatic = false, m_busy = false;
};

}  // namespace e360
