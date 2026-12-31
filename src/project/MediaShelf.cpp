#include "project/MediaShelf.h"

#include "project/Project.h"

#include <QFileInfo>
#include <QSettings>
#include <algorithm>
#include <utility>

namespace e360 {
namespace {

const QString kGroup = "mediaBase";

void keep(const QString& name, const QVariant& value) {
    QSettings s;
    s.beginGroup(kGroup);
    s.setValue(name, value);
}

double lengthOf(const QVariantMap& i) { return i["kind"] == "photo" ? 0 : i["length"].toDouble(); }  // a photo has no length of its own

}  // namespace

bool nameBefore(const QString& a, const QString& b) {
    qsizetype i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (a[i].isDigit() && b[j].isDigit()) {
            const auto number = [](const QString& s, qsizetype& at) {
                while (at < s.size() && s[at].isDigit() && s[at].digitValue() == 0) ++at;
                const qsizetype from = at;
                while (at < s.size() && s[at].isDigit()) ++at;
                return s.mid(from, at - from);
            };
            const QString x = number(a, i), y = number(b, j);
            if (x.size() != y.size()) return x.size() < y.size();
            if (x != y) return x < y;
            continue;
        }
        const QChar x = a[i++].toCaseFolded(), y = b[j++].toCaseFolded();
        if (x == y) continue;
        const int c = QString(x).localeAwareCompare(QString(y));
        return c ? c < 0 : x < y;
    }
    return a.size() - i < b.size() - j;
}

MediaShelf::MediaShelf(Project* project, QObject* parent) : QObject(parent), m_project(project) {
    QSettings s;
    s.beginGroup(kGroup);
    if (const QString v = s.value("order").toString(); kOrders.contains(v)) m_order = v;
    if (const QString v = s.value("look").toString(); kLooks.contains(v)) m_look = v;
    m_backwards = s.value("backwards").toBool();
    connect(project, &Project::mediaChanged, this, &MediaShelf::renew);
    connect(project, &Project::soundsChanged, this, &MediaShelf::renew);
    connect(project, &Project::started, this, [this] {
        m_search.clear();
        m_only = "all";
        m_known.clear();
        m_restarted = true;
    });
    connect(project, &Project::changed, this, [this] {
        if (std::exchange(m_restarted, false)) renew();  // even when the lists are the same as before
    });
    renew();
}

void MediaShelf::renew() {
    QVariantList all;
    QSet<QString> files;
    const auto take = [&](QVariantMap item, const QString& file, const QString& kind, int index, double date) {
        item.insert({{"id", file}, {"kind", item["problem"].toString().isEmpty() ? kind : "broken"}, {"index", index}, {"date", date > 0 ? date : fileDate(file)}});
        files << file;
        all << item;
    };
    const QVariantList& media = m_project->media();
    for (int i = 0; i < media.size(); ++i) {
        const QVariantMap m = media[i].toMap();
        take(m, m["clip"].toString(), m["photo"].toBool() ? "photo" : m["is360"].toBool() ? "sphere" : "video", i, m["stamp"].toDouble());
    }
    for (const QVariant& v : m_project->sounds()) {
        const QVariantMap s = v.toMap();
        take(s, s["file"].toString(), "sound", -1, 0);
    }
    m_total = int(all.size());
    m_new = (m_new + (files - m_known)) & files;
    m_known = files;
    m_dates.removeIf([&](const auto& d) { return !files.contains(d.key()); });

    // Nobody should have to look for what they have just added.
    for (const QVariant& v : all) {
        const QVariantMap item = v.toMap();
        const QString id = item["id"].toString();
        if (!m_new.contains(id)) continue;
        if (!shows(item)) {
            m_only = "all";
            m_search.clear();
        }
        if (item["kind"] == "sound" ? !item["reading"].toBool() : item["length"].toDouble() > 0 || item["kind"] == "broken") m_new.remove(id);
    }

    m_items.clear();
    std::copy_if(all.begin(), all.end(), std::back_inserter(m_items), [&](const QVariant& v) { return shows(v.toMap()); });
    const auto before = [&](const QVariant& v, const QVariant& w) {
        const QVariantMap a = v.toMap(), b = w.toMap();
        if (m_order == "kind") {
            static const QStringList kinds{"sphere", "video", "photo", "sound", "broken"};
            const auto x = kinds.indexOf(a["kind"].toString()), y = kinds.indexOf(b["kind"].toString());
            if (x != y) return x < y;
        }
        if (m_order == "length" && lengthOf(a) != lengthOf(b)) return lengthOf(a) < lengthOf(b);
        if (m_order == "date" && a["date"] != b["date"]) return a["date"].toDouble() < b["date"].toDouble();
        return nameBefore(a["name"].toString(), b["name"].toString());
    };
    if (m_order != "added") std::stable_sort(m_items.begin(), m_items.end(), before);
    if (m_backwards) std::reverse(m_items.begin(), m_items.end());
    emit changed();
}

bool MediaShelf::shows(const QVariantMap& item) const {
    const QString kind = item["kind"].toString();
    // Which kind of video it is shows only once it has been read.
    const bool unread = kind == "video" && item["length"].toDouble() <= 0;
    if (m_only == "unused" ? item["used"].toBool() : m_only != "all" && m_only != kind && !(unread && m_only == "sphere")) return false;
    const QString name = item["name"].toString();
    const QStringList words = m_search.split(' ', Qt::SkipEmptyParts);
    return std::all_of(words.begin(), words.end(), [&](const QString& w) { return name.contains(w, Qt::CaseInsensitive); });
}

double MediaShelf::fileDate(const QString& file) {
    if (const auto it = m_dates.constFind(file); it != m_dates.constEnd()) return *it;
    const QDateTime t = QFileInfo(file).lastModified();
    return *m_dates.insert(file, t.isValid() ? double(t.toSecsSinceEpoch()) : 0);
}

void MediaShelf::setSearch(const QString& v) {
    if (v == m_search) return;
    m_search = v;
    renew();
}

void MediaShelf::setOnly(const QString& v) {
    if (v == m_only || !kOnly.contains(v)) return;
    m_only = v;
    renew();
}

void MediaShelf::showAll() {
    if (!narrowed()) return;
    m_search.clear();
    m_only = "all";
    renew();
}

void MediaShelf::setOrder(const QString& v) {
    if (v == m_order || !kOrders.contains(v)) return;
    m_order = v;
    keep("order", v);
    renew();
}

void MediaShelf::setBackwards(bool v) {
    if (v == m_backwards) return;
    m_backwards = v;
    keep("backwards", v);
    renew();
}

void MediaShelf::setLook(const QString& v) {
    if (v == m_look || !kLooks.contains(v)) return;
    m_look = v;
    keep("look", v);
    emit changed();
}

}  // namespace e360
