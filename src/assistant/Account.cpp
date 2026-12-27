#include "assistant/Account.h"

#include <QSettings>
#include <algorithm>

namespace e360 {

static const QString kName = "claude", kModel = "ai/model";

Account::Account(QObject* parent, std::unique_ptr<KeyStore> keys) : QObject(parent) {
    const QString kept = QSettings().value(kModel).toString();
    const auto& all = claudeModels();
    for (size_t i = 0; i < all.size(); ++i)
        if (kept == all[i].id) m_model = int(i);
    setKeys(std::move(keys));
}

void Account::setKeys(std::unique_ptr<KeyStore> keys) {
    m_keys = std::move(keys);
    m_key = m_keys->read(kName);
    emit changed();
}

QVariantList Account::models() const {
    // In the order of claudeModels().
    return {QVariantMap{{"name", tr("Best (Claude Opus)")}, {"about", tr("The best choices and the most reliable.")}},
            QVariantMap{{"name", tr("Balanced (Claude Sonnet)")}, {"about", tr("Half the price, and nearly as good.")}},
            QVariantMap{{"name", tr("Cheapest (Claude Haiku)")}, {"about", tr("A small part of the price. Good for searching and short texts, weaker at whole edits.")}}};
}

void Account::setModel(int i) {
    if (i < 0 || i >= int(claudeModels().size()) || i == m_model) return;
    m_model = i;
    QSettings().setValue(kModel, chosen().id);
    emit changed();
}

void Account::useKey(const QString& typed) {
    // Copying often brings a space or a line break along.
    const QString key = typed.simplified().remove(' ');
    m_problem.clear();
    if (key.isEmpty()) return emit changed();
    m_check.tryKey(key, chosen(), [this, key](const Claude::Answer& a) {
        m_problem = a.problem;
        if (a.problem.isEmpty()) {
            m_key = key;
            if (!m_keys->write(kName, key)) m_problem = tr("Windows could not keep the key, so it works only until you close 360Editor.");
        }
        emit changed();
    });
    emit changed();
}

void Account::forgetKey() {
    m_check.stop();
    m_problem = m_keys->write(kName, {}) ? QString() : tr("Windows could not remove the key. You can do it in the Credential Manager, where it is called 360Editor/claude.");
    m_key.clear();
    emit changed();
}

QString Account::price(double dollars) {
    if (dollars <= 0) return tr("nothing");
    if (dollars < 0.01) return tr("less than $0.01");
    return "$" + QString::number(dollars, 'f', 2);
}

void Account::ask(Claude& line, const Question& q, Claude::Then then) {
    if (!m_server.isEmpty()) line.setServer(m_server);
    line.ask(m_key, chosen(), q, [this, then = std::move(then)](const Claude::Answer& a) {
        m_spent += a.cost;
        if (a.keyRefused) m_problem = a.problem;
        emit changed();
        then(a);
    });
}

}  // namespace e360
