// A voice-over: ElevenLabs reads a text aloud with the person's own key. The sound becomes a file, and a piece of sound on the
// timeline like any other.
#pragma once

#include "assistant/Account.h"
#include "project/Project.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>

namespace e360 {

class Voice : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)        // there is a key
    Q_PROPERTY(QString keyEnd READ keyEnd NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    Q_PROPERTY(QVariantList voices READ voices NOTIFY changed)  // each has: name, about, sample (an address, may be empty)
    Q_PROPERTY(int voice READ voice WRITE setVoice NOTIFY changed)
    Q_PROPERTY(int mostLetters READ mostLetters CONSTANT)

public:
    Voice(Account* account, Project* project, QObject* parent = nullptr);
    void setServer(const QUrl& server) { m_server = server; }  // for tests
    void setFolder(const QString& folder) { m_folder = folder; }  // where the sound files go

    bool ready() const { return !m_key.isEmpty(); }
    QString keyEnd() const { return m_key.right(4); }
    bool running() const { return bool(m_reply); }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    QVariantList voices() const;
    int voice() const { return m_voice; }
    void setVoice(int index);
    int mostLetters() const { return 10000; }

    // Tries the key, and keeps it when it is accepted.
    Q_INVOKABLE void useKey(const QString& key);
    Q_INVOKABLE void forgetKey();
    Q_INVOKABLE void load();  // the voices, unless they are there
    // Makes the sound and puts it on the timeline where the playhead is now.
    Q_INVOKABLE void speak(const QString& text);
    Q_INVOKABLE void stop();

signals:
    void changed();

private:
    struct Speaker { QString id, name, about, sample; };
    void fetchVoices(const QString& key);
    QNetworkRequest request(const QString& path, const QString& key) const;
    // Takes the reply: its body when all went well, otherwise nothing, and the message says why.
    std::optional<QByteArray> take(QNetworkReply* reply);
    void say(const QString& message, bool failed);

    Account* m_account;
    Project* m_project;
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QUrl m_server{"https://api.elevenlabs.io"};
    QString m_folder, m_key, m_message;
    std::vector<Speaker> m_voices;
    int m_voice = 0;
    bool m_failed = false;
};

}  // namespace e360
