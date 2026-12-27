// Signing in and uploading, against a small stand-in for Google on this computer: what is sent, and what happens when the
// connection breaks, the program is closed, or Google says no.
#include "keys/KeyStore.h"
#include "youtube/Uploader.h"

#include <QCryptographicHash>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QUrlQuery>
#include <cstdio>
#include <random>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

class Google : public QTcpServer {
public:
    struct Request {
        QByteArray method, path, body;
        QHash<QByteArray, QByteArray> headers;
    };
    QList<Request> asked;
    QByteArray video;           // what has arrived
    int breakAfter = -1;        // bytes of the next part after which the line goes dead, once
    bool stays = false;         // and stays dead
    int busy = 0;               // answers 503 this often
    bool lost = false;          // forgets the upload
    QByteArray refuse;          // the reason it says no to a new upload
    bool ended = false;         // the sign-in
    bool shy = false;           // takes no thumbnails
    int tokens = 0;

    Google() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* s = nextPendingConnection();
            auto heard = std::make_shared<QByteArray>();
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, this, [this, s, heard] {
                *heard += s->readAll();
                const qsizetype end = heard->indexOf("\r\n\r\n");
                if (end < 0) return;
                Request r;
                const auto lines = heard->left(end).split('\n');
                r.method = lines[0].split(' ').value(0);
                r.path = lines[0].split(' ').value(1);
                for (const auto& l : lines.mid(1)) r.headers[l.left(l.indexOf(':')).toLower()] = l.mid(l.indexOf(':') + 1).trimmed();
                r.body = heard->mid(end + 4);
                if (stays && breakAfter < 0) return s->abort();
                if (breakAfter >= 0 && r.path == "/session" && r.body.size() >= breakAfter) {
                    video += r.body.left(breakAfter);
                    breakAfter = -1;
                    heard->clear();
                    return s->abort();
                }
                if (r.body.size() < r.headers["content-length"].toLongLong()) return;
                heard->clear();
                asked << r;
                answer(s, r);
            });
        });
    }
    QString url() const { return QString("http://127.0.0.1:%1").arg(serverPort()); }
    GooglePlaces places() const { return {QUrl(url() + "/auth"), QUrl(url() + "/token"), QUrl(url() + "/revoke"), url()}; }
    QList<Request> to(const QByteArray& path) const {
        QList<Request> out;
        for (const auto& r : asked)
            if (r.path.startsWith(path)) out << r;
        return out;
    }

private:
    static void say(QTcpSocket* s, const QByteArray& status, const QByteArray& body = {}, const QByteArray& more = {}) {
        s->write("HTTP/1.1 " + status + "\r\n" + more + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    }
    void answer(QTcpSocket* s, const Request& r) {
        if (r.path == "/token") {
            if (ended && r.body.contains("refresh_token")) return say(s, "400 Bad Request", R"({"error":"invalid_grant","error_description":"Token has been expired or revoked."})");
            return say(s, "200 OK", R"({"access_token":"t)" + QByteArray::number(++tokens) + R"(","expires_in":3600,"refresh_token":"r","scope":"https://www.googleapis.com/auth/youtube.force-ssl"})");
        }
        if (r.path == "/revoke") return say(s, "200 OK");
        if (r.headers["authorization"] != "Bearer t" + QByteArray::number(tokens)) return say(s, "401 Unauthorized", R"({"error":{"message":"no","errors":[{"reason":"authError"}]}})");
        if (busy > 0) return --busy, say(s, "503 Service Unavailable", "{}");
        if (r.path.startsWith("/youtube/v3/channels")) return say(s, "200 OK", R"({"items":[{"snippet":{"title":"Coast rides"}}]})");
        if (r.path.startsWith("/youtube/v3/playlists")) {
            if (!r.path.contains("pageToken")) return say(s, "200 OK", R"({"nextPageToken":"p2","items":[{"id":"PL1","snippet":{"title":"Alps"}}]})");
            return say(s, "200 OK", R"({"items":[{"id":"PL2","snippet":{"title":"Tours"}}]})");
        }
        if (r.path.startsWith("/upload/youtube/v3/videos")) {
            if (!refuse.isEmpty()) return say(s, "403 Forbidden", R"({"error":{"message":"The request cannot be completed.","errors":[{"reason":")" + refuse + R"("}]}})");
            video.clear();
            lost = false;
            return say(s, "200 OK", {}, "Location: " + url().toLatin1() + "/session\r\n");
        }
        if (r.path == "/session") {
            if (lost) return say(s, "404 Not Found");
            const QByteArray range = r.headers["content-range"];  // bytes 0-9/100, or bytes */100
            const qint64 all = range.mid(range.indexOf('/') + 1).toLongLong();
            if (!range.contains('*')) {
                if (range.mid(6).split('-')[0].toLongLong() != video.size()) return say(s, "400 Bad Request", R"({"error":{"message":"out of step"}})");
                video += r.body;
            }
            if (video.size() == all) return say(s, "200 OK", R"({"id":"abc123"})");
            return say(s, "308 Resume Incomplete", {}, video.isEmpty() ? QByteArray() : "Range: bytes=0-" + QByteArray::number(video.size() - 1) + "\r\n");
        }
        if (shy && r.path.startsWith("/upload/youtube/v3/thumbnails")) return say(s, "403 Forbidden", R"({"error":{"message":"No thumbnails for you.","errors":[{"reason":"forbidden"}]}})");
        say(s, "200 OK", "{}");
    }
};

static bool until(const std::function<bool()>& ok) { return QTest::qWaitFor(ok, 20000); }
static QString put(const QString& file, const QByteArray& bytes) {
    QFile f(file);
    if (f.open(QIODevice::WriteOnly)) f.write(bytes);
    return file;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("youtube-%1").arg(app.applicationPid()));
    const auto tidy = qScopeGuard([] { forgetKey("youtube"); forgetKey("try"); QSettings().clear(); });
    QTemporaryDir dir;

    // ---- Keys
    check(findKey("try").isEmpty() && keepKey("try", QByteArray("a\0b", 3)) && findKey("try") == QByteArray("a\0b", 3), "a key is kept as it is");
    forgetKey("try");
    check(findKey("try").isEmpty(), "and forgotten");

    // ---- Signing in
    Google google;
    QUrl shown;
    YouTubeAccount account;
    account.setPlaces(google.places());
    account.setBrowser([&](const QUrl& url) { shown = url; return true; });
    account.useKeyFile(QUrl::fromLocalFile(put(dir.filePath("bad.json"), "hello")));
    check(!account.hasKey() && !account.problem().isEmpty(), "not every file is a key");
    account.useKeyFile(QUrl::fromLocalFile(put(dir.filePath("web.json"), R"({"web":{"client_id":"x"}})")));
    check(!account.hasKey() && account.problem().contains("Desktop"), "nor one for a website: " + account.problem());
    account.useKeyFile(QUrl::fromLocalFile(put(dir.filePath("key.json"), R"({"installed":{"client_id":"me.apps","client_secret":"s+s"}})")));
    check(account.hasKey() && account.problem().isEmpty() && !account.signedIn(), "a key is taken");

    QNetworkAccessManager browser;
    const auto visit = [&](const QString& query) {
        QNetworkReply* reply = browser.get(QNetworkRequest(QUrl(QUrlQuery(shown).queryItemValue("redirect_uri", QUrl::FullyDecoded) + "/?" + query)));
        until([&] { return reply->isFinished(); });
        reply->deleteLater();
        return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    };
    account.signIn();
    check(account.signingIn(), "waits for the browser");
    const QUrlQuery q(shown);
    const QString state = q.queryItemValue("state");
    check(q.queryItemValue("client_id") == "me.apps" && q.queryItemValue("response_type") == "code" && q.queryItemValue("code_challenge_method") == "S256" && state.size() >= 40, "the page is Google's: " + shown.toString());
    check(visit("code=evil&state=guess") == 404 && account.signingIn() && google.asked.isEmpty(), "someone else's answer doesn't count");
    check(visit("error=access_denied&state=" + state) == 200 && !account.signingIn() && !account.problem().isEmpty(), "a no is told");
    account.signIn();
    check(QUrlQuery(shown).queryItemValue("state") != state, "each try has its own secret");
    const QByteArray challenge = QUrlQuery(shown).queryItemValue("code_challenge").toLatin1();
    check(visit("code=4%2Fabc&state=" + QUrlQuery(shown).queryItemValue("state")) == 200, "a yes");
    check(until([&] { return account.knowsPlaylists(); }) && account.signedIn() && account.channel() == "Coast rides", "signed in: " + account.problem());
    const QUrlQuery sent(QString::fromLatin1(google.to("/token").value(0).body));
    check(sent.queryItemValue("code", QUrl::FullyDecoded) == "4/abc" && sent.queryItemValue("client_secret", QUrl::FullyDecoded) == "s+s"
              && QCryptographicHash::hash(sent.queryItemValue("code_verifier").toLatin1(), QCryptographicHash::Sha256).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals) == challenge,
          "what is exchanged fits");
    check(account.playlists() == QStringList({"Alps", "Tours"}) && account.playlistId(" tours") == "PL2", "playlists of every page");
    check(YouTubeAccount().signedIn(), "still signed in the next time");

    // ---- Uploading
    QByteArray video(1'500'000, 0);
    std::mt19937 dice(3);
    for (char& c : video) c = char(dice());
    Upload u;
    u.video = put(dir.filePath("ride.mp4"), video);
    u.thumbnail = put(dir.filePath("thumbnail.jpg"), "\xff\xd8picture");
    u.captions = put(dir.filePath("captions.srt"), "1\n00:00:00,000 --> 00:00:01,000\nHello\n");
    u.title = QString::fromUtf8("Alps: caf\u00e9");
    u.description = "Words\n00:00 Start";
    u.tags = {"alps", "motor bike"};
    u.playlist = "Tours";
    const QString file = dir.filePath("uploads.json");
    auto uploader = std::make_unique<Uploader>(&account, file);
    uploader->setPatience(10, 512 * 1024);
    const auto state_ = [&](int i) { return uploader->uploads().value(i).toMap()["state"].toString(); };
    const auto problem = [&](int i) { return uploader->uploads().value(i).toMap()["problem"].toString(); };
    const auto is = [&](int i, const char* what) { return until([&] { return state_(i) == what; }); };
    uploader->add(u);
    check(is(0, "done") && google.video == video && problem(0).isEmpty(), "it arrives whole: " + state_(0) + ' ' + problem(0));
    {
        const auto first = google.to("/upload/youtube/v3/videos").value(0);
        const QJsonObject o = QJsonDocument::fromJson(first.body).object(), snippet = o["snippet"].toObject(), status = o["status"].toObject();
        check(snippet["title"].toString() == u.title && snippet["description"].toString() == u.description && snippet["tags"].toArray().size() == 2, "with its details");
        check(status["privacyStatus"].toString() == "private" && status.contains("selfDeclaredMadeForKids") && !status["selfDeclaredMadeForKids"].toBool(true) && !status.contains("publishAt"), "private unless told otherwise");
        check(first.headers["x-upload-content-length"] == "1500000", "and its length");
        check(google.to("/session").size() == 3, "in three parts");
        const auto still = google.to("/upload/youtube/v3/thumbnails").value(0), words = google.to("/upload/youtube/v3/captions").value(0), list = google.to("/youtube/v3/playlistItems").value(0);
        check(still.path.contains("videoId=abc123") && still.body == "\xff\xd8picture" && still.headers["content-type"] == "image/jpeg", "the thumbnail");
        check(words.body.contains("\"videoId\":\"abc123\"") && words.body.contains("Hello") && words.headers["content-type"].startsWith("multipart/related"), "the captions");
        check(list.body.contains("PL2") && list.body.contains("abc123"), "the playlist");
        check(uploader->uploads()[0].toMap()["page"].toUrl().toString().contains("abc123"), "and where to see it");
    }

    // A line that breaks in the middle of a part, and a server that is busy.
    google.asked.clear();
    google.breakAfter = 100'000;
    google.busy = 2;
    u.publishAt = QDateTime(QDate(2030, 5, 1), QTime(18, 0), QTimeZone::utc());
    u.privacy = "public";
    uploader->add(u);
    check(is(1, "done") && google.video == video, "carries on where it broke: " + state_(1) + ' ' + problem(1));
    check(google.to("/upload/youtube/v3/videos").last().body.contains(R"("privacyStatus":"private","publishAt":"2030-05-01T18:00:00Z")"), "private until its day: " + google.to("/upload/youtube/v3/videos").last().body);
    u.publishAt = {};
    u.privacy = "private";

    // Closing the program half-way, twice: once it goes on, once YouTube has forgotten it.
    for (const bool forgotten : {false, true}) {
        google.asked.clear();
        uploader->setPatience(60000, 512 * 1024);
        google.breakAfter = 400'000;
        google.stays = true;
        uploader->add(u);
        check(until([&] { return !uploader->hitch().isEmpty(); }) && state_(2) == "sending", "waits to try again");
        uploader.reset();
        google.lost = forgotten;
        google.stays = false;
        uploader = std::make_unique<Uploader>(&account, file);
        uploader->setPatience(10, 512 * 1024);
        check(uploader->uploads().size() == 3 && is(2, "done") && google.video == video, "goes on the next time: " + state_(2) + ' ' + problem(2));
        check(google.to("/upload/youtube/v3/videos").size() == (forgotten ? 2 : 1), "from the start only if it must");
        uploader->remove(2);
    }

    // Two windows of the program don't send the same thing twice.
    check(Uploader(&account, file).uploads().isEmpty(), "a second window leaves the list alone");

    // Stopping and going on; a token that ran out meanwhile.
    google.asked.clear();
    uploader->setPatience(60000, 512 * 1024);
    google.breakAfter = 400'000;
    google.stays = true;
    uploader->add(u);
    until([&] { return !uploader->hitch().isEmpty(); });
    uploader->stop(2);
    check(state_(2) == "stopped" && !uploader->running() && uploader->hitch().isEmpty(), "stops");
    google.stays = false;
    ++google.tokens;
    uploader->setPatience(10, 512 * 1024);
    uploader->again(2);
    check(is(2, "done") && google.video == video && google.to("/upload/youtube/v3/videos").size() == 1, "and carries on with a fresh token: " + state_(2) + ' ' + problem(2));
    uploader->remove(2);

    // What can't be added is told, and the video stays.
    google.shy = true;
    Upload lacking = u;
    lacking.captions = dir.filePath("none.srt");
    lacking.playlist = "Nowhere";
    uploader->add(lacking);
    check(is(2, "done") && problem(2).count('\n') == 2 && problem(2).contains("No thumbnails for you.") && problem(2).contains("Nowhere"), "says what is missing: " + problem(2));
    uploader->remove(2);

    // YouTube says no.
    google.refuse = "quotaExceeded";
    uploader->add(u);
    check(is(2, "failed") && problem(2).contains("tomorrow"), "the limit of the day: " + problem(2));
    google.refuse.clear();
    uploader->again(2);
    check(is(2, "done"), "and tomorrow it goes");
    uploader->remove(2);

    // One whose video is still being made; and Google ends the sign-in.
    google.asked.clear();
    u.state = Upload::State::Making;
    uploader->add(u);
    QTest::qWait(100);
    check(state_(2) == "making" && google.asked.isEmpty(), "waits for its video");
    google.ended = true;
    ++google.tokens;
    uploader->videoMade(u.video);
    check(until([&] { return !account.signedIn(); }) && is(2, "waiting") && !account.problem().isEmpty(), "waits for a new sign-in: " + state_(2));
    google.ended = false;
    account.signIn();
    visit("code=again&state=" + QUrlQuery(shown).queryItemValue("state"));
    check(is(2, "done") && google.video == video, "then goes by itself: " + state_(2) + ' ' + problem(2));

    account.signOut();
    check(!account.signedIn() && account.hasKey() && account.channel().isEmpty() && until([&] { return google.to("/revoke").size() == 1; }), "signs out, at Google too");
    account.forgetKey();
    check(!account.hasKey() && findKey("youtube").isEmpty(), "and nothing is left");

    std::printf(failures ? "FAILED\n" : "ok\n");
    return failures ? 1 : 0;
}
