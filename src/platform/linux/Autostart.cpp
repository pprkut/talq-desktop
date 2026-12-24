#include "platform/linux/Autostart.h"
#include "platform/linux/AppId.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace talq::autostart {

namespace {

QString entryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
           + QStringLiteral("/autostart/") + QLatin1String(talq::linuxdesktop::kAppId)
           + QStringLiteral(".desktop");
}

// The Exec key's quoting (Desktop Entry Specification): quoted, with these escaped, the backslash
// once more because the value is a string, and % doubled as it starts a field code.
QString quotedForExec(const QString &path)
{
    QString out;
    for (const QChar c : path) {
        if (c == QLatin1Char('\\'))
            out += QStringLiteral("\\\\\\\\");
        else if (c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('$'))
            out += QStringLiteral("\\\\") + c;
        else if (c == QLatin1Char('%'))
            out += QStringLiteral("%%");
        else
            out += c;
    }
    return QLatin1Char('"') + out + QLatin1Char('"');
}

} // namespace

bool isEnabled()
{
    QFile f(entryPath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    // Desktops switch an entry off by writing one of these into it rather than deleting it.
    const QList<QByteArray> lines = f.readAll().split('\n');
    for (const QByteArray &line : lines) {
        const QByteArray l = line.trimmed().replace(" ", "");
        if (l == "Hidden=true" || l == "X-GNOME-Autostart-enabled=false")
            return false;
    }
    return true;
}

bool setEnabled(bool on)
{
    const QString path = entryPath();
    if (!on)
        return !QFile::exists(path) || QFile::remove(path);

    // Inside an AppImage the program's own path is a mount that is gone after a restart.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QString program = appImage.isEmpty() ? QCoreApplication::applicationFilePath() : appImage;
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write("[Desktop Entry]\nType=Application\nName=TalQ\nIcon=");
    f.write(talq::linuxdesktop::kAppId);
    f.write("\nExec=" + quotedForExec(program).toUtf8());
    f.write("\nTerminal=false\nX-GNOME-Autostart-enabled=true\n");
    return f.commit();
}

} // namespace talq::autostart
