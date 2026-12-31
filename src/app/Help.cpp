#include "app/Help.h"

#include <QFile>
#include <QRegularExpression>
#include <algorithm>

namespace e360 {

static QString fileText(const QString& name) {
    QFile f(":/help/" + name);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).remove('\r') : QString();
}

// The words as they are read, without the signs that lay them out.
static QString plainText(QString text) {
    static const QRegularExpression link(R"(\[([^\]]*)\]\([^)]*\))"), rule(R"((?m)^\|[ \-|]*\|$)"), start(R"((?m)^(#+ |- |\d+\. |\| ))");
    text.replace(link, "\\1").remove(rule).remove(start).remove("**").remove('`').remove(" |").replace(" | ", ": ");
    return text;
}

static QString anchorOf(const QString& heading) {
    static const QRegularExpression others("[^a-z0-9]+");
    return plainText(heading).toLower().replace(others, "-");
}

Help::Help(QObject* parent) : QObject(parent) {
    QString group;
    const auto lines = fileText("contents.txt").split('\n', Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        if (line.startsWith("# ")) group = line.mid(2).trimmed();
        else m_pages << read(line.trimmed(), group);
    }
}

// The first line is the title. A line "<!-- also: … -->" holds other words people may search for.
// A line that is only ![what it shows](file) is a picture.
Help::Page Help::read(const QString& id, const QString& group) {
    static const QRegularExpression picture(R"(^!\[(.*)\]\((.+)\)$)"), also("^<!-- also: (.*) -->$");
    Page page{id, {}, group, {}, {}};
    Piece now;
    const auto finish = [&] {
        now.text = now.text.trimmed();
        now.plain = plainText(now.text);
        if (!now.text.isEmpty()) page.pieces << now;
        now = {};
    };
    for (const QString& line : fileText(id + ".md").split('\n')) {
        if (const auto m = also.match(line); m.hasMatch()) { page.also = m.captured(1); continue; }
        if (const auto m = picture.match(line); m.hasMatch()) {
            finish();
            page.pieces << Piece{{}, "qrc:/help/" + m.captured(2), m.captured(1), {}, {}, {}};
            continue;
        }
        if (line.startsWith("# ") && page.title.isEmpty()) page.title = line.mid(2).trimmed();
        if (line.startsWith("## ")) {
            finish();
            now.heading = plainText(line.mid(3)).trimmed();
            now.anchor = anchorOf(now.heading);
        }
        now.text += line + '\n';
    }
    finish();
    return page;
}

QVariantList Help::pages() const {
    QVariantList out;
    for (const Page& p : m_pages) out << QVariantMap{{"id", p.id}, {"title", p.title}, {"group", p.group}};
    return out;
}

QVariantList Help::pieces(const QString& id) const {
    QVariantList out;
    for (const Page& p : m_pages)
        if (p.id == id)
            for (const Piece& i : p.pieces) out << QVariantMap{{"text", i.text}, {"picture", i.picture}, {"about", i.about}, {"anchor", i.anchor}};
    return out;
}

QString Help::release(const QString& version) const {
    QString newest;
    for (const Page& p : m_pages)
        if (p.id == "RELEASE_NOTES")
            for (const Piece& i : p.pieces) {
                if (i.heading.isEmpty()) continue;
                const QString text = i.text.section('\n', 1).trimmed();
                if (i.heading.split(' ').last() == version) return text;
                if (newest.isEmpty()) newest = text;
            }
    return newest;
}

QVariantList Help::search(const QString& words) const {
    const auto wanted = words.split(' ', Qt::SkipEmptyParts);
    const auto has = [](const QString& text, const QString& word) { return text.contains(word, Qt::CaseInsensitive); };
    struct Hit { int score; QVariantMap page; };
    QList<Hit> hits;
    for (const Page& p : m_pages) {
        int total = 0, best = 0;
        const Piece* at = nullptr;
        QStringList missing = wanted;
        for (const QString& w : wanted) {
            const int named = has(p.title, w) ? 20 : has(p.also, w) ? 12 : 0;
            total += named;
            if (named) missing.removeAll(w);
        }
        for (const Piece& i : p.pieces) {
            int score = 0;
            for (const QString& w : wanted) {
                if (!has(i.plain, w)) continue;
                score += has(i.heading, w) ? 8 : 2;
                missing.removeAll(w);
            }
            if (score > best) best = score, at = &i;
        }
        if (wanted.isEmpty() || !missing.isEmpty()) continue;
        // The line where the words are, or how the page begins.
        QString excerpt;
        const auto lines = (at ? at : &p.pieces.first())->plain.split('\n', Qt::SkipEmptyParts);
        for (const QString& line : lines) {
            if (line == p.title || line == (at ? at->heading : QString())) continue;
            if (excerpt.isEmpty()) excerpt = line;
            if (std::any_of(wanted.begin(), wanted.end(), [&](const QString& w) { return has(line, w); })) { excerpt = line; break; }
        }
        // Begin close to the first word when it is far along the line.
        for (const QString& w : wanted)
            if (const auto from = excerpt.indexOf(w, 0, Qt::CaseInsensitive); from > 60) {
                excerpt = QStringLiteral("…") + excerpt.mid(excerpt.lastIndexOf(' ', from - 30) + 1);
                break;
            }
        hits << Hit{total + best, {{"id", p.id}, {"title", p.title}, {"anchor", at ? at->anchor : QString()}, {"excerpt", excerpt.trimmed()}}};
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.score > b.score; });
    QVariantList out;
    for (const Hit& h : hits) out << h.page;
    return out;
}

}  // namespace e360
