#include "light/LightCopies.h"

#include "media/PhotoFile.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>

namespace e360 {
namespace {

constexpr const char *kUse = "lightCopies/use", *kAutomatic = "lightCopies/automatic", *kFolders = "lightCopies/folders";
constexpr double kSpare = 2e9;  // bytes to leave free on the disk
const QString kEnding = QStringLiteral(".light.mov");

std::filesystem::path toPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }
QString toQString(const std::filesystem::path& p) { return QString::fromStdU16String(p.generic_u16string()); }

// Only what was made here: nothing else in the folder may ever be deleted.
bool isOurs(const QString& name) {
    static const QRegularExpression pattern(R"( [0-9a-f]{16}\.light\.mov(\.\d+\.part)?$)");
    return pattern.match(name).hasMatch();
}

QFileInfoList filesIn(const QStringList& folders) {
    QFileInfoList out;
    for (const QString& f : folders)
        for (const QFileInfo& file : QDir(f).entryInfoList(QDir::Files))
            if (isOurs(file.fileName())) out << file;
    return out;
}

}  // namespace

LightCopies::LightCopies(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
#ifndef Q_OS_WIN
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->create();
#endif
    const QSettings settings;
    m_use = settings.value(kUse, true).toBool();
    m_automatic = settings.value(kAutomatic, false).toBool();
    m_folders = settings.value(kFolders).toStringList();
    if (m_folders.isEmpty()) m_folders << QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/light copies";
    // Left behind by a crash. One that another window is still writing is newer than this.
    for (const QFileInfo& f : filesIn(m_folders))
        if (f.fileName().endsWith(".part") && f.lastModified().secsTo(QDateTime::currentDateTime()) > 3600) QFile::remove(f.filePath());
    count();
    m_deleting.setInterval(200);
    connect(&m_deleting, &QTimer::timeout, this, &LightCopies::deleteSome);
    connect(project, &Project::changed, this, &LightCopies::look);
    // Asked from the window's thread only.
    player->setLightCopies([this](const std::filesystem::path& clip) -> std::filesystem::path {
        if (!m_use || deleting()) return {};
        const QString c = toQString(clip);
        // Asked before look() has got to a clip that was only just opened, too.
        return toPath(m_known.contains(c) ? m_known[c] : m_missing.contains(c) ? QString() : findCopy(c));
    });
}

LightCopies::~LightCopies() {
    m_player->setLightCopies({});
    if (m_gate) m_gate->stop();
    if (m_thread) m_thread->wait();
}

QString LightCopies::nameFor(const QString& clip) const {
    // Found again after a move to another folder or drive, and not used once the clip has changed.
    const QFileInfo f(clip);
    if (!f.isFile()) return {};
    const QByteArray about = f.fileName().toUtf8() + '\n' + QByteArray::number(f.size()) + '\n' + QByteArray::number(f.lastModified().toMSecsSinceEpoch()) + "\n1";
    return f.completeBaseName() + ' ' + QString::fromLatin1(QCryptographicHash::hash(about, QCryptographicHash::Sha256).toHex().left(16)) + kEnding;
}

QString LightCopies::findCopy(const QString& clip) const {
    const QString name = nameFor(clip);
    if (name.isEmpty()) return {};
    for (const QString& folder : m_folders)
        if (QFileInfo(folder + '/' + name).isFile()) return folder + '/' + name;
    return {};
}

void LightCopies::look() {
    QMap<QString, QString> known;
    QStringList missing;
    int large = 0;
    double toMake = 0;
    for (const Section& m : m_project->state().media) {
        const ClipFacts& f = m_project->facts(m.clip);
        if (!f.usable() || f.pixels < m_least || isPhotoFile(std::filesystem::path(m.clip.toStdU16String()))) continue;
        ++large;
        QString found = m_known.value(m.clip);  // looked for once, as this runs after every small change
        if (found.isEmpty() && !m_missing.contains(m.clip)) found = findCopy(m.clip);
        if (!found.isEmpty()) known[m.clip] = found;
        else {
            missing << m.clip;
            toMake += double(lightCopyBytes(f.pixels, f.fps, f.duration));
        }
    }
    const int ready = int(known.size());
    if (known == m_known && missing == m_missing && large == m_large && toMake == m_toMake) return;
    const bool other = known != m_known;
    m_known = known;
    m_missing = missing;
    m_large = large;
    m_ready = ready;
    m_toMake = toMake;
    // Clips that have left the project need none any more. The one in the works is finished all the same.
    for (qsizetype i = m_queue.size() - 1; i > 0; --i)
        if (!m_missing.contains(m_queue[i])) m_queue.removeAt(i);
    emit changed();
    // Not from inside the project's own change.
    if (other) QMetaObject::invokeMethod(m_player, &Player::filesChanged, Qt::QueuedConnection);
    if (m_automatic)
        for (const QString& c : m_missing)
            if (!m_refused.contains(c) && !m_queue.contains(c)) {
                m_queue << c;
                if (!m_thread) next();
            }
}

void LightCopies::count() {
    m_bytes = 0;
    for (const QFileInfo& f : filesIn(m_folders)) m_bytes += double(f.size());
}

void LightCopies::make() {
    m_error.clear();
    m_refused.clear();
    for (const QString& c : m_missing)
        if (!m_queue.contains(c)) m_queue << c;
    emit changed();
    if (!m_thread) next();
}

void LightCopies::next() {
    if (m_queue.isEmpty() || deleting()) return;
    const QString clip = m_queue.first();
    const ClipFacts& facts = m_project->facts(clip);
    const QString name = nameFor(clip), folder = m_folders.first();
    LightCopyResult refused;
    if (name.isEmpty()) {
        refused.error = tr("The clip is no longer there.").toStdString();
    } else if (!QDir().mkpath(folder)) {
        refused.error = tr("The folder for light copies could not be made. Choose another.").toStdString();
    } else {
        const QStorageInfo disk(folder);
        const double needed = double(lightCopyBytes(facts.pixels, facts.fps, facts.duration)) + kSpare;
        if (disk.isValid() && disk.isReady() && double(disk.bytesAvailable()) < needed)
            refused.error = tr("There is too little room on the drive for light copies. Make room, or choose another folder.").toStdString();
    }
    if (!refused.error.empty()) return onDone(refused);

    m_progress = m_worked = 0;
    m_since.start();
    m_gate = std::make_shared<WorkGate>();
    m_gate->hold(m_busy);
    emit changed();
    emit progressChanged();
    m_thread.reset(QThread::create([this, from = toPath(clip), to = toPath(folder + '/' + name), gate = m_gate, encoder = m_encoder] {
        QElapsedTimer reported;
        const auto progress = [&](double part) {
            if (reported.isValid() && reported.elapsed() < 200) return;
            reported.start();
            QMetaObject::invokeMethod(this, [this, part] {
                m_progress = part;
                emit progressChanged();
            }, Qt::QueuedConnection);
        };
        const LightCopyResult r = makeLightCopy(from, to, m_surface.get(), *gate, progress, encoder);
        QMetaObject::invokeMethod(this, [this, r] { onDone(r); }, Qt::QueuedConnection);
    }));
    m_thread->start(QThread::LowPriority);
}

void LightCopies::onDone(const LightCopyResult& r) {
    if (m_thread) m_thread->wait();
    m_thread.reset();
    m_gate.reset();
    if (!m_queue.isEmpty()) {
        const QString clip = m_queue.takeFirst();
        if (!r.ok && !r.stopped) m_error = QFileInfo(clip).fileName() + ": " + QString::fromStdString(r.error);
        if (r.ok) m_missing.removeAll(clip);  // so that it is looked for again
        else m_refused.insert(clip);
    }
    count();
    emit changed();
    look();
    if (!m_thread) next();
}

double LightCopies::secondsLeft() const {
    const double worked = m_worked + (m_busy ? 0 : double(m_since.isValid() ? m_since.elapsed() : 0) / 1000);
    return worked > 3 && m_progress > 0.01 ? worked * (1 - m_progress) / m_progress : -1;
}

QString LightCopies::clip() const { return m_queue.isEmpty() ? QString() : QFileInfo(m_queue.first()).fileName(); }

void LightCopies::stop() {
    // What was asked for automatically must not start again by itself.
    for (const QString& c : m_missing) m_refused.insert(c);
    if (m_queue.isEmpty()) return;
    if (m_gate) {
        m_queue = {m_queue.first()};  // onDone takes it off
        m_gate->stop();
    } else {
        m_queue.clear();
    }
    emit changed();
}

void LightCopies::setBusy(bool on) {
    if (on == m_busy) return;
    if (m_gate) {
        if (on) m_worked += double(m_since.elapsed()) / 1000;
        else m_since.start();
        m_gate->hold(on);
    }
    m_busy = on;
    emit changed();
}

void LightCopies::setUse(bool on) {
    if (on == m_use) return;
    m_use = on;
    QSettings().setValue(kUse, on);
    emit changed();
    m_player->filesChanged();
}

void LightCopies::setAutomatic(bool on) {
    if (on == m_automatic) return;
    m_automatic = on;
    QSettings().setValue(kAutomatic, on);
    emit changed();
    if (on) make();
}

QString LightCopies::folder() const { return QDir::toNativeSeparators(m_folders.first()); }

void LightCopies::setFolder(const QUrl& url) {
    const QString path = QDir(url.toLocalFile()).absolutePath();
    if (url.toLocalFile().isEmpty() || path == m_folders.first()) return;
    m_folders.removeAll(path);
    m_folders.prepend(path);
    // Forget those with nothing in them.
    for (qsizetype i = m_folders.size() - 1; i > 0; --i)
        if (filesIn({m_folders[i]}).isEmpty()) m_folders.removeAt(i);
    QSettings().setValue(kFolders, m_folders);
    m_error.clear();
    m_missing.clear();  // there may be some in the new folder
    count();
    look();
    emit changed();
}

void LightCopies::deleteAll() {
    if (deleting()) return;
    stop();
    m_player->pause();
    m_deleteTries = 0;
    m_deleting.start();
    m_player->filesChanged();  // back to the originals: Windows keeps a file that is being read
    emit changed();
}

void LightCopies::deleteSome() {
    if (m_thread) return;  // until it has stopped
    bool all = true;
    for (const QFileInfo& f : filesIn(m_folders)) all &= QFile::remove(f.filePath());
    // Another window may be playing one.
    if (!all && ++m_deleteTries < 50) return;
    m_deleting.stop();
    m_known.clear();
    m_missing.clear();
    m_refused.clear();
    if (!all) m_error = tr("Some light copies are in use by another window, and are still there.");
    if (m_automatic) setAutomatic(false);  // or they would all be made again
    count();
    emit changed();
    look();
}

}  // namespace e360
