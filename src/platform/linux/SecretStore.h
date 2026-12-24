#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

// The user's password store, through the freedesktop Secret Service (GNOME Keyring, KWallet,
// KeePassXC). The counterpart of the Windows Credential Manager calls in AuthManager.cpp and
// Organisation.cpp.
//
// There is no fallback to a file: without a password store save() says false, the sign-in lasts
// until TalQ quits, and nothing readable is left on disk.
namespace talq::secrets {

// `item` names the secret, with the profile's prefix ("TalQ/NextcloudAppPassword").
bool save(const QString &item, const QByteArray &value);
std::optional<QByteArray> load(const QString &item);
void remove(const QString &item);

} // namespace talq::secrets
