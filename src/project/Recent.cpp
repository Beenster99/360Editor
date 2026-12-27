#include "project/Recent.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>

namespace e360 {

constexpr const char* kKey = "recentProjects";
constexpr qsizetype kMost = 10;

Recent::Recent(QObject* parent) : QObject(parent), m_files(QSettings().value(kKey).toStringList()) {}

QVariantList Recent::projects() const {
    QVariantList out;
    for (const QString& file : m_files)
        if (const QFileInfo f(file); f.isFile())
            out << QVariantMap{{"name", f.completeBaseName()}, {"folder", QDir::toNativeSeparators(f.absolutePath())}, {"url", QUrl::fromLocalFile(file)}};
    return out;
}

void Recent::add(const QString& file) {
    const QString path = QFileInfo(file).absoluteFilePath();
    QStringList files = m_files;
    files.removeAll(path);
    files.prepend(path);
    keep(files.mid(0, kMost));
}

void Recent::clear() { keep({}); }

void Recent::keep(const QStringList& files) {
    m_files = files;
    QSettings().setValue(kKey, m_files);
    emit changed();
}

}  // namespace e360
