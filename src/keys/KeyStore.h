// Keeps keys and sign-ins between runs, in Windows' Credential Manager: encrypted, and only for this Windows account.
// Never write one to the settings, a project or a log. Elsewhere, which is only for building and testing, they lie in the
// settings unprotected.
#pragma once

#include <QByteArray>
#include <QString>

namespace e360 {

// `name` says what it is for, such as "youtube". At most 2,500 bytes.
bool keepKey(const QString& name, const QByteArray& secret);
QByteArray findKey(const QString& name);  // empty when there is none
void forgetKey(const QString& name);

}  // namespace e360
