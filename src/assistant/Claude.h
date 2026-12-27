// One question to Claude, over the internet, and its answer as JSON of a shape we chose. Knows nothing about video.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <vector>

namespace e360 {

struct ClaudeModel {
    const char* id;
    double in, out;   // dollars for a million tokens
    bool standsIn;    // the service may let another model answer what this one declines
};
// Best first; what the window calls them is in Account.
const std::vector<ClaudeModel>& claudeModels();

struct Question {
    QString system;
    QJsonArray content;   // text and pictures, see the functions below
    QJsonObject schema;   // of the answer
    int most = 32000;     // tokens of thinking and answer together
};
QJsonObject textBlock(const QString& text);
QJsonObject pictureBlock(const QByteArray& jpeg);
// What it is likely to cost, in dollars.
double roughCost(const ClaudeModel& model, qsizetype letters, int pictureTokens, int answerTokens);
int pictureTokens(int width, int height);

class Claude : public QObject {
    Q_OBJECT

public:
    struct Answer {
        QJsonObject value;
        QString problem;  // fit to show a person; empty when it worked
        bool keyRefused = false;
        double cost = 0;  // dollars, also when it didn't work
    };
    using Then = std::function<void(const Answer&)>;

    explicit Claude(QObject* parent = nullptr);
    ~Claude() override;
    void setServer(const QUrl& server) { m_server = server; }  // for tests
    void setPatience(int firstWaitMs) { m_wait = firstWaitMs; }

    bool busy() const { return bool(m_then); }
    // One at a time: asking again drops the question before. `then` is never called after stop().
    void ask(const QString& key, const ClaudeModel& model, const Question& question, Then then);
    // Whether the key works with this model. Costs nothing.
    void tryKey(const QString& key, const ClaudeModel& model, Then then);
    void stop();

private:
    void send();
    void take();        // what has arrived of the answer
    void onEvent(const QJsonObject& event);
    void onFinished();
    void again(const QString& problem, int waitSeconds = 0);
    void end(Answer answer);

    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QTimer m_pause;
    QUrl m_server{"https://api.anthropic.com"};
    QString m_key;
    ClaudeModel m_model{};
    QByteArray m_body;
    bool m_trying = false;
    Then m_then;
    int m_tries = 0, m_wait = 2000;
    // The answer so far.
    QByteArray m_pending;
    QString m_text, m_stop, m_failure;
    bool m_whole = false;
    double m_cost = 0, m_spent = 0;  // of this try, and of those before
    qint64 m_in = 0, m_out = 0;
};

}  // namespace e360
