#include "platform/linux/GpuInfo.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSysInfo>
#include <gst/gst.h>

namespace talq::gpu {

namespace {

QString firstLine(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readLine()).trimmed() : QString();
}

// The card's name in the PCI id list most systems have. "TigerLake-LP GT2 [Iris Xe Graphics]" becomes
// "Iris Xe Graphics": the brackets hold the name it is sold under.
QString pciName(const QString &vendor, const QString &device)
{
    for (const char *path : {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids"}) {
        QFile f(QString::fromLatin1(path));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray vendorLine = vendor.toLatin1() + "  ";
        const QByteArray deviceLine = '\t' + device.toLatin1() + "  ";
        bool inVendor = false;
        while (!f.atEnd()) {
            const QByteArray line = f.readLine();
            if (line.startsWith('#') || line.trimmed().isEmpty()) continue;
            if (!line.startsWith('\t')) {
                if (inVendor) break;
                inVendor = line.startsWith(vendorLine);
            } else if (inVendor && line.startsWith(deviceLine)) {
                const QString name = QString::fromUtf8(line.mid(deviceLine.size())).trimmed();
                static const QRegularExpression sold(QStringLiteral("\\[([^\\]]+)\\]"));
                const auto m = sold.match(name);
                return m.hasMatch() ? m.captured(1) : name;
            }
        }
    }
    return {};
}

QString vendorName(const QString &vendor)
{
    if (vendor == QLatin1String("8086")) return QStringLiteral("Intel");
    if (vendor == QLatin1String("1002")) return QStringLiteral("AMD");
    if (vendor == QLatin1String("10de")) return QStringLiteral("NVIDIA");
    return {};
}

} // namespace

QVector<Card> cards()
{
    QVector<Card> out;
    const QDir drm(QStringLiteral("/sys/class/drm"));
    static const QRegularExpression card(QStringLiteral("^card\\d+$"));
    for (const QString &entry : drm.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (!card.match(entry).hasMatch()) continue;
        const QString device = drm.filePath(entry) + QStringLiteral("/device");
        Card c;
        c.driver = QFileInfo(QFileInfo(device + QStringLiteral("/driver")).canonicalFilePath()).fileName();
        const QString vendor = firstLine(device + QStringLiteral("/vendor")).remove(QStringLiteral("0x"));
        const QString model = firstLine(device + QStringLiteral("/device")).remove(QStringLiteral("0x"));
        if (!vendor.isEmpty() && !model.isEmpty()) {
            c.id = vendor + ':' + model;
            const QString name = pciName(vendor, model);
            c.name = (vendorName(vendor) + ' ' + (name.isEmpty() ? c.id : name)).trimmed();
        } else {
            QFile compatible(device + QStringLiteral("/of_node/compatible"));
            if (compatible.open(QIODevice::ReadOnly))
                c.id = QString::fromLatin1(compatible.readAll().split('\0').constFirst());
            c.name = c.driver;
        }
        if (!c.name.isEmpty()) out.append(c);
    }
    return out;
}

QString signature()
{
    QStringList parts;
    for (const Card &c : cards()) parts << c.id + '/' + c.driver;
    if (parts.isEmpty()) return {};
    parts << QSysInfo::kernelVersion();
    gchar *gst = gst_version_string();
    parts << QString::fromUtf8(gst);
    g_free(gst);
    // The part of the driver that runs in the process, which an update of the system replaces.
    qint64 newest = 0;
    QStringList dirs = qEnvironmentVariable("LIBVA_DRIVERS_PATH").split(':', Qt::SkipEmptyParts);
    for (const char *lib : {"/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu", "/usr/lib64", "/usr/lib"}) {
        const QString dir = QString::fromLatin1(lib);
        dirs << dir + QStringLiteral("/dri");
        newest = qMax(newest, QFileInfo(dir + QStringLiteral("/libnvidia-encode.so.1")).lastModified().toSecsSinceEpoch());
    }
    for (const QString &dir : dirs)
        for (const QFileInfo &f : QDir(dir).entryInfoList({QStringLiteral("*_drv_video.so")}, QDir::Files))
            newest = qMax(newest, f.lastModified().toSecsSinceEpoch());
    parts << QString::number(newest);
    return parts.join('|');
}

} // namespace talq::gpu
