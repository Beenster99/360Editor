// The first things to do with the first clip, one at a time on a small card. Each is ticked off when the person has done it,
// in whatever way and order. Kept in the program's own settings.
#pragma once

#include "export/Exporter.h"
#include "project/Project.h"

#include <QSet>

namespace e360 {

class FirstSteps : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool showing READ showing NOTIFY changed)
    Q_PROPERTY(bool on READ on NOTIFY changed)  // or put away
    // The one that comes next: number (from 1), of, title, words, help (a page). After the last: number 0.
    Q_PROPERTY(QVariantMap step READ step NOTIFY changed)

public:
    FirstSteps(Player* player, Project* project, Exporter* exporter, QObject* parent = nullptr);

    void begin();  // shows them, unless they were put away before. Until then nothing is shown or kept
    bool showing() const { return m_on && m_player->loaded(); }
    bool on() const { return m_on; }
    QVariantMap step() const;
    Q_INVOKABLE void did(const QString& id);  // what only the window sees
    Q_INVOKABLE void skip();
    Q_INVOKABLE void close();
    Q_INVOKABLE void again();  // from the beginning

signals:
    void changed();

private:
    int next() const;
    void look();
    void keep() const;

    Player* m_player;
    Project* m_project;
    QSet<QString> m_done;
    bool m_on = false;
};

}  // namespace e360
