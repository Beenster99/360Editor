#include "assistant/Claude.h"

#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <utility>

namespace e360 {
namespace {

constexpr int kTries = 3;
constexpr int kSilenceMs = 180000;  // the service sends a sign of life far more often
constexpr int kLongestWaitS = 60;

QString typeOf(const QByteArray& body) { return QJsonDocument::fromJson(body).object()["error"].toObject()["type"].toString(); }
QString messageOf(const QByteArray& body) { return QJsonDocument::fromJson(body).object()["error"].toObject()["message"].toString(); }

}  // namespace

const std::vector<ClaudeModel>& claudeModels() {
    // Prices as published in December 2026.
    static const std::vector<ClaudeModel> all{{"claude-opus-5-6", 4, 20, true}, {"claude-sonnet-5-6", 2, 10, true}, {"claude-haiku-5-5", 0.1, 0.5, false}};
    return all;
}

QJsonObject textBlock(const QString& text) { return {{"type", "text"}, {"text", text}}; }

QJsonObject pictureBlock(const QByteArray& jpeg) {
    return {{"type", "image"}, {"source", QJsonObject{{"type", "base64"}, {"media_type", "image/jpeg"}, {"data", QString::fromLatin1(jpeg.toBase64())}}}};
}

int pictureTokens(int w, int h) { return (w + 27) / 28 * ((h + 27) / 28); }

double roughCost(const ClaudeModel& model, qsizetype letters, int pictures, int answer) {
    return ((double(letters) / 3.5 + pictures) * model.in + answer * model.out) / 1e6;
}

Claude::Claude(QObject* parent) : QObject(parent) {
    m_pause.setSingleShot(true);
    connect(&m_pause, &QTimer::timeout, this, &Claude::send);
}

Claude::~Claude() { stop(); }

void Claude::stop() {
    m_then = {};
    m_pause.stop();
    if (QNetworkReply* reply = std::exchange(m_reply, nullptr)) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_body.clear();
    m_key.clear();
}

void Claude::ask(const QString& key, const ClaudeModel& model, const Question& q, Then then) {
    stop();
    QJsonObject body{{"model", model.id},
                     {"max_tokens", q.most},
                     {"stream", true},
                     {"system", q.system},
                     {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", q.content}}}},
                     {"output_config", QJsonObject{{"effort", "medium"}, {"format", QJsonObject{{"type", "json_schema"}, {"schema", q.schema}}}}}};
    if (model.standsIn) body["fallbacks"] = "default";
    m_body = QJsonDocument(body).toJson(QJsonDocument::Compact);
    m_key = key;
    m_model = model;
    m_trying = false;
    m_then = std::move(then);
    m_tries = 0;
    m_spent = 0;
    send();
}

void Claude::tryKey(const QString& key, const ClaudeModel& model, Then then) {
    stop();
    m_key = key;
    m_model = model;
    m_trying = true;
    m_then = std::move(then);
    m_tries = 0;
    m_spent = 0;
    send();
}

void Claude::send() {
    ++m_tries;
    m_pending.clear();
    m_text.clear();
    m_stop.clear();
    m_failure.clear();
    m_whole = false;
    m_in = m_out = 0;
    m_cost = 0;
    QNetworkRequest request(m_server.resolved(QUrl(m_trying ? QStringLiteral("/v1/models/") + m_model.id : QStringLiteral("/v1/messages"))));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "360Editor");
    request.setRawHeader("x-api-key", m_key.toUtf8());
    request.setRawHeader("anthropic-version", "2026-10-21");
    if (!m_trying && m_model.standsIn) request.setRawHeader("anthropic-beta", "server-side-fallback-2026-07-01");
    // The key goes to this server and no other.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(m_trying ? 30000 : kSilenceMs);
    m_reply = m_trying ? m_net.get(request) : m_net.post(request, m_body);
    if (!m_trying) connect(m_reply, &QNetworkReply::readyRead, this, &Claude::take);
    connect(m_reply, &QNetworkReply::finished, this, &Claude::onFinished);
}

// Server-sent events: lines, of which only those with data matter.
void Claude::take() {
    if (!m_reply || m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
    m_pending += m_reply->readAll();
    qsizetype from = 0;
    for (qsizetype end; (end = m_pending.indexOf('\n', from)) >= 0; from = end + 1) {
        const QByteArray line = m_pending.mid(from, end - from).trimmed();
        if (line.startsWith("data:")) onEvent(QJsonDocument::fromJson(line.mid(5)).object());
    }
    m_pending.remove(0, from);
}

void Claude::onEvent(const QJsonObject& e) {
    const QString type = e["type"].toString();
    const auto count = [&](const QJsonObject& usage) {
        const auto in = usage["input_tokens"].toInteger() + usage["cache_creation_input_tokens"].toInteger() + usage["cache_read_input_tokens"].toInteger();
        m_in = std::max(m_in, qint64(in));
        m_out = std::max(m_out, qint64(usage["output_tokens"].toInteger()));
        m_cost = (double(m_in) * m_model.in + double(m_out) * m_model.out) / 1e6;
    };
    if (type == "message_start") {
        count(e["message"].toObject()["usage"].toObject());
    } else if (type == "content_block_start") {
        // The answer is the last text. What came before it, or from a model that then declined, doesn't count.
        const QString kind = e["content_block"].toObject()["type"].toString();
        if (kind == "text") m_text = e["content_block"].toObject()["text"].toString();
        if (kind == "fallback") m_text.clear();
    } else if (type == "content_block_delta") {
        const QJsonObject delta = e["delta"].toObject();
        if (delta["type"].toString() == "text_delta") m_text += delta["text"].toString();
    } else if (type == "message_delta") {
        m_stop = e["delta"].toObject()["stop_reason"].toString();
        count(e["usage"].toObject());
    } else if (type == "message_stop") {
        m_whole = true;
    } else if (type == "error") {
        m_failure = e["error"].toObject()["type"].toString();
    }
}

void Claude::again(const QString& problem, int seconds) {
    if (m_tries >= kTries || seconds > kLongestWaitS) return end({{}, problem});
    m_spent += m_cost;
    m_cost = 0;
    m_pause.start(std::max(seconds * 1000, m_wait << (m_tries - 1)));
}

void Claude::end(Answer answer) {
    answer.cost = m_spent + m_cost;
    m_body.clear();
    m_key.clear();
    if (const Then then = std::exchange(m_then, {})) then(answer);
}

void Claude::onFinished() {
    take();
    QNetworkReply* reply = std::exchange(m_reply, nullptr);
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString busy = tr("Claude is very busy at the moment. Try again in a few minutes.");
    if (status == 0) {
        if (reply->error() == QNetworkReply::OperationCanceledError) return end({{}, tr("Claude did not answer. Try again in a few minutes.")});
        if (reply->error() == QNetworkReply::SslHandshakeFailedError) return end({{}, tr("No safe connection to Claude could be made: %1").arg(reply->errorString())});
        return again(tr("Claude can't be reached. Check that this computer is on the internet."));
    }
    if (status != 200) {
        const QByteArray body = reply->readAll();
        const QString type = typeOf(body);
        if (status == 401) return end({{}, tr("Claude did not accept the key. Check that it was copied whole and is still valid."), true});
        if (status == 402) return end({{}, tr("Your Claude account has no credit left. Add some at platform.claude.com, under Billing.")});
        if (status == 403) return end({{}, tr("This key is not allowed to do that: %1").arg(messageOf(body))});
        if (status == 404) return end({{}, tr("Your Claude account can't use this model. Choose another one in the settings for AI.")});
        if (status == 413) return end({{}, tr("That is too much to send at once. Try it with fewer clips.")});
        if (status == 429) return again(tr("Your Claude account has reached its limit for now. Wait a little, or raise the limit at platform.claude.com."), reply->rawHeader("retry-after").toInt());
        if (status >= 500) return again(busy, reply->rawHeader("retry-after").toInt());
        return end({{}, tr("Claude could not work with this: %1").arg(messageOf(body).isEmpty() ? QString::number(status) : messageOf(body))});
    }
    if (m_trying) return end({});
    if (m_failure == "overloaded_error" || m_failure == "rate_limit_error" || m_failure == "api_error" || m_failure == "timeout_error") return again(busy);
    if (!m_failure.isEmpty()) return end({{}, tr("Claude stopped half way. Try again.")});
    if (!m_whole) return again(tr("The connection to Claude broke off. Try again."));
    if (m_stop == "refusal") return end({{}, tr("Claude declined to help with this. Try it in other words.")});
    if (m_stop == "max_tokens") return end({{}, tr("The answer became too long. Ask for less at once.")});
    const QJsonDocument answer = QJsonDocument::fromJson(m_text.toUtf8());
    if (m_stop != "end_turn" || !answer.isObject()) {
        // Such an answer has to be paid for, so it is asked for only once more.
        const QString problem = tr("Claude's answer could not be used. Try again, or say it in other words.");
        return m_tries < 2 ? again(problem) : end({{}, problem});
    }
    end({answer.object(), {}});
}

}  // namespace e360
