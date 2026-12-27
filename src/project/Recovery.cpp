#include "project/Recovery.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>
#include <QUuid>
#include <utility>

namespace e360 {

QString Recovery::Copy::from() const {
    QFile f(base + ".from");
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void Recovery::Copy::remove() {
    QFile::remove(work());
    QFile::remove(base + ".from");
}

std::unique_ptr<QLockFile> Recovery::take(const QString& base) {
    auto lock = std::make_unique<QLockFile>(base + ".lock");
    lock->setStaleLockTime(0);  // however old, it counts for as long as its program runs
    return lock->tryLock(0) ? std::move(lock) : nullptr;
}

Recovery::Recovery(Project* project, QObject* parent) : QObject(parent), m_project(project) {
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, [this] {
        if (!keep() && !std::exchange(m_told, true)) emit failed();
    });
    connect(project, &Project::changed, this, [this] {
        // Not put off by further changes, so long work without a pause is kept too.
        if (m_mine.lock && !m_soon.isActive()) m_soon.start();
    });
    // What was left behind stays until this run has a copy of its own. That can take a while, when a clip has to be found
    // first, and never happens when the person gives up looking.
    connect(project, &Project::recovered, this, [this](const QString& copy) {
        if (m_found && m_found->work() == copy && keep()) forget();
    });
}

Recovery::~Recovery() {
    if (m_mine.lock) m_mine.remove();
}

void Recovery::start(const QString& folder, int delayMs) {
    if (m_mine.lock || !QDir().mkpath(folder)) return;
    const QDir dir(folder);
    QStringList names;
    for (const QFileInfo& f : dir.entryInfoList({"*.360project", "*.lock"}, QDir::Files, QDir::Time))
        if (!names.contains(f.completeBaseName())) names << f.completeBaseName();
    QDateTime newest;
    for (const QString& name : names) {
        Copy copy{dir.filePath(name), {}};
        copy.lock = take(copy.base);
        const QFileInfo work(copy.work());
        // One of another window that is still open, or one that was tidied up. The others wait for their turn.
        if (!copy.lock || !work.exists() || (newest.isValid() && work.lastModified() <= newest)) continue;
        newest = work.lastModified();
        m_found = std::move(copy);
    }
    m_mine.base = dir.filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_mine.lock = take(m_mine.base);
    m_soon.setInterval(delayMs);
    emit changed();
}

QString Recovery::found() const {
    if (!m_found) return {};
    const QString from = m_found->from();
    return from.isEmpty() ? tr("New project") : QFileInfo(from).completeBaseName();
}

QString Recovery::foundWhen() const {
    return m_found ? QLocale().toString(QFileInfo(m_found->work()).lastModified(), QLocale::ShortFormat) : QString();
}

bool Recovery::keep() {
    if (!m_mine.lock) return false;
    if (!m_project->dirty()) {
        m_mine.remove();
        return true;
    }
    QSaveFile from(m_mine.base + ".from");
    if (from.open(QIODevice::WriteOnly)) {
        from.write(m_project->file().toUtf8());
        from.commit();
    }
    return m_project->saveCopy(m_mine.work());
}

void Recovery::open() {
    if (m_found) m_project->recover(m_found->work(), m_found->from());
}

void Recovery::forget() {
    if (!m_found) return;
    m_found->remove();
    m_found.reset();
    emit changed();
}

}  // namespace e360
