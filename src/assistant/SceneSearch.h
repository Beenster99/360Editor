// Finding footage by what is in it. Every clip is looked at once: small pictures of it are described in words, which are kept.
// A search after that is only words: the descriptions, what is said, and what the person looks for.
#pragma once

#include "assistant/Account.h"
#include "assistant/Looker.h"
#include "project/Project.h"

#include <QObject>
#include <QVariantList>
#include <map>

namespace e360 {

struct Sight {
    double time = 0;  // seconds of the clip
    QString text;     // what can be seen; empty when that couldn't be told
};
std::vector<double> timesToSee(double duration);
QByteArray packSights(const std::vector<Sight>& sights);
std::vector<Sight> unpackSights(const QByteArray& bytes);  // nothing when they are damaged

class SceneSearch : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)      // there is footage, and nothing is going on
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)  // still getting to know the clips, with `progress`
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(int pictures READ pictures NOTIFY changed)  // how many of the clips are still to be looked at
    Q_PROPERTY(double cost READ cost NOTIFY changed)       // of the last search
    // Each has: clip (its name), time, start, end (clip time), why, picture. The best first.
    Q_PROPERTY(QVariantList found READ found NOTIFY changed)

public:
    SceneSearch(Account* account, Project* project, QObject* parent = nullptr);
    void setPart(std::function<ExportPart(int media)> part) { m_part = std::move(part); }
    // What is known about clips is kept here. Without it, until the program ends.
    void keepIn(const QString& folder) { m_folder = folder; }

    bool running() const { return m_going; }
    bool ready() const { return !m_going && anything(); }
    bool looking() const { return m_going && m_total > 0; }
    double progress() const { return m_total ? double(m_seen) / m_total : 0; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    int pictures() const { return int(missing().size()); }
    double cost() const { return m_cost; }
    QVariantList found() const;

    Q_INVOKABLE double estimate() const;  // dollars for the next search, with the looking it still needs
    Q_INVOKABLE void find(const QString& what);
    Q_INVOKABLE void stop();             // what was seen so far is kept
    Q_INVOKABLE void show(int index);    // in its clip, marked with Start here and End here
    Q_INVOKABLE void add(int index);     // at the end of the timeline, with the view turned to it

    static constexpr int kAtOnce = 20;   // pictures in one question
    static constexpr int kMostFound = 24;

signals:
    void changed();

private:
    struct Place { QString clip; double time; };
    struct Found { QString clip; double time, start, end; CameraPose view; QString why, picture; };
    bool anything() const;
    const std::vector<Sight>& known(const QString& clip) const;  // reads them from the folder the first time
    std::vector<Place> missing() const;
    int mediaOf(const QString& clip) const;
    void next();  // some more pictures, or the question itself
    void describe(const std::vector<Place>& places, const Looker::Pictures& pictures);
    void learn(const std::vector<Place>& places, const QStringList& texts);
    void askForIt();
    void drawFound();
    void say(const QString& message, bool failed);

    Account* m_account;
    Project* m_project;
    std::function<ExportPart(int)> m_part;
    Looker m_looker;
    Claude m_line;
    QString m_folder, m_what, m_message;
    QStringList m_clips;  // of the project that is being searched
    mutable std::map<QString, std::vector<Sight>> m_known;
    std::vector<Found> m_found;
    int m_total = 0, m_seen = 0;
    double m_cost = 0;
    bool m_going = false, m_failed = false;
};

}  // namespace e360
