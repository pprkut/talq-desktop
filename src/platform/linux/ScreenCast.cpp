#include "platform/linux/ScreenCast.h"
#include "core/MediaElements.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QDebug>
#include <QGuiApplication>
#include <QScreen>

namespace talq {

namespace {

const QString kService = QStringLiteral("org.freedesktop.portal.Desktop");
const QString kPath = QStringLiteral("/org/freedesktop/portal/desktop");
const QString kScreenCast = QStringLiteral("org.freedesktop.portal.ScreenCast");
const QString kRequest = QStringLiteral("org.freedesktop.portal.Request");
const QString kSession = QStringLiteral("org.freedesktop.portal.Session");

enum SourceType : uint { Screen = 1, Window = 2 };
constexpr uint kCursorInPicture = 2;

constexpr int kStillFrameMs = 200;   // the desktop sends a picture only when something changes

// A number the portal publishes about itself; 0 when there is none. The portal may have to be started
// for it.
uint portalNumber(const char *name)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                    QStringLiteral("Get"));
    m << kScreenCast << QString::fromLatin1(name);
    const QDBusReply<QDBusVariant> answer = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    return answer.isValid() ? answer.value().variant().toUInt() : 0;
}

bool isX11()
{
    return QGuiApplication::platformName() == QLatin1String("xcb");
}

GstElement *fromDescription(const QByteArray &pipeline)
{
    GError *error = nullptr;
    GstElement *bin = gst_parse_bin_from_description_full(pipeline.constData(), TRUE, nullptr,
                                                          GST_PARSE_FLAG_FATAL_ERRORS, &error);
    if (error) qWarning() << "ScreenCast:" << error->message;
    g_clear_error(&error);
    return bin;
}

} // namespace

ScreenCast::ScreenCast(QObject *parent)
    : QObject(parent)
{
}

ScreenCast::~ScreenCast()
{
    // A chooser that is still open goes with the request, the permission with the session.
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_request.isEmpty())
        bus.send(QDBusMessage::createMethodCall(kService, m_request, kRequest, QStringLiteral("Close")));
    if (!m_session.isEmpty())
        bus.send(QDBusMessage::createMethodCall(kService, m_session, kSession, QStringLiteral("Close")));
}

bool ScreenCast::usesPortal()
{
    // Without a portal there is nothing to fall back to on Wayland: let the share say so.
    return !isX11() || (portalNumber("AvailableSourceTypes") & Screen);
}

QString ScreenCast::description()
{
    const uint types = portalNumber("AvailableSourceTypes");
    if (!types)
        return isX11() ? QStringLiteral("directly from X11, whole screens only")
                       : QStringLiteral("NOT AVAILABLE (no xdg-desktop-portal with screen casts)");
    QStringList what;
    if (types & Screen) what << QStringLiteral("screens");
    if (types & Window) what << QStringLiteral("windows");
    return QStringLiteral("%1, by xdg-desktop-portal (ScreenCast version %2)")
        .arg(what.join(QStringLiteral(" and "))).arg(portalNumber("version"));
}

// Every step is a method that returns at once and answers later, with a signal of a request object.
// The object's path is known beforehand, so that no answer can come before we listen.
void ScreenCast::request(const QString &method, QVariantList arguments, QVariantMap options, Next next)
{
    static int count = 0;
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString token = QStringLiteral("talq%1").arg(++count);
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    m_request = kPath + QStringLiteral("/request/") + sender + QLatin1Char('/') + token;
    m_next = std::move(next);
    bus.connect(kService, m_request, kRequest, QStringLiteral("Response"), this, SLOT(onResponse(uint,QVariantMap)));

    options.insert(QStringLiteral("handle_token"), token);
    arguments << options;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kScreenCast, method);
    m.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, method](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) fail(method + QStringLiteral(": ") + w->error().message());
    });
}

void ScreenCast::onResponse(uint code, const QVariantMap &results)
{
    QDBusConnection::sessionBus().disconnect(kService, m_request, kRequest, QStringLiteral("Response"),
                                             this, SLOT(onResponse(uint,QVariantMap)));
    m_request.clear();
    const Next next = std::exchange(m_next, {});
    if (code == 1) {
        qInfo() << "ScreenCast: the user picked nothing";
        emit cancelled();
    } else if (code != 0 || !next) {
        fail(QStringLiteral("the desktop refused (%1)").arg(code));
    } else {
        next(results);
    }
}

void ScreenCast::fail(const QString &why)
{
    qWarning() << "ScreenCast:" << why;
    m_request.clear();
    m_next = {};
    emit failed(why);
}

void ScreenCast::ask(quintptr windowId)
{
    static int count = 0;
    request(QStringLiteral("CreateSession"), {},
            {{QStringLiteral("session_handle_token"), QStringLiteral("talq%1").arg(++count)}},
            [this, windowId](const QVariantMap &created) {
        m_session = created.value(QStringLiteral("session_handle")).toString();
        QDBusConnection::sessionBus().connect(kService, m_session, kSession, QStringLiteral("Closed"),
                                              this, SIGNAL(ended()));
        const QVariant session = QVariant::fromValue(QDBusObjectPath(m_session));

        QVariantMap wanted{{QStringLiteral("types"), portalNumber("AvailableSourceTypes") & (Screen | Window)},
                           {QStringLiteral("multiple"), false}};
        if (portalNumber("AvailableCursorModes") & kCursorInPicture)
            wanted.insert(QStringLiteral("cursor_mode"), kCursorInPicture);
        request(QStringLiteral("SelectSources"), {session}, wanted, [this, session, windowId](const QVariantMap &) {
            const QString parent = isX11() && windowId ? QStringLiteral("x11:") + QString::number(windowId, 16)
                                                       : QString();
            request(QStringLiteral("Start"), {session, parent}, {},
                    [this](const QVariantMap &started) { onStarted(started); });
        });
    });
}

void ScreenCast::onStarted(const QVariantMap &results)
{
    // a(ua{sv}): the PipeWire node of each picked thing, and what is known about it.
    const auto streams = results.value(QStringLiteral("streams")).value<QDBusArgument>();
    QVariantMap about;
    streams.beginArray();
    if (streams.atEnd()) return fail(QStringLiteral("the desktop gave no stream"));
    streams.beginStructure();
    streams >> m_node >> about;
    streams.endStructure();

    m_isWindow = about.value(QStringLiteral("source_type")).toUInt() == Window;
    if (!m_isWindow && about.contains(QStringLiteral("position"))) {
        const auto position = about.value(QStringLiteral("position")).value<QDBusArgument>();
        QPoint at;
        position.beginStructure();
        position >> at.rx() >> at.ry();
        position.endStructure();
        const QList<QScreen *> screens = QGuiApplication::screens();
        for (int i = 0; i < screens.size(); ++i)
            if (screens.at(i)->geometry().topLeft() == at) m_screenIndex = i;
    }
    qInfo() << "ScreenCast: sharing" << (m_isWindow ? "a window" : "a screen") << m_screenIndex << "node" << m_node;
    emit ready();
}

GstElement *ScreenCast::makeSource(int fps)
{
    // Each source has a connection of its own: one that was used cannot be used again.
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kScreenCast, QStringLiteral("OpenPipeWireRemote"));
    m << QVariant::fromValue(QDBusObjectPath(m_session)) << QVariantMap();
    const QDBusReply<QDBusUnixFileDescriptor> remote = QDBusConnection::sessionBus().call(m, QDBus::Block, 5000);
    if (!remote.isValid()) {
        qWarning() << "ScreenCast: OpenPipeWireRemote:" << remote.error().message();
        return nullptr;
    }

    GstElement *source = media::makePipeWireSource("cast");
    if (!source) return nullptr;
    // The stream has no fixed rate ("0/1"), and an encoder takes that for 30: name the one we hold it to.
    GstElement *bin = fromDescription("capsfilter name=in caps=video/x-raw ! videorate max-rate=" + QByteArray::number(fps)
                                      + " drop-only=true ! capssetter caps=video/x-raw,framerate="
                                      + QByteArray::number(fps) + "/1");
    if (!bin) {
        gst_object_unref(source);
        return nullptr;
    }
    // The element finds its connection by the number of the descriptor, so that must stay taken for as
    // long as the element lives.
    auto *fd = new QDBusUnixFileDescriptor(remote.value());
    g_object_set_data_full(G_OBJECT(source), "talq-remote", fd,
                           [](gpointer p) { delete static_cast<QDBusUnixFileDescriptor *>(p); });
    g_object_set(source, "fd", fd->fileDescriptor(), "path", QByteArray::number(m_node).constData(),
                 "keepalive-time", kStillFrameMs, nullptr);

    // In front of the rest, in place of the open end the description left.
    GstPad *open = gst_element_get_static_pad(bin, "sink");
    gst_element_remove_pad(bin, open);
    gst_object_unref(open);
    GstElement *in = gst_bin_get_by_name(GST_BIN(bin), "in");
    gst_bin_add(GST_BIN(bin), source);
    gst_element_link(source, in);
    gst_object_unref(in);

    // Elements ask for another round of negotiation whenever they are connected, and the source answers
    // by stopping the desktop's stream and starting it anew. The pictures are scaled and converted behind
    // it anyway, so there is nothing to negotiate.
    GstPad *out = gst_element_get_static_pad(bin, "src");
    gst_pad_add_probe(out, GST_PAD_PROBE_TYPE_EVENT_UPSTREAM, [](GstPad *, GstPadProbeInfo *info, gpointer) {
        return GST_EVENT_TYPE(GST_PAD_PROBE_INFO_EVENT(info)) == GST_EVENT_RECONFIGURE ? GST_PAD_PROBE_DROP
                                                                                       : GST_PAD_PROBE_OK;
    }, nullptr, nullptr);
    gst_object_unref(out);
    return bin;
}

GstElement *ScreenCast::makeX11Source(int screenIndex, int fps)
{
    const QList<QScreen *> screens = QGuiApplication::screens();
    if (!isX11() || screenIndex < 0 || screenIndex >= screens.size()) return nullptr;
    // Qt scales the size of a screen, not where it begins.
    const QScreen *screen = screens.at(screenIndex);
    const QPoint from = screen->geometry().topLeft();
    const QSize size = (QSizeF(screen->geometry().size()) * screen->devicePixelRatio()).toSize();
    return fromDescription(QStringLiteral("ximagesrc use-damage=false startx=%1 starty=%2 endx=%3 endy=%4 "
                                          "! capsfilter caps=video/x-raw,framerate=%5/1")
                               .arg(from.x()).arg(from.y()).arg(from.x() + size.width() - 1)
                               .arg(from.y() + size.height() - 1).arg(fps).toLatin1());
}

} // namespace talq
