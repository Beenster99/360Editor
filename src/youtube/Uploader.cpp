#include "youtube/Uploader.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace e360 {
namespace {

using State = Upload::State;
constexpr const char* kStates[] = {"making", "waiting", "sending", "dressing", "done", "failed", "stopped"};
constexpr int kLongestWait = 60000;
constexpr int kExtras = 3;

QJsonObject toJson(const Upload& u) {
    return {{"video", u.video}, {"thumbnail", u.thumbnail}, {"captions", u.captions}, {"title", u.title}, {"description", u.description},
            {"playlist", u.playlist}, {"tags", QJsonArray::fromStringList(u.tags)}, {"privacy", u.privacy}, {"publishAt", u.publishAt.toUTC().toString(Qt::ISODate)},
            {"language", u.language}, {"forChildren", u.forChildren}, {"state", kStates[int(u.state)]}, {"id", u.id}, {"session", u.session.toString(QUrl::FullyEncoded)},
            {"size", double(u.size)}, {"changed", double(u.changed)}, {"dressed", u.dressed}, {"problem", u.problem}};
}

Upload fromJson(const QJsonObject& o) {
    Upload u;
    u.video = o["video"].toString();
    u.thumbnail = o["thumbnail"].toString();
    u.captions = o["captions"].toString();
    u.title = o["title"].toString();
    u.description = o["description"].toString();
    u.playlist = o["playlist"].toString();
    for (const auto& t : o["tags"].toArray()) u.tags << t.toString();
    if (const QString p = o["privacy"].toString(); p == "public" || p == "unlisted") u.privacy = p;
    u.publishAt = QDateTime::fromString(o["publishAt"].toString(), Qt::ISODate);
    if (const QString l = o["language"].toString(); !l.isEmpty()) u.language = l;
    u.forChildren = o["forChildren"].toBool();
    const auto state = std::find(std::begin(kStates), std::end(kStates), o["state"].toString());
    u.state = state == std::end(kStates) ? State::Stopped : State(state - std::begin(kStates));
    u.id = o["id"].toString();
    u.session = QUrl(o["session"].toString());
    u.size = qint64(o["size"].toDouble());
    u.changed = qint64(o["changed"].toDouble());
    u.dressed = std::clamp(o["dressed"].toInt(), 0, kExtras);
    u.problem = o["problem"].toString();
    return u;
}

QNetworkRequest request(const QUrl& url, const QByteArray& token) {
    QNetworkRequest r(url);
    r.setRawHeader("Authorization", "Bearer " + token);
    r.setHeader(QNetworkRequest::UserAgentHeader, "360Editor");
    // YouTube says 308 for "go on", which elsewhere means that something has moved.
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    r.setTransferTimeout(60000);
    return r;
}

QByteArray read(const QString& file) {
    QFile f(file);
    return !file.isEmpty() && f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void stayAwake(bool on) {
#ifdef Q_OS_WIN
    SetThreadExecutionState(on ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
#else
    Q_UNUSED(on)
#endif
}

}  // namespace

Uploader::Uploader(YouTubeAccount* account, const QString& file, QObject* parent) : QObject(parent), m_account(account), m_file(file) {
    if (m_file.isEmpty()) m_file = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/uploads.json";
    m_again.setSingleShot(true);
    connect(&m_again, &QTimer::timeout, this, [this] {
        m_hitch.clear();
        emit changed();
        if (const auto what = std::exchange(m_what, nullptr)) what();
    });
    connect(account, &YouTubeAccount::changed, this, [this] { if (m_current < 0) next(); });
    claim();
    QTimer::singleShot(0, this, &Uploader::next);  // what was cut short goes on
}

Uploader::~Uploader() {
    // The connection goes away with the account, which may outlive this.
    if (m_reply) m_reply->disconnect(this);
    halt();
}

void Uploader::claim() {
    if (m_lock) return;
    QDir().mkpath(QFileInfo(m_file).path());
    auto lock = std::make_unique<QLockFile>(m_file + ".lock");
    lock->setStaleLockTime(0);  // only a program that is gone loses it
    if (!lock->tryLock(0)) return;
    m_lock = std::move(lock);
    read();
}

void Uploader::read() {
    const QByteArray all = e360::read(m_file);
    for (const auto& v : QJsonDocument::fromJson(all).array()) {
        Upload u = fromJson(v.toObject());
        if (u.video.isEmpty()) continue;
        if (u.state == State::Making) {
            // Its export went with the program. If that had finished, the file is there.
            u.state = QFileInfo::exists(u.video) ? State::Waiting : State::Failed;
            if (u.state == State::Failed) u.problem = tr("The program was closed before this video was made. Publish it again.");
        }
        if (u.state == State::Sending || u.state == State::Dressing) u.state = State::Waiting;
        m_list.push_back(std::move(u));
    }
}

void Uploader::keep() const {
    if (!m_lock) return;
    QJsonArray all;
    for (const Upload& u : m_list) all.append(toJson(u));
    QSaveFile out(m_file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(all).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

QVariantList Uploader::uploads() const {
    QVariantList out;
    for (size_t i = 0; i < m_list.size(); ++i) {
        const Upload& u = m_list[i];
        const QString when = u.publishAt.isValid() ? tr("Public on %1").arg(QLocale().toString(u.publishAt.toLocalTime(), QLocale::ShortFormat))
                             : u.privacy == "public" ? tr("Public") : u.privacy == "unlisted" ? tr("Unlisted") : tr("Private");
        out << QVariantMap{{"name", u.title}, {"detail", when}, {"state", kStates[int(u.state)]}, {"problem", u.problem},
                           {"page", u.id.isEmpty() ? QUrl() : QUrl("https://studio.youtube.com/video/" + u.id + "/edit")}};
    }
    return out;
}

double Uploader::progress() const {
    if (m_current < 0) return 0;
    const Upload& u = m_list[size_t(m_current)];
    return !u.id.isEmpty() ? 1 : u.size > 0 ? std::min(1.0, double(m_sent + m_going) / double(u.size)) : 0;
}

double Uploader::secondsLeft() const {
    if (m_current < 0 || !m_since.isValid()) return -1;
    const Upload& u = m_list[size_t(m_current)];
    const double done = double(m_sent + m_going - m_first), spent = double(m_since.elapsed()) / 1000;
    return u.id.isEmpty() && m_hitch.isEmpty() && spent > 5 && done > 0 ? spent * double(u.size - m_sent - m_going) / done : -1;
}

// ---- The list

void Uploader::add(const Upload& upload) {
    claim();
    m_list.push_back(upload);
    keep();
    emit changed();
    if (m_current < 0) next();
}

void Uploader::videoMade(const QString& video) {
    for (Upload& u : m_list)
        if (u.state == State::Making && u.video == video) u.state = State::Waiting;
    keep();
    emit changed();
    if (m_current < 0) next();
}

void Uploader::stop(int i) {
    if (i < 0 || i >= int(m_list.size())) return;
    if (i == m_current) return end(State::Stopped, {});
    if (m_list[size_t(i)].state != State::Waiting && m_list[size_t(i)].state != State::Making) return;
    m_list[size_t(i)].state = State::Stopped;
    keep();
    emit changed();
}

void Uploader::again(int i) {
    if (i < 0 || i >= int(m_list.size())) return;
    Upload& u = m_list[size_t(i)];
    if (u.state != State::Failed && u.state != State::Stopped) return;
    if (!QFileInfo::exists(u.video) && u.id.isEmpty()) {
        u.state = State::Failed;
        u.problem = tr("The video file is not there any more.");
    } else {
        u.state = State::Waiting;
        u.problem.clear();
    }
    keep();
    emit changed();
    if (m_current < 0) next();
}

void Uploader::remove(int i) {
    if (i < 0 || i >= int(m_list.size())) return;
    if (i == m_current) {
        halt();
        m_current = -1;
    } else if (i < m_current) --m_current;
    m_list.erase(m_list.begin() + i);
    keep();
    emit changed();
    if (m_current < 0) next();
}

// ---- One upload

void Uploader::next() {
    if (m_current >= 0 || !m_account->signedIn()) return;
    const auto it = std::find_if(m_list.begin(), m_list.end(), [](const Upload& u) { return u.state == State::Waiting; });
    if (it == m_list.end()) return;
    m_current = int(it - m_list.begin());
    m_sent = m_going = m_first = 0;
    m_since.invalidate();
    m_tries = m_refused = m_afresh = m_doubts = 0;
    stayAwake(true);
    Upload& u = now();
    if (!u.id.isEmpty()) {
        u.state = State::Dressing;
        emit changed();
        return dress();
    }
    m_video.setFileName(u.video);
    if (!m_video.open(QIODevice::ReadOnly) || m_video.size() == 0) return end(State::Failed, tr("The video file can't be opened."));
    const qint64 changedAt = QFileInfo(u.video).lastModified().toMSecsSinceEpoch();
    if (u.size != m_video.size() || u.changed != changedAt) u.session.clear();  // another file, so from the start
    u.size = m_video.size();
    u.changed = changedAt;
    u.state = State::Sending;
    keep();
    emit changed();
    emit progressChanged();
    u.session.isEmpty() ? begin() : askHowFar();
}

void Uploader::halt() {
    ++m_turn;
    m_again.stop();
    m_what = nullptr;
    m_hitch.clear();
    if (m_reply) m_reply->abort();
    m_video.close();
    stayAwake(false);
}

void Uploader::end(Upload::State state, const QString& problem) {
    halt();
    now().state = state;
    now().problem = problem;
    m_current = -1;
    keep();
    emit changed();
    emit progressChanged();
    next();
}

void Uploader::later(const QString& why) {
    // Without a limit: the internet may be away for hours, and nothing is lost meanwhile.
    m_hitch = why;
    m_going = 0;
    m_since.invalidate();
    m_again.start(int(std::min<qint64>(kLongestWait, qint64(m_firstWait) << std::min(m_tries, 10))));
    ++m_tries;
    emit changed();
    emit progressChanged();
}

void Uploader::ask(const Ask& make, std::function<void(QNetworkReply*, const GoogleAnswer&)> then) {
    m_account->withToken([this, make, then, turn = m_turn](const QByteArray& token, const QString& problem, bool passing) {
        if (turn != m_turn) return;
        const auto retry = [this, make, then] { ask(make, then); };
        if (token.isEmpty()) {
            // Signing in again makes it go on.
            if (!passing) return end(m_account->signedIn() ? State::Failed : State::Waiting, problem);
            m_what = retry;
            return later(problem);
        }
        QNetworkReply* reply = make(m_account->net(), token);
        m_reply = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, then, retry, turn] {
            reply->deleteLater();
            if (turn != m_turn) return;
            const GoogleAnswer a = answerOf(reply);
            if (a.status == 401 && m_refused++ == 0) {
                m_account->tokenRefused();
                return retry();
            }
            if (a.status != 401) m_refused = 0;
            then(reply, a);
        });
    });
}

void Uploader::begin() {
    const Upload& u = now();
    QJsonObject snippet{{"title", u.title}, {"description", u.description}};
    if (!u.tags.isEmpty()) snippet["tags"] = QJsonArray::fromStringList(u.tags);
    // Always said, because YouTube makes a video public when nothing is.
    QJsonObject status{{"privacyStatus", u.publishAt.isValid() ? QString("private") : u.privacy}, {"selfDeclaredMadeForKids", u.forChildren}};
    if (u.publishAt.isValid()) status["publishAt"] = u.publishAt.toUTC().toString(Qt::ISODate);
    const QByteArray body = QJsonDocument(QJsonObject{{"snippet", snippet}, {"status", status}}).toJson(QJsonDocument::Compact);
    ask([this, body, size = u.size](QNetworkAccessManager& net, const QByteArray& token) {
        QNetworkRequest r = request(m_account->api("/upload/youtube/v3/videos?uploadType=resumable&part=snippet,status"), token);
        r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=UTF-8");
        r.setRawHeader("X-Upload-Content-Length", QByteArray::number(size));
        r.setRawHeader("X-Upload-Content-Type", "video/mp4");
        return net.post(r, body);
    }, [this](QNetworkReply* reply, const GoogleAnswer& a) {
        const QUrl session = reply->header(QNetworkRequest::LocationHeader).toUrl();
        if (a.passing) {
            m_what = [this] { begin(); };
            return later(a.problem);
        }
        if (!a.good() || session.isEmpty()) return end(State::Failed, a.problem.isEmpty() ? tr("YouTube did not take the upload. Try again.") : a.problem);
        now().session = session;
        keep();
        m_tries = 0;
        send(0);
    });
}

void Uploader::askHowFar() {
    ask([session = now().session, size = now().size](QNetworkAccessManager& net, const QByteArray& token) {
        QNetworkRequest r = request(session, token);
        r.setRawHeader("Content-Range", "bytes */" + QByteArray::number(size));
        return net.put(r, QByteArray());
    }, [this](QNetworkReply* reply, const GoogleAnswer& a) { onSent(reply, a); });
}

void Uploader::send(qint64 from) {
    m_sent = from;
    m_going = 0;
    if (!m_since.isValid()) {
        m_since.start();
        m_first = from;
    }
    emit progressChanged();
    if (!m_video.seek(from)) return end(State::Failed, tr("The video file can't be read."));
    const QByteArray part = m_video.read(std::min<qint64>(m_chunk, now().size - from));
    if (part.isEmpty()) return end(State::Failed, tr("The video file can't be read."));
    ask([this, part, from, session = now().session, size = now().size](QNetworkAccessManager& net, const QByteArray& token) {
        QNetworkRequest r = request(session, token);
        r.setHeader(QNetworkRequest::ContentTypeHeader, "video/mp4");
        r.setRawHeader("Content-Range", "bytes " + QByteArray::number(from) + '-' + QByteArray::number(from + part.size() - 1) + '/' + QByteArray::number(size));
        QNetworkReply* reply = net.put(r, part);
        connect(reply, &QNetworkReply::uploadProgress, this, [this, turn = m_turn](qint64 done, qint64) {
            if (turn != m_turn) return;
            m_going = done;
            emit progressChanged();
        });
        return reply;
    }, [this](QNetworkReply* reply, const GoogleAnswer& a) { onSent(reply, a); });
}

// After a part of the video, or after asking how much of it is there.
void Uploader::onSent(QNetworkReply* reply, const GoogleAnswer& a) {
    if (a.status == 308) {
        // "bytes=0-999" is what it has; when this is missing it has nothing.
        const QByteArray range = reply->rawHeader("Range");
        const qint64 has = range.isEmpty() ? 0 : range.mid(range.lastIndexOf('-') + 1).toLongLong() + 1;
        if (has > m_sent) m_tries = m_doubts = 0;
        if (has < now().size && (has > m_sent || m_tries == 0 || !m_since.isValid())) return send(has);
        m_what = [this] { askHowFar(); };  // it has everything but isn't ready, or took nothing
        return later(tr("YouTube is busy."));
    }
    if (a.passing) {
        m_what = [this] { askHowFar(); };
        return later(a.problem);
    }
    if ((a.status == 404 || a.status == 410) && m_afresh++ == 0) {
        // YouTube keeps a broken upload for about a week.
        now().session.clear();
        keep();
        return begin();
    }
    if (!a.good()) {
        // A part that was sent twice, as after a broken connection, no longer fits. YouTube knows where to go on.
        if (a.status == 400 && m_doubts++ < 3) return askHowFar();
        return end(State::Failed, a.problem.isEmpty() ? tr("YouTube did not take the upload. Try again.") : a.problem);
    }
    now().id = QJsonDocument::fromJson(a.body).object()["id"].toString();
    now().session.clear();
    if (now().id.isEmpty()) return end(State::Failed, tr("YouTube took the video but did not say where it is. Look for it in YouTube Studio."));
    now().state = State::Dressing;
    m_video.close();
    m_tries = 0;
    keep();
    emit changed();
    emit progressChanged();
    dress();
}

// The thumbnail, the captions and the playlist, in this order. The video is safe by now, so a fault here only leaves a note.
void Uploader::dress() {
    const Upload& u = now();
    if (u.dressed >= kExtras) return end(State::Done, u.problem);
    const auto finished = [this](const QString& missing) {
        Upload& u = now();
        if (!missing.isEmpty()) u.problem += (u.problem.isEmpty() ? "" : "\n") + missing;
        ++u.dressed;
        m_tries = 0;
        keep();
        emit changed();
        dress();
    };
    const QString what = u.dressed == 0 ? tr("The thumbnail was not added.") : u.dressed == 1 ? tr("The captions were not added.") : tr("The video was not added to the playlist.");
    const auto answered = [this, finished, what](QNetworkReply*, const GoogleAnswer& a) {
        if (a.good()) return finished({});
        if (a.passing && (a.status == 0 || m_tries < 6)) {
            m_what = [this] { dress(); };
            return later(a.problem);
        }
        finished(what + ' ' + a.problem);
    };
    if (u.dressed == 0) {
        if (u.thumbnail.isEmpty()) return finished({});
        const QByteArray picture = e360::read(u.thumbnail);
        if (picture.isEmpty()) return finished(what + ' ' + tr("Its file can't be opened."));
        ask([this, picture, id = u.id](QNetworkAccessManager& net, const QByteArray& token) {
            QNetworkRequest r = request(m_account->api("/upload/youtube/v3/thumbnails/set?uploadType=media&videoId=" + id), token);
            r.setHeader(QNetworkRequest::ContentTypeHeader, picture.startsWith("\x89PNG") ? "image/png" : "image/jpeg");
            return net.post(r, picture);
        }, answered);
    } else if (u.dressed == 1) {
        if (u.captions.isEmpty()) return finished({});
        const QByteArray words = e360::read(u.captions);
        if (words.isEmpty()) return finished(what + ' ' + tr("Their file can't be opened."));
        const QByteArray about = QJsonDocument(QJsonObject{{"snippet", QJsonObject{{"videoId", u.id}, {"language", u.language}, {"name", ""}}}}).toJson(QJsonDocument::Compact);
        const QByteArray edge = "360editor-7f0c2b9e51d84a63";
        const QByteArray body = "--" + edge + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + about + "\r\n--" + edge + "\r\nContent-Type: application/octet-stream\r\n\r\n" + words + "\r\n--" + edge + "--\r\n";
        ask([this, body, edge](QNetworkAccessManager& net, const QByteArray& token) {
            QNetworkRequest r = request(m_account->api("/upload/youtube/v3/captions?uploadType=multipart&part=snippet"), token);
            r.setHeader(QNetworkRequest::ContentTypeHeader, "multipart/related; boundary=" + edge);
            return net.post(r, body);
        }, answered);
    } else {
        if (u.playlist.trimmed().isEmpty()) return finished({});
        const QString list = m_account->playlistId(u.playlist);
        if (list.isEmpty()) {
            if (m_account->knowsPlaylists() || m_tries >= 4) return finished(what + ' ' + tr("Your channel has no playlist called %1.").arg(u.playlist));
            m_account->look();
            m_what = [this] { dress(); };
            return later(tr("Looking for the playlist."));
        }
        const QByteArray body = QJsonDocument(QJsonObject{{"snippet", QJsonObject{{"playlistId", list}, {"resourceId", QJsonObject{{"kind", "youtube#video"}, {"videoId", u.id}}}}}}).toJson(QJsonDocument::Compact);
        ask([this, body](QNetworkAccessManager& net, const QByteArray& token) {
            QNetworkRequest r = request(m_account->api("/youtube/v3/playlistItems?part=snippet"), token);
            r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=UTF-8");
            return net.post(r, body);
        }, answered);
    }
}

}  // namespace e360
