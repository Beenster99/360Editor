#include "assistant/Voice.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <utility>

namespace e360 {

static const QString kName = "elevenlabs", kVoice = "ai/voice";
constexpr const char* kModel = "eleven_v4";

Voice::Voice(Account* account, Project* project, QObject* parent) : QObject(parent), m_account(account), m_project(project) {
    const auto read = [this] {
        const QString key = m_account->keys().read(kName);
        if (key == m_key) return;
        m_key = key;
        m_voices.clear();
        emit changed();
    };
    read();
    connect(account, &Account::changed, this, read);
}

QVariantList Voice::voices() const {
    QVariantList out;
    for (const Speaker& v : m_voices) out << QVariantMap{{"name", v.name}, {"about", v.about}, {"sample", v.sample}};
    return out;
}

void Voice::setVoice(int i) {
    if (i < 0 || i >= int(m_voices.size()) || i == m_voice) return;
    m_voice = i;
    QSettings().setValue(kVoice, m_voices[size_t(i)].id);
    emit changed();
}

void Voice::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit changed();
}

QNetworkRequest Voice::request(const QString& path, const QString& key) const {
    QNetworkRequest r(m_server.resolved(QUrl(path)));
    r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    r.setHeader(QNetworkRequest::UserAgentHeader, "360Editor");
    r.setRawHeader("xi-api-key", key.toUtf8());
    // The key goes to this server and no other.
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    r.setTransferTimeout(120000);
    return r;
}

std::optional<QByteArray> Voice::take(QNetworkReply* reply) {
    m_reply = nullptr;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    if (status == 200 && reply->error() == QNetworkReply::NoError) return body;
    const QJsonValue detail = QJsonDocument::fromJson(body).object()["detail"];
    const QString code = detail.toObject()["status"].toString() + ' ' + detail.toObject()["code"].toString(), why = detail.isString() ? detail.toString() : detail.toObject()["message"].toString();
    if (status == 0 || status == 200) say(tr("ElevenLabs can't be reached. Check that this computer is on the internet."), true);
    else if (code.contains("quota")) say(tr("Your ElevenLabs plan has too few characters left for this text."), true);
    else if (code.contains("missing_permissions")) say(tr("This key may not do that. On elevenlabs.io, give it access to Text to Speech and to read Voices."), true);
    else if (status == 401) say(tr("ElevenLabs did not accept the key. Check that it was copied whole and is still valid."), true);
    else if (status == 429 || status >= 500) say(tr("ElevenLabs is very busy at the moment. Try again in a few minutes."), true);
    else say(tr("ElevenLabs could not do this: %1").arg(why.isEmpty() ? QString::number(status) : why), true);
    return {};
}

void Voice::fetchVoices(const QString& key) {
    stop();
    QNetworkReply* reply = m_reply = m_net.get(request("/v1/voices", key));
    connect(reply, &QNetworkReply::finished, this, [this, reply, key] {
        const auto body = take(reply);
        if (!body) return;
        m_voices.clear();
        for (const auto& v : QJsonDocument::fromJson(*body).object()["voices"].toArray()) {
            const QJsonObject o = v.toObject(), labels = o["labels"].toObject();
            QStringList about;
            for (const char* name : {"gender", "age", "accent", "use_case"})
                if (const QString l = labels[QLatin1String(name)].toString().replace('_', ' '); !l.isEmpty()) about << l;
            const QString sample = o["preview_url"].toString();
            m_voices.push_back({o["voice_id"].toString(), o["name"].toString(), about.join(", "), sample.startsWith("https://") ? sample : QString()});
        }
        const QString kept = QSettings().value(kVoice).toString();
        const auto i = std::find_if(m_voices.begin(), m_voices.end(), [&](const Speaker& v) { return v.id == kept; });
        m_voice = i == m_voices.end() ? 0 : int(i - m_voices.begin());
        m_message = m_voices.empty() ? tr("This ElevenLabs account has no voices yet.") : QString();
        m_failed = m_voices.empty();
        if (key != m_key) {
            m_key = key;
            if (!m_account->keys().write(kName, key)) m_message = tr("Windows could not keep the key, so it works only until you close 360Editor."), m_failed = true;
        }
        emit changed();
    });
    emit changed();
}

void Voice::useKey(const QString& typed) {
    // Copying often brings a space or a line break along.
    if (const QString key = typed.simplified().remove(' '); !key.isEmpty()) fetchVoices(key);
}

void Voice::forgetKey() {
    stop();
    const bool gone = m_account->keys().write(kName, {});
    m_key.clear();
    m_voices.clear();
    say(gone ? QString() : tr("Windows could not remove the key. You can do it in the Credential Manager, where it is called 360Editor/360Editor/elevenlabs."), !gone);
}

void Voice::load() {
    if (ready() && m_voices.empty() && !running()) fetchVoices(m_key);
}

void Voice::speak(const QString& typed) {
    const QString text = typed.trimmed();
    if (!ready() || running() || m_voices.empty() || text.isEmpty() || text.size() > mostLetters() || m_project->sectionCount() == 0) return;
    const double at = m_project->previewing() ? 0 : m_project->now();
    const QString path = "/v1/text-to-speech/" + m_voices[size_t(m_voice)].id + "?output_format=mp3_44100_128";
    QNetworkReply* reply = m_reply = m_net.post(request(path, m_key), QJsonDocument(QJsonObject{{"text", text}, {"model_id", kModel}}).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, text, at] {
        const auto sound = take(reply);
        if (!sound) return;
        if (sound->isEmpty()) return say(tr("ElevenLabs sent no sound. Try again."), true);
        // Named after its first words, so that it can be told from others.
        QString name;
        for (const QChar c : text.left(40).simplified()) name += c.isLetterOrNumber() ? c : QChar(' ');
        name = name.simplified();
        if (text.size() > 40 && name.contains(' ')) name = name.left(name.lastIndexOf(' '));  // no half words
        const QDir folder(m_folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + "/360Editor voice-over" : m_folder);
        QString file;
        for (int n = 1; file.isEmpty() || QFile::exists(file); ++n) file = folder.filePath((name.isEmpty() ? QString("Voice-over") : name) + (n > 1 ? " " + QString::number(n) : QString()) + ".mp3");
        QSaveFile f(file);
        if (!folder.mkpath(".") || !f.open(QIODevice::WriteOnly) || f.write(*sound) != sound->size() || !f.commit()) return say(tr("The sound could not be saved in %1.").arg(QDir::toNativeSeparators(folder.path())), true);
        Music m;
        m.file = file;
        m.start = std::min(at, m_project->timelineLength());
        m.fadeOut = 0;
        m_project->addSound(m);
        say(tr("Added to the timeline. The file is in %1.").arg(QDir::toNativeSeparators(folder.path())), false);
    });
    say({}, false);
}

void Voice::stop() {
    if (QNetworkReply* reply = std::exchange(m_reply, nullptr)) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    say({}, false);
}

}  // namespace e360
