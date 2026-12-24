// Before any Qt header: Qt's `signals` macro breaks GIO's.
#include <libsecret/secret.h>

#include "platform/linux/SecretStore.h"
#include "platform/linux/AppId.h"

#include <QDebug>

namespace talq::secrets {

namespace {

const SecretSchema *schema()
{
    static const SecretSchema s = {
        talq::linuxdesktop::kAppId, SECRET_SCHEMA_NONE,
        { { "item", SECRET_SCHEMA_ATTRIBUTE_STRING }, { nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING } },
        0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr
    };
    return &s;
}

// Logs and frees an error; true when there was one. Never the secret, only the reason.
bool failed(const char *what, GError *err)
{
    if (!err)
        return false;
    qWarning().noquote() << "SecretStore:" << what << "failed:" << QString::fromUtf8(err->message);
    g_error_free(err);
    return true;
}

} // namespace

bool save(const QString &item, const QByteArray &value)
{
    // Base64: the store's calls take text, and an organisation's keys are raw bytes.
    QByteArray text = value.toBase64();
    GError *err = nullptr;
    const gboolean ok = secret_password_store_sync(
        schema(), SECRET_COLLECTION_DEFAULT, item.toUtf8().constData(), text.constData(),
        nullptr, &err, "item", item.toUtf8().constData(), nullptr);
    text.fill('\0');
    return !failed("saving", err) && ok;
}

std::optional<QByteArray> load(const QString &item)
{
    GError *err = nullptr;
    gchar *text = secret_password_lookup_sync(schema(), nullptr, &err,
                                              "item", item.toUtf8().constData(), nullptr);
    if (failed("reading", err) || !text)
        return std::nullopt;
    const QByteArray value = QByteArray::fromBase64(QByteArray::fromRawData(text, qsizetype(qstrlen(text))));
    secret_password_free(text);
    return value;
}

void remove(const QString &item)
{
    GError *err = nullptr;
    secret_password_clear_sync(schema(), nullptr, &err, "item", item.toUtf8().constData(), nullptr);
    failed("removing", err);
}

} // namespace talq::secrets
