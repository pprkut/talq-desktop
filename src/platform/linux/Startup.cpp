#include "platform/linux/Startup.h"
#include "core/InstanceProfile.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QStandardPaths>

namespace talq::startup {

namespace {

constexpr QFileDevice::Permissions kOnlyMe =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
           + QLatin1Char('/') + talq::profile::organizationName();
}

QString programDir()
{
    return QFileInfo(QFile::symLinkTarget(QStringLiteral("/proc/self/exe"))).absolutePath();
}

} // namespace

void keepFilesPrivate()
{
    for (const auto where : {QStandardPaths::GenericDataLocation, QStandardPaths::GenericConfigLocation,
                             QStandardPaths::GenericCacheLocation}) {
        const QString dir = QStandardPaths::writableLocation(where)
                            + QLatin1Char('/') + talq::profile::organizationName();
        if (QDir().mkpath(dir))
            QFile::setPermissions(dir, kOnlyMe);
    }
    if (qEnvironmentVariableIsSet("TMPDIR"))
        return;   // the user's own choice
    const QString dir = cacheDir() + QStringLiteral("/tmp");
    if (QDir().mkpath(dir))
        qputenv("TMPDIR", QFile::encodeName(dir));
}

void addOwnMediaPlugins()
{
    const QString here = programDir();
    QString own;
    for (const QString &dir : {here + QStringLiteral("/gst-plugins"),
                               here + QStringLiteral("/../lib/talq/gst-plugins")}) {
        if (QFileInfo(dir).isDir()) {
            own = QDir::cleanPath(dir);
            break;
        }
    }
    if (own.isEmpty())
        return;
    // GST_PLUGIN_PATH is searched besides the system's folder, so the user's own entries stay.
    const QByteArray before = qgetenv("GST_PLUGIN_PATH");
    qputenv("GST_PLUGIN_PATH", QFile::encodeName(own) + (before.isEmpty() ? QByteArray() : ":" + before));
    // With a folder the others do not have, sharing GStreamer's registry file would have TalQ and
    // every other GStreamer program rebuild it in turns.
    if (!qEnvironmentVariableIsSet("GST_REGISTRY") && QDir().mkpath(cacheDir()))
        qputenv("GST_REGISTRY", QFile::encodeName(cacheDir() + QStringLiteral("/media-registry.bin")));
}

QString runtimeFile(const QString &name)
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) {
        dir = cacheDir();
        QDir().mkpath(dir);
    }
    return dir + QLatin1Char('/') + name;
}

QString logDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
           + QLatin1Char('/') + talq::profile::organizationName() + QStringLiteral("/TalQ");
}

void useSystemFonts()
{
    // resources/fonts/uno-fluent-icons.ttf (Apache 2.0): the glyphs of Segoe Fluent Icons, at the
    // same code points.
    const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/uno-fluent-icons.ttf"));
    const QStringList icons = QFontDatabase::applicationFontFamilies(id);
    if (icons.isEmpty())
        qWarning() << "Startup: the icon font did not load; buttons will have no icons";
    for (const QString &name : {QStringLiteral("Segoe Fluent Icons"), QStringLiteral("Segoe MDL2 Assets")})
        QFont::insertSubstitutions(name, icons);

    const QString fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    for (const QString &name : {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas")})
        QFont::insertSubstitution(name, fixed);
}

} // namespace talq::startup
