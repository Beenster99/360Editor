#include "assistant/KeyStore.h"

#ifdef _WIN32
#include <windows.h>
#include <wincred.h>
#endif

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

#ifdef _WIN32
namespace {

class WindowsVault : public KeyStore {
public:
    QString read(const QString& name) const override {
        PCREDENTIALW found = nullptr;
        if (!CredReadW(address(name).c_str(), CRED_TYPE_GENERIC, 0, &found)) return {};
        const QString value = QString::fromUtf8(reinterpret_cast<const char*>(found->CredentialBlob), qsizetype(found->CredentialBlobSize));
        CredFree(found);
        return value;
    }
    bool write(const QString& name, const QString& value) override {
        std::wstring target = address(name);
        if (value.isEmpty()) return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
        QByteArray bytes = value.toUtf8();
        std::wstring user = L"360Editor";
        CREDENTIALW c{};
        c.Type = CRED_TYPE_GENERIC;
        c.TargetName = target.data();
        c.UserName = user.data();
        c.CredentialBlob = reinterpret_cast<LPBYTE>(bytes.data());
        c.CredentialBlobSize = DWORD(bytes.size());
        c.Persist = CRED_PERSIST_LOCAL_MACHINE;  // this computer only: it doesn't roam
        return CredWriteW(&c, 0);
    }

private:
    static std::wstring address(const QString& name) { return ("360Editor/" + name).toStdWString(); }
};

}  // namespace
std::unique_ptr<KeyStore> systemKeys() { return std::make_unique<WindowsVault>(); }
#else
std::unique_ptr<KeyStore> systemKeys() { return std::make_unique<ShortMemory>(); }
#endif

}  // namespace e360
