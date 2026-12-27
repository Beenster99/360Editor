// Sends finished videos to the person's channel, one after the other. An upload that breaks off carries on where it was,
// also after the program or the PC was closed: the list is kept in a file.
//
// https://developers.google.com/youtube/v3/guides/using_resumable_upload_protocol
#pragma once

#include "youtube/Account.h"

#include <QElapsedTimer>
#include <QFile>
#include <QLockFile>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

namespace e360 {

struct Upload {
    enum class State {
        Making,     // its video is still being exported
        Waiting, Sending,
        Dressing,   // the video is there; now its thumbnail, captions and playlist
        Done, Failed, Stopped
    };
    // What the person chose. Nothing here changes once it is on the list.
    QString video, thumbnail, captions;  // files; the last two may be empty, or missing by the time they are needed
    QString title, description, playlist;
    QStringList tags;
    QString privacy = "private";  // "private", "unlisted" or "public"
    QDateTime publishAt;          // when a private one becomes public by itself, if valid
    QString language = "en";      // of the captions
    bool forChildren = false;

    // How far it is.
    State state = State::Waiting;
    QString id;         // YouTube's name for the video, once it is there
    QUrl session;       // where to carry on
    qint64 size = 0;    // of the file when it began, to notice another file of the same name
    qint64 changed = 0;
    int dressed = 0;    // how many of the three extras have been dealt with
    QString problem;    // why it failed, or what is missing
};

class Uploader : public QObject {
    Q_OBJECT
    // In order. Each has: name, detail, state (as in Upload, in small letters), problem, progress (0 to 1), page (on YouTube).
    Q_PROPERTY(QVariantList uploads READ uploads NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)     // of the one that is going up
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)  // -1 until it can be told
    Q_PROPERTY(QString hitch READ hitch NOTIFY changed)  // why it is waiting to try again, or empty

public:
    // The list is kept in `file`; empty for the program's own data folder.
    explicit Uploader(YouTubeAccount* account, const QString& file = {}, QObject* parent = nullptr);
    ~Uploader() override;
    void setPatience(int firstWait, int chunk) { m_firstWait = firstWait; m_chunk = chunk; }  // for tests; milliseconds and bytes

    QVariantList uploads() const;
    bool running() const { return m_current >= 0; }
    double progress() const;
    double secondsLeft() const;
    QString hitch() const { return m_hitch; }

    void add(const Upload& upload);
    void videoMade(const QString& video);  // it can go up now
    Q_INVOKABLE void stop(int index);
    Q_INVOKABLE void again(int index);   // carries on, or tries again
    Q_INVOKABLE void remove(int index);  // what is on YouTube stays there

signals:
    void changed();
    void progressChanged();

private:
    Upload& now() { return m_list[size_t(m_current)]; }
    void next();
    void begin();
    void askHowFar();
    void send(qint64 from);
    void onSent(QNetworkReply* reply, const GoogleAnswer& a);
    void dress();
    void later(const QString& why);
    void end(Upload::State state, const QString& problem);
    // Sends a request with the person's token and gives the answer, unless the upload was stopped meanwhile.
    using Ask = std::function<QNetworkReply*(QNetworkAccessManager&, const QByteArray& token)>;
    void ask(const Ask& request, std::function<void(QNetworkReply*, const GoogleAnswer&)> then);
    void halt();
    void claim();  // the file, unless another window of the program has it, so that nothing goes up twice
    void read();
    void keep() const;

    YouTubeAccount* m_account;
    QString m_file;
    std::unique_ptr<QLockFile> m_lock;  // held while the file is ours; otherwise the list lasts as long as the program
    std::vector<Upload> m_list;
    int m_current = -1;
    int m_turn = 0;  // goes up when the current one is stopped, so that late answers don't count
    QPointer<QNetworkReply> m_reply;
    QFile m_video;
    qint64 m_sent = 0;      // what YouTube has for certain
    qint64 m_going = 0;     // and what is on its way
    qint64 m_first = 0;     // where this run began, for the time left
    QElapsedTimer m_since;
    int m_tries = 0, m_refused = 0, m_afresh = 0, m_doubts = 0;
    int m_firstWait = 2000, m_chunk = 64 * 1024 * 1024;  // a multiple of 256 KB
    QString m_hitch;
    QTimer m_again;
    std::function<void()> m_what;  // to do then
};

}  // namespace e360
