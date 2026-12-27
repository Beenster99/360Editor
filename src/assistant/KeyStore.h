// Where the person's keys to services are kept: in the vault of their Windows account, never in a file of ours or a project.
#pragma once

#include <QString>
#include <map>
#include <memory>

namespace e360 {

class KeyStore {
public:
    virtual ~KeyStore() = default;
    virtual QString read(const QString& name) const = 0;                  // empty when there is none
    virtual bool write(const QString& name, const QString& value) = 0;  // an empty value removes it
};

// Forgets everything when the program ends. For tests, and for systems without a vault we know.
class ShortMemory : public KeyStore {
public:
    QString read(const QString& name) const override;
    bool write(const QString& name, const QString& value) override;

private:
    std::map<QString, QString> m_values;
};

std::unique_ptr<KeyStore> systemKeys();

}  // namespace e360
