#include "publish/Publisher.h"

#include <QDir>
#include <QOffscreenSurface>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

namespace e360 {
namespace {

const char* const kTemplates = "publish/templates";
const char* const kPlace = "publish/folder";

std::filesystem::path toPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

bool write(const std::filesystem::path& file, const QByteArray& bytes) {
    QSaveFile out(QString::fromStdU16String(file.u16string()));
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
}

}  // namespace

Publisher::Publisher(Project* project, Exporter* exporter, ThumbnailMaker* thumbnail, Transcript* transcript, Uploader* uploader, QObject* parent)
    : QObject(parent), m_project(project), m_exporter(exporter), m_thumbnail(thumbnail), m_transcript(transcript), m_uploader(uploader) {
#ifndef Q_OS_WIN
    m_surface = std::make_shared<QOffscreenSurface>();
    m_surface->create();
#endif
    connect(project, &Project::changed, this, &Publisher::changed);
    connect(transcript, &Transcript::changed, this, &Publisher::changed);
    connect(exporter, &Exporter::finished, this, [this](bool ok) { if (ok) m_uploader->videoMade(m_exporter->result().toLocalFile()); });
}

void Publisher::edit(const char* name, QString Publish::*what, const QString& v) {
    m_project->editPublish(name, [&](Publish& p) { p.*what = v; });
}

QString Publisher::wholeDescription() const { return fullDescription(now(), m_project->state().chapters, m_project->timelineLength()); }

std::vector<Problem> Publisher::found() const {
    return problemsOf(now(), m_project->state().chapters,
                      {m_project->timelineLength(), m_project->shape() == "16:9", hasThumbnail(), hasCaptions(), m_transcript->unread() > 0});
}

QVariantList Publisher::problems() const {
    QVariantList out;
    for (const Problem& p : found()) out << QVariantMap{{"text", p.text}, {"stops", p.stops}, {"fix", p.fix}, {"at", p.at}};
    return out;
}

bool Publisher::ready() const {
    const auto all = found();
    return std::none_of(all.begin(), all.end(), [](const Problem& p) { return p.stops; });
}

QUrl Publisher::place() const {
    QString folder = QSettings().value(kPlace).toString();
    if (folder.isEmpty() || !QDir(folder).exists()) folder = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (folder.isEmpty() || !QDir(folder).exists()) folder = QDir::homePath();
    return QUrl::fromLocalFile(folder);
}

void Publisher::setPlace(const QUrl& folder) {
    QSettings().setValue(kPlace, folder.toLocalFile());
    emit placeChanged();
}

// ---- Templates

QStringList Publisher::templates() const {
    QStringList out;
    for (const QVariant& v : QSettings().value(kTemplates).toList()) out << v.toMap()["name"].toString();
    return out;
}

void Publisher::useTemplate(int index) {
    const QVariantList all = QSettings().value(kTemplates).toList();
    if (index < 0 || index >= all.size()) return;
    const QVariantMap m = all[index].toMap();
    m_project->editPublish({}, [&](Publish& p) {
        if (p.title.trimmed().isEmpty()) p.title = m["title"].toString();
        p.description = m["description"].toString();
        p.tags = m["tags"].toString();
        p.playlist = m["playlist"].toString();
    });
}

void Publisher::saveTemplate(const QString& name) {
    const QString called = name.simplified();
    if (called.isEmpty()) return;
    QVariantList all = QSettings().value(kTemplates).toList();
    all.removeIf([&](const QVariant& v) { return v.toMap()["name"].toString().compare(called, Qt::CaseInsensitive) == 0; });
    all << QVariantMap{{"name", called}, {"title", title()}, {"description", description()}, {"tags", tags()}, {"playlist", playlist()}};
    QSettings().setValue(kTemplates, all);
    emit templatesChanged();
}

void Publisher::removeTemplate(int index) {
    QVariantList all = QSettings().value(kTemplates).toList();
    if (index < 0 || index >= all.size()) return;
    all.removeAt(index);
    QSettings().setValue(kTemplates, all);
    emit templatesChanged();
}

// ---- The folder

QUrl Publisher::makeFolder() {
    if (!ready() || !m_exporter->ready()) return {};
    const QStringList words = tagList(tags());
    QString text = tr("TITLE") + '\n' + title().trimmed() + "\n\n" + tr("DESCRIPTION") + '\n' + wholeDescription() + '\n';
    if (!words.isEmpty()) text += '\n' + tr("TAGS") + '\n' + words.join(", ") + '\n';
    if (!playlist().trimmed().isEmpty()) text += '\n' + tr("PLAYLIST") + '\n' + playlist().trimmed() + '\n';
#ifdef Q_OS_WIN
    text.replace('\n', "\r\n");
#endif
    // Everything is copied now, so that the project can change while this waits in the queue. None of it is worth losing a
    // finished video for, so whatever goes wrong here is only told.
    return m_exporter->addYoutube(place(), fileNameOf(title()), [&](ExportTask& task) {
        task.finish = [folder = task.folder, details = text.toUtf8(), captions = hasCaptions() ? m_transcript->subtitles() : QByteArray(),
                       still = m_thumbnail->finished(), surface = m_surface](const std::vector<ExportResult>& made) {
            ExportResult r;
            r.ok = true;
            r.output = made.front().output;
            QStringList lost;
            if (!write(folder / "details.txt", details)) lost << tr("the details");
            if (!captions.isEmpty() && !write(folder / "captions.srt", captions)) lost << tr("the captions");
            if (still) {
                StillPainter painter(surface.get());
                Still picture = *still;
                if (const QString problem = ThumbnailMaker::write(painter, picture, QString::fromStdU16String((folder / "thumbnail.jpg").u16string())); !problem.isEmpty()) lost << tr("the thumbnail");
            }
            if (!lost.isEmpty()) r.warning = tr("The video is fine, but this is missing from the folder: %1.").arg(lost.join(", ")).toStdString();
            return r;
        };
    });
}

QUrl Publisher::upload(const QString& privacy, const QDateTime& publishAt, bool forChildren) {
    const QUrl folder = makeFolder();
    if (folder.isEmpty()) return {};
    const QString in = folder.toLocalFile() + '/';
    Upload u;
    u.state = Upload::State::Making;
    u.video = in + fileNameOf(title()) + m_exporter->suffix();
    if (hasThumbnail()) u.thumbnail = in + "thumbnail.jpg";
    if (hasCaptions()) u.captions = in + "captions.srt";
    u.title = title().trimmed();
    u.description = wholeDescription();
    u.tags = tagList(tags());
    u.playlist = playlist().trimmed();
    u.privacy = privacy;
    u.publishAt = publishAt;
    u.forChildren = forChildren;
    m_uploader->add(u);
    return folder;
}

}  // namespace e360
