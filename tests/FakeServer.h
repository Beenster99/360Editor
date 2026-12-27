// A small web server that stands in for a service on the internet: it keeps what it was asked and answers as a test wants.
#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <functional>
#include <vector>

struct Asked {
    QByteArray method, path, body;
    QHash<QByteArray, QByteArray> headers;  // names in small letters
    QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
};
struct Reply {
    int status = 200;
    QByteArray body;
    QByteArray headers = {};  // whole lines, each with its \r\n
    bool silent = false;      // never answers
};

class FakeServer : public QTcpServer {
public:
    std::vector<Asked> asked;
    std::function<Reply(const Asked&)> answer;

    FakeServer() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                const QByteArray all = s->property("all").toByteArray() + s->readAll();
                s->setProperty("all", all);
                const auto head = all.indexOf("\r\n\r\n");
                if (head < 0) return;
                Asked a;
                const auto lines = all.left(head).split('\n');
                a.method = lines[0].split(' ')[0];
                a.path = lines[0].split(' ')[1];
                for (const QByteArray& line : lines.mid(1)) a.headers[line.left(line.indexOf(':')).trimmed().toLower()] = line.mid(line.indexOf(':') + 1).trimmed();
                a.body = all.mid(head + 4);
                if (a.body.size() < a.headers["content-length"].toLongLong()) return;
                s->setProperty("all", QByteArray());
                asked.push_back(a);
                const Reply r = answer(asked.back());
                if (r.silent) return;
                s->write("HTTP/1.1 " + QByteArray::number(r.status) + " X\r\nContent-Length: " + QByteArray::number(r.body.size()) + "\r\n" + r.headers + "Connection: close\r\n\r\n" + r.body);
                s->disconnectFromHost();
            });
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1").arg(serverPort())); }
};

// How Claude sends an answer: in pieces, as events.
inline Reply said(const QByteArray& text, const QByteArray& stop = "end_turn", int in = 1000, int out = 500) {
    const auto event = [](const QJsonObject& o) { return "event: " + o["type"].toString().toUtf8() + "\ndata: " + QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n\n"; };
    QByteArray all = event({{"type", "message_start"}, {"message", QJsonObject{{"usage", QJsonObject{{"input_tokens", in}, {"output_tokens", 1}}}}}});
    all += event({{"type", "content_block_start"}, {"index", 0}, {"content_block", QJsonObject{{"type", "thinking"}, {"thinking", ""}}}});
    all += event({{"type", "content_block_stop"}, {"index", 0}});
    all += event({{"type", "ping"}});
    all += event({{"type", "content_block_start"}, {"index", 1}, {"content_block", QJsonObject{{"type", "text"}, {"text", ""}}}});
    const QString whole = QString::fromUtf8(text);
    for (qsizetype i = 0; i < whole.size(); i += 37) all += event({{"type", "content_block_delta"}, {"index", 1}, {"delta", QJsonObject{{"type", "text_delta"}, {"text", whole.mid(i, 37)}}}});
    all += event({{"type", "content_block_stop"}, {"index", 1}});
    all += event({{"type", "message_delta"}, {"delta", QJsonObject{{"stop_reason", QString::fromLatin1(stop)}}}, {"usage", QJsonObject{{"output_tokens", out}}}});
    all += event({{"type", "message_stop"}});
    return {200, all, "Content-Type: text/event-stream\r\n"};
}
inline Reply said(const QJsonObject& answer) { return said(QJsonDocument(answer).toJson(QJsonDocument::Compact)); }
