#include "app/Help.h"

#include <QDir>
#include <QFile>

namespace e360 {

// Files are named NN-id.md; NN sets the order and the first heading is the title.
Help::Help(QObject* parent) : QObject(parent) {
    const auto files = QDir(":/help").entryList({"*.md"}, QDir::Files, QDir::Name);
    for (const QString& f : files) {
        const QString id = f.chopped(3);
        const QString title = text(id).section('\n', 0, 0).remove(0, 2).trimmed();
        m_pages.append(QVariantMap{{"id", id}, {"title", title}});
    }
}

QString Help::text(const QString& id) const {
    QFile f(":/help/" + id + ".md");
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

QStringList Help::search(const QString& words) const {
    const auto parts = words.split(' ', Qt::SkipEmptyParts);
    QStringList out;
    for (const auto& p : m_pages) {
        const QString id = p.toMap()["id"].toString(), body = text(id);
        if (std::all_of(parts.begin(), parts.end(), [&](const QString& w) { return body.contains(w, Qt::CaseInsensitive); }))
            out << id;
    }
    return out;
}

}  // namespace e360
