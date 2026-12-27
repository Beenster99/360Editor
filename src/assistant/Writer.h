// Writes what goes with the finished video: titles to choose from, a description, tags, chapters, and words for a voice-over.
// Nothing of it is in the project until the person takes it.
#pragma once

#include "assistant/Account.h"
#include "assistant/Looker.h"
#include "project/Project.h"

#include <QObject>
#include <QVariantList>

namespace e360 {

class Writer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)      // there is a video, and nothing is going on
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(int pictures READ pictures NOTIFY changed)  // how many would be sent
    Q_PROPERTY(double cost READ cost NOTIFY changed)       // of the last question
    Q_PROPERTY(bool written READ written NOTIFY changed)   // the details below are there
    Q_PROPERTY(QStringList titles READ titles NOTIFY changed)
    Q_PROPERTY(QString description READ description NOTIFY changed)
    Q_PROPERTY(QString tags READ tags NOTIFY changed)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY changed)  // each has: start (of the timeline), name

public:
    Writer(Account* account, Project* project, QObject* parent = nullptr);
    void setPart(std::function<ExportPart(int section)> part) { m_part = std::move(part); }

    bool running() const { return m_looker.busy() || m_line.busy(); }
    bool ready() const { return !running() && m_project->sectionCount() > 0 && m_project->timelineReady(); }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    int pictures() const { return int(moments().size()); }
    double cost() const { return m_cost; }
    bool written() const { return m_written; }
    QStringList titles() const { return m_titles; }
    QString description() const { return m_description; }
    QString tags() const { return m_tags; }
    QVariantList chapters() const;

    Q_INVOKABLE double estimate() const;                 // dollars
    Q_INVOKABLE void write(const QString& about);         // the details; `about` is what the person wants to be known
    Q_INVOKABLE void writeSpeech(const QString& about);   // a text to be read aloud, see spoken()
    // Puts these on the Publish screen, as one change. A title of -1 leaves the title that is there.
    Q_INVOKABLE void use(int title, bool description, bool tags, bool chapters);
    Q_INVOKABLE void stop();

signals:
    void changed();
    void spoken(const QString& text);
    void arrived();  // there is something new to look at

private:
    struct Moment { int section; double clip, timeline; };
    std::vector<Moment> moments() const;
    void start(const QString& about, bool speech);
    void send(const std::vector<Moment>& moments, const Looker::Pictures& pictures);
    void say(const QString& message, bool failed);

    Account* m_account;
    Project* m_project;
    std::function<ExportPart(int)> m_part;
    Looker m_looker;
    Claude m_line;
    QString m_about, m_message;
    QStringList m_clips;  // of the project this is about
    bool m_speech = false, m_failed = false, m_written = false;
    double m_cost = 0;
    QStringList m_titles;
    QString m_description, m_tags;
    std::vector<Chapter> m_chapters;
};

// Within YouTube's rules: the first at 0:00, each at least 10 seconds, three or more, or else none.
std::vector<Chapter> chaptersThatCount(std::vector<Chapter> chapters, double seconds);
// `written`, with those lines of `before` that have to stay: links, and where the chapters go.
QString withKeptLines(const QString& written, const QString& before);

}  // namespace e360
