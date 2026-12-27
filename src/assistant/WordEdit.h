// Editing by describing: sends what the person wants with a description of the project and small pictures, and turns the
// answer into edits to choose from. The person's own video is kept, to compare with and to go back to.
#pragma once

#include "assistant/Account.h"
#include "assistant/Briefing.h"
#include "assistant/EditPlan.h"
#include "assistant/Looker.h"

#include <QObject>
#include <QVariantList>

namespace e360 {

class WordEdit : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)      // there is footage, and nothing is going on
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool looking READ looking NOTIFY changed)  // still making the pictures, with `progress`; after that it is up to Claude
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    // Each has: name, summary, leftOut, seconds, sections. Empty until asked.
    Q_PROPERTY(QVariantList edits READ edits NOTIFY changed)
    Q_PROPERTY(int current READ current NOTIFY changed)   // the one that is the video now, -1 for the person's own, -2 for neither
    Q_PROPERTY(int pictures READ pictures NOTIFY changed)  // how many would be sent
    Q_PROPERTY(bool speech READ speech NOTIFY changed)     // the transcript would be sent
    Q_PROPERTY(double cost READ cost NOTIFY changed)       // of the last question

public:
    WordEdit(Account* account, Project* project, QObject* parent = nullptr);
    // Gives a clip of the project with its colours, to look at.
    void setPart(std::function<ExportPart(int media)> part) { m_part = std::move(part); }
    // Moments that something else found: media, start, end, why.
    void setMoments(std::function<QVariantList()> moments) { m_moments = std::move(moments); }

    bool running() const { return m_looker.busy() || m_line.busy(); }
    bool ready() const { return !running() && glances() > 0; }
    bool looking() const { return m_looker.busy(); }
    double progress() const { return m_progress; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    QVariantList edits() const;
    int current() const;
    int pictures() const { return glances(); }
    bool speech() const;
    double cost() const { return m_cost; }

    Q_INVOKABLE double estimate(bool several) const;  // dollars
    Q_INVOKABLE void ask(const QString& wish);           // one edit, which becomes the video at once
    Q_INVOKABLE void suggest(const QString& wish = {});  // three to compare
    Q_INVOKABLE void use(int edit);                      // -1 goes back to the person's own video
    Q_INVOKABLE void stop();
    Q_INVOKABLE void forget();                           // the edits, not what was done with them

    static constexpr int kSeveral = 3;

signals:
    void changed();
    void progressChanged();
    void arrived();  // there is something new to look at

private:
    struct Offer {
        EditPlan plan;
        double seconds = 0;
        int sections = 0;
        std::optional<ProjectState> made;  // the project with it, once it was tried
    };
    int glances() const;
    // Whether a plan made for `m_own` still fits the video, though its views, colours or titles may have changed. Then those count.
    bool follow();
    void start(const QString& wish, bool several);
    void send(const std::vector<Glance>& glances, const Looker::Pictures& pictures);
    void onAnswer(const Claude::Answer& answer);
    void say(const QString& message, bool failed);

    Account* m_account;
    Project* m_project;
    std::function<ExportPart(int)> m_part;
    std::function<QVariantList()> m_moments;
    Looker m_looker;
    Claude m_line;
    QString m_wish;
    QStringList m_clips;  // of the project this is about
    bool m_several = false;
    std::vector<std::pair<QString, QString>> m_talk;  // earlier wishes, and what was done
    std::vector<Offer> m_offers;
    std::optional<ProjectState> m_own;  // before any of the offers
    QString m_message;
    bool m_failed = false;
    double m_progress = 0, m_cost = 0;
};

}  // namespace e360
