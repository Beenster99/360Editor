#include "assistant/KeyStore.h"

#include "keys/KeyStore.h"

namespace e360 {

QString ShortMemory::read(const QString& name) const {
    const auto i = m_values.find(name);
    return i == m_values.end() ? QString() : i->second;
}

bool ShortMemory::write(const QString& name, const QString& value) {
    if (value.isEmpty()) m_values.erase(name);
    else m_values[name] = value;
    return true;
}

namespace {

class Kept : public KeyStore {
public:
    QString read(const QString& name) const override { return QString::fromUtf8(findKey(name)); }
    bool write(const QString& name, const QString& value) override {
        if (!value.isEmpty()) return keepKey(name, value.toUtf8());
        forgetKey(name);
        return findKey(name).isEmpty();
    }
};

}  // namespace
std::unique_ptr<KeyStore> systemKeys() { return std::make_unique<Kept>(); }

}  // namespace e360
