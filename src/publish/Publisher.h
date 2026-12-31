// The Publish screen: what is written beside the video, the check, and a folder with everything that goes up.
#pragma once

#include "export/Exporter.h"
#include "publish/Details.h"
#include "thumbnail/ThumbnailMaker.h"
#include "words/Transcript.h"
#include "youtube/Uploader.h"

namespace e360 {

class Publisher : public QObject {
    Q_OBJECT
    // Part of the project, like the edit itself.
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY changed)
    Q_PROPERTY(QString description READ description WRITE setDescription NOTIFY changed)
    Q_PROPERTY(QString tags READ tags WRITE setTags NOTIFY changed)
    Q_PROPERTY(QString playlist READ playlist WRITE setPlaylist NOTIFY changed)
    // How much of each is used, and how much there is.
    Q_PROPERTY(int titleUsed READ titleUsed NOTIFY changed)
    Q_PROPERTY(int descriptionUsed READ descriptionUsed NOTIFY changed)  // with the chapters
    Q_PROPERTY(int tagsUsed READ tagsUsed NOTIFY changed)
    Q_PROPERTY(int mostTitle READ mostTitle CONSTANT)
    Q_PROPERTY(int mostDescription READ mostDescription CONSTANT)
    Q_PROPERTY(int mostTags READ mostTags CONSTANT)
    Q_PROPERTY(bool hasThumbnail READ hasThumbnail NOTIFY changed)
    Q_PROPERTY(bool hasCaptions READ hasCaptions NOTIFY changed)
    // Each has what e360::Problem has, by the same names.
    Q_PROPERTY(QVariantList problems READ problems NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)  // nothing that YouTube would refuse
    Q_PROPERTY(QStringList templates READ templates NOTIFY templatesChanged)
    Q_PROPERTY(QUrl place READ place WRITE setPlace NOTIFY placeChanged)  // the folder that the folder is made in

public:
    Publisher(Project* project, Exporter* exporter, ThumbnailMaker* thumbnail, Transcript* transcript, Uploader* uploader, QObject* parent = nullptr);

    QString title() const { return now().title; }
    void setTitle(const QString& v) { edit("title", &Publish::title, v); }
    QString description() const { return now().description; }
    void setDescription(const QString& v) { edit("description", &Publish::description, v); }
    QString tags() const { return now().tags; }
    void setTags(const QString& v) { edit("tags", &Publish::tags, v); }
    QString playlist() const { return now().playlist; }
    void setPlaylist(const QString& v) { edit("playlist", &Publish::playlist, v); }
    int titleUsed() const { return letters(title().trimmed()); }
    int descriptionUsed() const { return letters(wholeDescription()); }
    int tagsUsed() const { return tagLetters(tagList(tags())); }
    int mostTitle() const { return kMostTitleLetters; }
    int mostDescription() const { return kMostDescriptionLetters; }
    int mostTags() const { return kMostTagLetters; }
    bool hasThumbnail() const { return m_thumbnail->finished().has_value(); }
    bool hasCaptions() const { return m_transcript->captionCount() > 0; }
    QVariantList problems() const;
    bool ready() const;
    QUrl place() const;
    void setPlace(const QUrl& folder);  // an empty one goes back to the exporter's

    // As it goes up, with the chapters.
    QString wholeDescription() const;

    // Details to start from, kept in the program's settings. Using one leaves a title that is there already.
    QStringList templates() const;
    Q_INVOKABLE void useTemplate(int index);
    Q_INVOKABLE void saveTemplate(const QString& name);  // one of the same name is replaced
    Q_INVOKABLE void removeTemplate(int index);

    // Queues the video, its thumbnail, its captions and its details, to be made in a new folder, and starts the queue.
    // Uses the exporter's choices for YouTube. Returns the folder, or nothing if it can't be done.
    Q_INVOKABLE QUrl makeFolder();
    // The same, and sends it all to the person's channel when it is made. `privacy` is one of Upload's. With a valid
    // `publishAt` it stays private until then.
    Q_INVOKABLE QUrl upload(const QString& privacy, const QDateTime& publishAt, bool forChildren);

signals:
    void changed();
    void templatesChanged();
    void placeChanged();

private:
    const Publish& now() const { return m_project->state().publish; }
    void edit(const char* name, QString Publish::*what, const QString& v);
    std::vector<Problem> found() const;

    Project* m_project;
    Exporter* m_exporter;
    ThumbnailMaker* m_thumbnail;
    Transcript* m_transcript;
    Uploader* m_uploader;
    std::shared_ptr<QOffscreenSurface> m_surface;  // for the thumbnail; it has to be made on the window's thread
};

}  // namespace e360
