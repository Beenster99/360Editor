#include "youtube/Account.h"

#include "keys/KeyStore.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

namespace e360 {
namespace {

const char* const kKey = "youtube";
// The narrowest one that takes videos, captions and playlists: https://developers.google.com/youtube/v3/docs/captions/insert
const char* const kScope = "https://www.googleapis.com/auth/youtube.force-ssl";
constexpr auto kPlain = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;

QByteArray chance() {
    quint32 words[8];
    QRandomGenerator::system()->fillRange(words);
    return QByteArray(reinterpret_cast<const char*>(words), sizeof words).toBase64(kPlain);
}

QByteArray form(std::initializer_list<std::pair<const char*, QString>> fields) {
    QByteArray out;
    for (const auto& [name, value] : fields) {
        if (value.isEmpty()) continue;
        if (!out.isEmpty()) out += '&';
        out += QByteArray(name) + '=' + QUrl::toPercentEncoding(value);
    }
    return out;
}

QNetworkRequest formTo(const QUrl& url) {
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    r.setHeader(QNetworkRequest::UserAgentHeader, "360Editor");
    r.setTransferTimeout(30000);
    return r;
}

}  // namespace

GoogleAnswer answerOf(QNetworkReply* reply) {
    GoogleAnswer a;
    a.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    a.body = reply->readAll();
    // An answer that broke off is no answer.
    const auto error = reply->error();
    if (a.status == 0 || (a.good() && error != QNetworkReply::NoError)) {
        a.status = 0;
        a.passing = true;
        a.problem = QObject::tr("YouTube can't be reached. Check your internet connection.");
        return a;
    }
    if (a.status < 400) return a;
    // Two shapes: {"error": {"message", "errors": [{"reason"}]}} from YouTube, and {"error", "error_description"} from the sign-in.
    const QJsonObject all = QJsonDocument::fromJson(a.body).object(), e = all["error"].toObject();
    a.reason = e.isEmpty() ? all["error"].toString() : e["errors"].toArray().at(0).toObject()["reason"].toString();
    const QString said = e.isEmpty() ? all["error_description"].toString() : e["message"].toString();
    a.passing = a.status >= 500 || a.status == 429 || a.status == 408 || a.reason == "rateLimitExceeded" || a.reason == "userRateLimitExceeded";
    if (a.reason == "quotaExceeded" || a.reason == "dailyLimitExceeded") a.problem = QObject::tr("Your key has reached YouTube's limit for today. Try again tomorrow.");
    else if (a.reason == "uploadLimitExceeded") a.problem = QObject::tr("Your channel has reached the number of videos that YouTube takes in a day. Try again tomorrow.");
    else if (a.reason == "youtubeSignupRequired") a.problem = QObject::tr("This Google account has no YouTube channel yet. Make one on YouTube, then sign in again.");
    else if (a.reason == "accessNotConfigured" || a.reason == "SERVICE_DISABLED") a.problem = QObject::tr("The YouTube Data API is not switched on for your key. Switch it on at Google, wait a few minutes and try again.");
    else a.problem = said.isEmpty() ? QObject::tr("YouTube answered with error %1.").arg(a.status) : QObject::tr("YouTube says: %1").arg(said);
    return a;
}

YouTubeAccount::YouTubeAccount(QObject* parent) : QObject(parent), m_open([](const QUrl& url) { return QDesktopServices::openUrl(url); }) {
    const QJsonObject kept = QJsonDocument::fromJson(findKey(kKey)).object();
    m_id = kept["id"].toString();
    m_secret = kept["secret"].toString();
    m_refresh = kept["refresh"].toString();
    m_channel = kept["channel"].toString();
}

YouTubeAccount::~YouTubeAccount() = default;

void YouTubeAccount::keep() {
    if (m_id.isEmpty()) return e360::forgetKey(kKey);
    if (!keepKey(kKey, QJsonDocument(QJsonObject{{"id", m_id}, {"secret", m_secret}, {"refresh", m_refresh}, {"channel", m_channel}}).toJson(QJsonDocument::Compact)))
        m_problem = tr("Windows could not keep your sign-in, so you will have to sign in again next time.");
}

void YouTubeAccount::fail(const QString& problem) {
    m_problem = problem;
    emit changed();
}

QStringList YouTubeAccount::playlists() const {
    QStringList out;
    for (const auto& [id, title] : m_playlists) out << title;
    return out;
}

QString YouTubeAccount::playlistId(const QString& title) const {
    for (const auto& [id, name] : m_playlists)
        if (name.trimmed().compare(title.trimmed(), Qt::CaseInsensitive) == 0) return id;
    return {};
}

void YouTubeAccount::useKeyFile(const QUrl& url) {
    QFile file(url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly) || file.size() > 100'000) return fail(tr("This file can't be opened."));
    const QJsonObject all = QJsonDocument::fromJson(file.readAll()).object(), app = all["installed"].toObject();
    if (all.contains("web")) return fail(tr("This key is for a website. Make one of the type Desktop app at Google, and choose its file."));
    if (app["client_id"].toString().isEmpty()) return fail(tr("This is not a key from Google. Choose the .json file that you downloaded there."));
    m_id = app["client_id"].toString();
    m_secret = app["client_secret"].toString();
    m_refresh.clear();
    m_token.clear();
    m_channel.clear();
    m_problem.clear();
    keep();
    emit changed();
}

void YouTubeAccount::signIn() {
    if (!hasKey()) return;
    stopSigningIn();
    m_problem.clear();
    m_server = std::make_unique<QTcpServer>();
    if (!m_server->listen(QHostAddress::LocalHost)) {
        m_server.reset();
        return fail(tr("The sign-in could not start, because this PC doesn't let programs listen for the browser."));
    }
    connect(m_server.get(), &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket* s = m_server ? m_server->nextPendingConnection() : nullptr) {
            s->setParent(this);  // the answer still has to go out when the server is gone
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                if (!s->canReadLine()) return;
                const QByteArray line = s->readLine(8192);
                s->readAll();
                arrived(line, s);
            });
        }
    });
    m_state = chance();
    m_verifier = chance();
    m_back = QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort());
    QUrl page = m_places.signIn;
    page.setQuery(QString::fromLatin1(form({{"client_id", m_id}, {"redirect_uri", m_back}, {"response_type", "code"}, {"scope", kScope}, {"state", m_state},
        {"code_challenge", QCryptographicHash::hash(m_verifier, QCryptographicHash::Sha256).toBase64(kPlain)}, {"code_challenge_method", "S256"}})), QUrl::StrictMode);
    emit changed();
    if (!m_open(page)) {
        stopSigningIn();
        fail(tr("Your browser could not be opened."));
    }
}

void YouTubeAccount::stopSigningIn() {
    if (!m_server) return;
    m_server->close();
    m_server.release()->deleteLater();  // it may be the one that is calling
    m_state.clear();
    emit changed();
}

// The first line of what the browser asks for: GET /?state=…&code=… HTTP/1.1
void YouTubeAccount::arrived(const QByteArray& request, QTcpSocket* socket) {
    const auto reply = [&](const char* status, const QString& words) {
        const QByteArray body = "<!DOCTYPE html><meta charset=utf-8><title>360Editor</title><body style=\"font:18px sans-serif;margin:15vh auto;max-width:30em\">" + words.toHtmlEscaped().toUtf8();
        socket->write("HTTP/1.1 " + QByteArray(status) + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
    };
    const QUrlQuery asked(QUrl(QString::fromLatin1(request.split(' ').value(1))));
    // Anything else on this PC may knock here too. Only Google's answer knows the state.
    if (m_state.isEmpty() || asked.queryItemValue("state").toLatin1() != m_state) return reply("404 Not Found", tr("There is nothing here."));
    const QString code = asked.queryItemValue("code", QUrl::FullyDecoded), error = asked.queryItemValue("error");
    reply("200 OK", code.isEmpty() ? tr("360Editor was not given access. You can close this page.") : tr("You are signed in. Close this page and go back to 360Editor."));
    stopSigningIn();
    if (code.isEmpty()) return fail(error == "access_denied" ? tr("The sign-in was not finished, because access was not allowed on Google's page.") : tr("Google did not sign you in: %1").arg(error));
    exchange(code);
}

void YouTubeAccount::exchange(const QString& code) {
    QNetworkReply* reply = m_net.post(formTo(m_places.token), form({{"client_id", m_id}, {"client_secret", m_secret}, {"code", code}, {"code_verifier", m_verifier},
                                                                    {"grant_type", "authorization_code"}, {"redirect_uri", m_back}}));
    m_verifier.clear();
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const GoogleAnswer a = answerOf(reply);
        const QJsonObject o = QJsonDocument::fromJson(a.body).object();
        if (!a.good() || o["refresh_token"].toString().isEmpty()) return fail(a.problem.isEmpty() ? tr("Google did not finish the sign-in. Try again.") : a.problem);
        // The person can untick what the program asks for.
        if (o.contains("scope") && !o["scope"].toString().split(' ').contains(kScope)) return fail(tr("Your channel was not included. Sign in again and leave YouTube ticked on Google's page."));
        m_refresh = o["refresh_token"].toString();
        m_token = o["access_token"].toString().toLatin1();
        m_until = QDateTime::currentDateTimeUtc().addSecs(o["expires_in"].toInt(3600) - 120);
        m_problem.clear();
        keep();
        emit changed();
        look();
    });
}

void YouTubeAccount::withToken(std::function<void(const QByteArray&, const QString&, bool)> then) {
    if (!signedIn()) return then({}, tr("You are not signed in to YouTube."), false);
    if (!m_token.isEmpty() && QDateTime::currentDateTimeUtc() < m_until) return then(m_token, {}, false);
    m_asking.push_back(std::move(then));
    if (m_asking.size() > 1) return;  // one is on its way
    QNetworkReply* reply = m_net.post(formTo(m_places.token), form({{"client_id", m_id}, {"client_secret", m_secret}, {"refresh_token", m_refresh}, {"grant_type", "refresh_token"}}));
    connect(reply, &QNetworkReply::finished, this, [this, reply, whose = m_refresh] {
        reply->deleteLater();
        const GoogleAnswer a = answerOf(reply);
        QString problem = a.problem;
        if (whose != m_refresh) problem = tr("You are not signed in to YouTube.");
        else if (a.good()) {
            const QJsonObject o = QJsonDocument::fromJson(a.body).object();
            m_token = o["access_token"].toString().toLatin1();
            m_until = QDateTime::currentDateTimeUtc().addSecs(o["expires_in"].toInt(3600) - 120);
            if (m_token.isEmpty()) problem = tr("Google did not finish the sign-in. Try again.");
        } else if (a.reason == "invalid_grant") {
            m_refresh.clear();
            keep();
            m_problem = problem = tr("Google has ended your sign-in. Sign in again.");
            emit changed();
        }
        for (const auto& then : std::exchange(m_asking, {})) then(problem.isEmpty() ? m_token : QByteArray(), problem, a.passing);
    });
}

void YouTubeAccount::look() {
    withToken([this](const QByteArray& token, const QString& problem, bool) {
        if (token.isEmpty()) return fail(problem);
        QNetworkRequest r(api("/youtube/v3/channels?part=snippet&mine=true"));
        r.setRawHeader("Authorization", "Bearer " + token);
        r.setTransferTimeout(30000);
        QNetworkReply* reply = m_net.get(r);
        connect(reply, &QNetworkReply::finished, this, [this, reply, token] {
            reply->deleteLater();
            const GoogleAnswer a = answerOf(reply);
            if (!signedIn()) return;
            if (!a.good()) return fail(a.problem);
            const QJsonArray all = QJsonDocument::fromJson(a.body).object()["items"].toArray();
            if (all.isEmpty()) return fail(tr("This Google account has no YouTube channel yet. Make one on YouTube, then sign in again."));
            m_channel = all[0].toObject()["snippet"].toObject()["title"].toString();
            m_problem.clear();
            keep();
            emit changed();
            m_found.clear();
            lookForPlaylists(token, {});
        });
    });
}

void YouTubeAccount::lookForPlaylists(const QByteArray& token, const QString& page) {
    QNetworkRequest r(api("/youtube/v3/playlists?part=snippet&mine=true&maxResults=50" + (page.isEmpty() ? QString() : "&pageToken=" + page)));
    r.setRawHeader("Authorization", "Bearer " + token);
    r.setTransferTimeout(30000);
    QNetworkReply* reply = m_net.get(r);
    connect(reply, &QNetworkReply::finished, this, [this, reply, token] {
        reply->deleteLater();
        const GoogleAnswer a = answerOf(reply);
        if (!a.good() || !signedIn()) return;  // they are only a help
        const QJsonObject o = QJsonDocument::fromJson(a.body).object();
        for (const auto& i : o["items"].toArray()) m_found.push_back({i.toObject()["id"].toString(), i.toObject()["snippet"].toObject()["title"].toString()});
        if (const QString next = o["nextPageToken"].toString(); !next.isEmpty() && m_found.size() < 1000) return lookForPlaylists(token, next);
        m_playlists = std::exchange(m_found, {});
        m_knowsPlaylists = true;
        emit changed();
    });
}

void YouTubeAccount::signOut() {
    stopSigningIn();
    if (signedIn()) {
        QNetworkReply* reply = m_net.post(formTo(m_places.revoke), form({{"token", m_refresh}}));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }
    m_refresh.clear();
    m_token.clear();
    m_channel.clear();
    m_problem.clear();
    m_playlists.clear();
    m_knowsPlaylists = false;
    keep();
    emit changed();
}

void YouTubeAccount::forgetKey() {
    signOut();
    m_id.clear();
    m_secret.clear();
    keep();
    emit changed();
}

}  // namespace e360
