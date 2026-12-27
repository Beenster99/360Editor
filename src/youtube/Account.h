// The person's YouTube channel. They make a free key of their own with Google, which works for their account only, and sign
// in on Google's page in their browser. This program never sees their password.
//
// https://developers.google.com/identity/protocols/oauth2/native-app
#pragma once

#include <QDateTime>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <memory>
#include <vector>

class QNetworkReply;
class QTcpServer;

namespace e360 {

// Google's addresses. Tests bring their own.
struct GooglePlaces {
    QUrl signIn{"https://accounts.google.com/o/oauth2/v2/auth"};
    QUrl token{"https://oauth2.googleapis.com/token"};
    QUrl revoke{"https://oauth2.googleapis.com/revoke"};
    QString api = "https://youtube.googleapis.com";
};

// What an answer from Google means.
struct GoogleAnswer {
    int status = 0;    // 0 when none came
    QByteArray body;
    QString reason;    // Google's word for the error, such as "quotaExceeded"
    QString problem;   // the error in words for the person; empty when it went well
    bool passing = false;  // worth trying again by itself: no internet, or Google is busy
    bool good() const { return status >= 200 && status < 300; }
};
GoogleAnswer answerOf(QNetworkReply* reply);

class YouTubeAccount : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasKey READ hasKey NOTIFY changed)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY changed)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY changed)  // waiting for the browser
    Q_PROPERTY(QString channel READ channel NOTIFY changed)
    Q_PROPERTY(QStringList playlists READ playlists NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    explicit YouTubeAccount(QObject* parent = nullptr);
    ~YouTubeAccount() override;
    void setPlaces(const GooglePlaces& places) { m_places = places; }
    void setBrowser(std::function<bool(const QUrl&)> open) { m_open = std::move(open); }

    bool hasKey() const { return !m_id.isEmpty(); }
    bool signedIn() const { return !m_refresh.isEmpty(); }
    bool signingIn() const { return m_server != nullptr; }
    QString channel() const { return m_channel; }
    QStringList playlists() const;
    bool knowsPlaylists() const { return m_knowsPlaylists; }
    QString playlistId(const QString& title) const;  // empty when there is none of that name
    QString problem() const { return m_problem; }

    Q_INVOKABLE void useKeyFile(const QUrl& file);  // the .json file that Google gives
    Q_INVOKABLE void signIn();
    Q_INVOKABLE void stopSigningIn();
    Q_INVOKABLE void signOut();     // tells Google too
    Q_INVOKABLE void forgetKey();   // and signs out
    Q_INVOKABLE void look();        // for the channel's name and playlists

    // Gives a token that works now, or an empty one and why. `passing` as in GoogleAnswer.
    void withToken(std::function<void(const QByteArray& token, const QString& problem, bool passing)> then);
    void tokenRefused() { m_token.clear(); }  // Google didn't take it, so get another one
    QNetworkAccessManager& net() { return m_net; }
    QUrl api(const QString& path) const { return QUrl(m_places.api + path); }

signals:
    void changed();

private:
    void arrived(const QByteArray& request, class QTcpSocket* socket);
    void exchange(const QString& code);
    void keep();
    void fail(const QString& problem);
    void lookForPlaylists(const QByteArray& token, const QString& page);

    GooglePlaces m_places;
    std::function<bool(const QUrl&)> m_open;
    QNetworkAccessManager m_net;
    QString m_id, m_secret, m_refresh, m_channel, m_problem;
    QByteArray m_token;
    QDateTime m_until;
    std::vector<std::function<void(const QByteArray&, const QString&, bool)>> m_asking;
    std::vector<std::pair<QString, QString>> m_playlists, m_found;  // id and title
    bool m_knowsPlaylists = false;
    std::unique_ptr<QTcpServer> m_server;
    QByteArray m_state, m_verifier;
    QString m_back;  // where Google sends the browser
};

}  // namespace e360
