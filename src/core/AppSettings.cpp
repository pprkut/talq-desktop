#include "core/AppSettings.h"
#include <QCoreApplication>
#include <QSettings>
#include <QDebug>

#ifdef Q_OS_WIN
static const char *kAutoRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
#elif defined(Q_OS_LINUX)
#include "platform/linux/Autostart.h"
#endif

AppSettings::AppSettings(QObject *parent)
    : QObject(parent)
{
}

bool AppSettings::isAutoStart() const
{
#ifdef Q_OS_WIN
    QSettings reg(kAutoRunKey, QSettings::NativeFormat);
    return reg.contains(QCoreApplication::applicationName());
#elif defined(Q_OS_LINUX)
    return talq::autostart::isEnabled();
#else
    return false;
#endif
}

void AppSettings::setAutoStart(bool enabled)
{
#ifdef Q_OS_WIN
    QSettings reg(kAutoRunKey, QSettings::NativeFormat);
    QString appName = QCoreApplication::applicationName();

    if (enabled) {
        QString path = QCoreApplication::applicationFilePath().replace('/', '\\');
        reg.setValue(appName, "\"" + path + "\"");
        qDebug() << "AppSettings: auto-start enabled:" << path;
    } else {
        reg.remove(appName);
        qDebug() << "AppSettings: auto-start disabled";
    }
#elif defined(Q_OS_LINUX)
    if (!talq::autostart::setEnabled(enabled))
        qWarning() << "AppSettings: could not write the auto-start entry";
#else
    Q_UNUSED(enabled)
#endif
}

void AppSettings::restoreAutoStartChoiceOnce()
{
    QSettings s(QStringLiteral("TalQ"), QStringLiteral("TalQ"));
    if (s.value(QStringLiteral("General/autoStartChoiceRestored")).toBool())
        return;
    s.setValue(QStringLiteral("General/autoStartChoiceRestored"), true);
    // The setting exists only after somebody used the switch.
    const QVariant chosen = s.value(QStringLiteral("General/autoStart"));
    if (chosen.isValid() && !chosen.toBool() && isAutoStart())
        setAutoStart(false);
}
