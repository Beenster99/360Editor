#include "assistant/WordEdit.h"

#include <QJsonArray>
#include <algorithm>

namespace e360 {

constexpr size_t kTalk = 6;  // earlier wishes that are still worth telling

WordEdit::WordEdit(Account* account, Project* project, QObject* parent) : QObject(parent), m_account(account), m_project(project) {
    connect(project, &Project::changed, this, [this] {
        // Another project has nothing to do with these.
        if (m_own && std::none_of(m_project->state().media.begin(), m_project->state().media.end(), [&](const Section& m) {
                return std::any_of(m_own->media.begin(), m_own->media.end(), [&](const Section& was) { return was.clip == m.clip; });
            }))
            forget();
        emit changed();
    });
}

int WordEdit::glances() const { return int(spreadGlances(*m_project, glancesFor(*m_project)).size()); }

bool WordEdit::speech() const {
    const auto& media = m_project->state().media;
    return std::any_of(media.begin(), media.end(), [](const Section& m) { return !m.settings.value("words.said").toString().isEmpty(); });
}

double WordEdit::estimate(bool several) const {
    const auto letters = editRules().size() + 1500 + describeProject(*m_project).size() + describeSpeech(*m_project).size();
    return roughCost(m_account->chosen(), letters, glances() * pictureTokens(Looker::kLarge.width(), Looker::kLarge.height()), several ? 9000 : 4000);
}

QVariantList WordEdit::edits() const {
    QVariantList out;
    for (const Offer& o : m_offers) out << QVariantMap{{"name", o.plan.name}, {"summary", o.plan.summary}, {"leftOut", o.plan.leftOut}, {"seconds", o.seconds}, {"sections", o.sections}};
    return out;
}

int WordEdit::current() const {
    if (!m_own || m_project->state() == *m_own) return -1;
    for (size_t i = 0; i < m_offers.size(); ++i)
        if (m_offers[i].made && m_project->state() == *m_offers[i].made) return int(i);
    return -2;
}

void WordEdit::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit changed();
}

void WordEdit::ask(const QString& wish) {
    if (!wish.trimmed().isEmpty()) start(wish.trimmed(), false);
}
void WordEdit::suggest(const QString& wish) { start(wish.trimmed(), true); }

void WordEdit::start(const QString& wish, bool several) {
    if (!ready() || !m_account->ready() || !m_part) return;
    m_wish = wish;
    m_several = several;
    m_cost = 0;
    m_progress = 0;
    const auto chosen = spreadGlances(*m_project, glancesFor(*m_project));
    std::vector<Look> looks;
    for (const Glance& g : chosen) {
        const ClipFacts& facts = m_project->facts(m_project->state().media[size_t(g.media)].clip);
        looks.push_back({m_part(g.media), g.time, facts.is360, facts.camera});
    }
    // The answer counts sections and clips as they are now.
    m_own = m_project->state();
    m_offers.clear();
    m_looker.look(std::move(looks), Looker::kLarge, [this](double done) { m_progress = done; emit progressChanged(); },
                  [this, chosen](const Looker::Pictures& pictures, const QString& error) {
                      if (!error.isEmpty()) return say(error, true);
                      send(chosen, pictures);
                  });
    say({}, false);
    emit progressChanged();
}

bool WordEdit::follow() {
    const ProjectState& now = m_project->state();
    const auto same = [](const std::vector<Section>& a, const std::vector<Section>& b, bool cuts) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](const Section& x, const Section& y) { return x.clip == y.clip && (!cuts || (x.trimStart == y.trimStart && x.trimEnd == y.trimEnd && x.speed == y.speed)); });
    };
    if (!m_own || !same(m_own->media, now.media, false) || !same(m_own->sections, now.sections, true)) return false;
    m_own = now;
    return true;
}

void WordEdit::send(const std::vector<Glance>& chosen, const Looker::Pictures& pictures) {
    if (!follow()) return say(tr("The video was changed in the meantime. Ask again."), true);
    Question q;
    q.system = editRules();
    q.schema = editSchema();
    q.most = m_several ? 64000 : 32000;
    q.content << textBlock("<project>\n" + describeProject(*m_project) + "\n</project>");
    if (const QString said = describeSpeech(*m_project); !said.isEmpty()) q.content << textBlock("<speech>\nWhat is said, in seconds of each clip.\n" + said + "\n</speech>");
    if (m_moments) {
        QStringList lines;
        for (const QVariant& v : m_moments()) {
            const QVariantMap m = v.toMap();
            lines << QString("Clip %1, %2 to %3: %4").arg(m["media"].toInt() + 1).arg(m["start"].toDouble(), 0, 'f', 1).arg(m["end"].toDouble(), 0, 'f', 1).arg(m["why"].toString());
        }
        if (!lines.isEmpty()) q.content << textBlock("<moments>\nMoments the program found by itself.\n" + lines.join('\n') + "\n</moments>");
    }
    for (size_t i = 0; i < chosen.size() && i < pictures.size(); ++i) {
        if (pictures[i].isEmpty()) continue;
        q.content << textBlock(captionOf(chosen[i], *m_project) + ":") << pictureBlock(pictures[i]);
    }
    if (!m_talk.empty()) {
        QString talk = "<earlier>\nWhat the person asked before, and what was done. The project above already has what they kept of it.\n";
        for (const auto& [wish, done] : m_talk) talk += "Asked: " + wish + "\nDone: " + done + "\n";
        q.content << textBlock(talk + "</earlier>");
    }
    QString task;
    if (m_several) {
        task = QString("Make %1 edits that differ clearly in length, pace or what they are about, so that the person can compare them and choose.").arg(kSeveral);
        task += m_wish.isEmpty() ? " The person has not said what they want: show what this footage could become." : " This is what the person wants:\n<wish>\n" + m_wish + "\n</wish>";
    } else {
        task = "Make one edit. This is what the person wants:\n<wish>\n" + m_wish + "\n</wish>";
    }
    q.content << textBlock(task);
    m_account->ask(m_line, q, [this](const Claude::Answer& a) { onAnswer(a); });
    emit changed();
}

void WordEdit::onAnswer(const Claude::Answer& a) {
    m_cost = a.cost;
    if (!a.problem.isEmpty()) return say(a.problem, true);
    const bool fits = follow();  // people look around while they wait
    for (const auto& v : a.value["edits"].toArray()) {
        Offer o{readPlan(v.toObject())};
        const PlannedTimeline made = sectionsOf(o.plan, *m_project, *m_own);
        if (made.sections.empty()) continue;
        for (const Section& s : made.sections) {
            const double end = s.trimEnd < 0 ? m_project->facts(s.clip).duration : s.trimEnd;
            o.seconds += Pace(s.trimStart, end, s.speed).watched(end) - s.trimStart;
        }
        o.sections = int(made.sections.size());
        m_offers.push_back(std::move(o));
        if (!m_several) break;
    }
    if (m_offers.empty()) {
        const QString why = a.value["answer"].toString().trimmed();
        return say(why.isEmpty() ? tr("Nothing came of this. Try it in other words.") : why, true);
    }
    if (!fits) say(tr("You changed the video while Claude was thinking. Undo that to use what it made."), true);  // it has been paid for
    else if (m_several) say({}, false);
    else use(0);
    emit arrived();
}

void WordEdit::use(int i) {
    const int now = current();
    if (!m_own || running() || i < -1 || i >= int(m_offers.size()) || i == now) return;
    if (now == -2) return say(tr("You have changed the video since. Undo that to compare again, or ask for something new."), true);
    // Every edit is made from the person's own video, whichever shows now.
    const ProjectState own = *m_own;
    if (i < 0 ? !m_project->replaceTimeline(own.sections, [&](ProjectState& s) { s = own; }) : !applyPlan(m_offers[size_t(i)].plan, *m_project, own))
        return say(tr("The clip is still opening. Try again in a moment."), true);
    if (i < 0) return say({}, false);
    Offer& o = m_offers[size_t(i)];
    o.made = m_project->state();
    const auto said = std::pair{m_wish.isEmpty() ? QString("suggestions") : m_wish, o.plan.summary};
    if (m_talk.empty() || m_talk.back() != said) m_talk.push_back(said);
    if (m_talk.size() > kTalk) m_talk.erase(m_talk.begin());
    say({}, false);
}

void WordEdit::stop() {
    m_looker.stop();
    m_line.stop();
    say({}, false);
}

void WordEdit::forget() {
    stop();
    m_offers.clear();
    m_talk.clear();
    m_own.reset();
    emit changed();
}

}  // namespace e360
