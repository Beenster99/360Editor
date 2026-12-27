// The person's own account with Claude: the key, which model answers, and what it has cost. Every AI feature asks through this.
#pragma once

#include "assistant/Claude.h"
#include "assistant/KeyStore.h"

#include <QObject>
#include <QVariantList>

namespace e360 {

class Account : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)      // there is a key
    Q_PROPERTY(QString keyEnd READ keyEnd NOTIFY changed)  // its last letters, to recognise it by
    Q_PROPERTY(bool checking READ checking NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QVariantList models READ models CONSTANT)  // each has: name, about
    Q_PROPERTY(int model READ model WRITE setModel NOTIFY changed)
    Q_PROPERTY(double spent READ spent NOTIFY changed)    // dollars since the program started, about

public:
    explicit Account(QObject* parent = nullptr, std::unique_ptr<KeyStore> keys = systemKeys());
    void setServer(const QUrl& server) { m_server = server; m_check.setServer(server); }  // for tests
    void setKeys(std::unique_ptr<KeyStore> keys);                                          // the same

    bool ready() const { return !m_key.isEmpty(); }
    QString keyEnd() const { return m_key.right(4); }
    bool checking() const { return m_check.busy(); }
    QString problem() const { return m_problem; }
    QVariantList models() const;
    int model() const { return m_model; }
    void setModel(int index);
    double spent() const { return m_spent; }

    // Tries the key, and keeps it when Claude accepts it.
    Q_INVOKABLE void useKey(const QString& key);
    Q_INVOKABLE void forgetKey();
    // An amount of money in words.
    Q_INVOKABLE static QString price(double dollars);

    const ClaudeModel& chosen() const { return claudeModels()[size_t(m_model)]; }
    // Asks with this key and model. `line` belongs to the feature that asks, so that they don't get in each other's way.
    void ask(Claude& line, const Question& question, Claude::Then then);
    const KeyStore& keys() const { return *m_keys; }
    KeyStore& keys() { return *m_keys; }

signals:
    void changed();

private:
    std::unique_ptr<KeyStore> m_keys;
    Claude m_check;
    QUrl m_server;
    QString m_key, m_problem;
    int m_model = 0;
    double m_spent = 0;
};

}  // namespace e360
