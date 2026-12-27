// Turning the view to where the camera is going, as the person sees it: one button that looks through the clip, then a view
// that follows the direction of travel as it would a subject.
#pragma once

#include "project/Project.h"

#include <QObject>
#include <atomic>
#include <thread>

namespace e360 {

class TravelView : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)

public:
    TravelView(Player* player, Project* project, QObject* parent = nullptr);
    ~TravelView() override;

    bool ready() const { return m_player->is360() && m_player->stabilizer() != nullptr; }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }

    Q_INVOKABLE void find();  // within the trim
    Q_INVOKABLE void stop();

signals:
    void changed();
    void progressChanged();
    void finished();

private:
    void say(const QString& message, bool failed);

    Player* m_player;
    Project* m_project;
    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    QString m_message;
    double m_progress = 0;
    bool m_running = false, m_failed = false, m_applying = false;
};

}  // namespace e360
