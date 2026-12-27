#include "keys/KeyStore.h"

#include <QCoreApplication>
#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#else
#include <QSettings>
#endif

namespace e360 {

#ifdef Q_OS_WIN

static std::wstring target(const QString& name) {
    return (QCoreApplication::organizationName() + '/' + QCoreApplication::applicationName() + '/' + name).toStdWString();
}

bool keepKey(const QString& name, const QByteArray& secret) {
    if (secret.isEmpty() || secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    std::wstring called = target(name);
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = called.data();
    c.CredentialBlobSize = DWORD(secret.size());
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(secret.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&c, 0);
}

QByteArray findKey(const QString& name) {
    CREDENTIALW* c = nullptr;
    if (!CredReadW(target(name).c_str(), CRED_TYPE_GENERIC, 0, &c)) return {};
    const QByteArray out(reinterpret_cast<const char*>(c->CredentialBlob), qsizetype(c->CredentialBlobSize));
    CredFree(c);
    return out;
}

void forgetKey(const QString& name) { CredDeleteW(target(name).c_str(), CRED_TYPE_GENERIC, 0); }

#else

bool keepKey(const QString& name, const QByteArray& secret) {
    if (secret.isEmpty()) return false;
    QSettings().setValue("keys/" + name, secret);
    return true;
}
QByteArray findKey(const QString& name) { return QSettings().value("keys/" + name).toByteArray(); }
void forgetKey(const QString& name) { QSettings().remove("keys/" + name); }

#endif

}  // namespace e360
