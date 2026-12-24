#include "platform/linux/DesktopSession.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDebug>
#include <QGuiApplication>
#include <QLibrary>

namespace talq {

namespace {

constexpr int kAnswerMs = 500;   // these are asked on the GUI thread

QDBusMessage call(const char *service, const char *path, const char *interface, const char *method)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QLatin1String(service), QLatin1String(path),
                                                    QLatin1String(interface), QLatin1String(method));
    m.setAutoStartService(false);
    return m;
}

std::optional<qint64> askNumber(const QDBusMessage &question)
{
    const QDBusMessage answer = QDBusConnection::sessionBus().call(question, QDBus::Block, kAnswerMs);
    if (answer.type() != QDBusMessage::ReplyMessage || answer.arguments().isEmpty())
        return std::nullopt;
    bool ok = false;
    const qint64 n = answer.arguments().constFirst().toLongLong(&ok);
    return ok ? std::optional<qint64>(n) : std::nullopt;
}

// The X server's own idle clock, from the MIT-SCREEN-SAVER extension. libXss is looked up at run
// time: it answers only on X11, and TalQ must not need it elsewhere.
std::optional<qint64> x11IdleMs()
{
    // Under Wayland this would be XWayland, which sees only the input of X programs.
    auto *x11 = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QX11Application>() : nullptr;
    if (!x11 || !x11->display() || qEnvironmentVariable("XDG_SESSION_TYPE") == QLatin1String("wayland"))
        return std::nullopt;
    struct Info {   // XScreenSaverInfo
        unsigned long window;
        int state;
        int kind;
        unsigned long tilOrSince;
        unsigned long idle;
        unsigned long eventMask;
    };
    using Alloc = Info *(*)();
    using Query = int (*)(Display *, unsigned long, Info *);
    using Root = unsigned long (*)(Display *);
    static const auto alloc = Alloc(QLibrary::resolve(QStringLiteral("Xss"), 1, "XScreenSaverAllocInfo"));
    static const auto query = Query(QLibrary::resolve(QStringLiteral("Xss"), 1, "XScreenSaverQueryInfo"));
    static const auto root = Root(QLibrary::resolve(QStringLiteral("X11"), 6, "XDefaultRootWindow"));
    static Info *const info = alloc ? alloc() : nullptr;
    if (!info || !query || !root || !query(x11->display(), root(x11->display()), info))
        return std::nullopt;
    return qint64(info->idle);
}

} // namespace

DesktopSession &DesktopSession::instance()
{
    // The application's child, not a static: it must go before Qt's D-Bus threads do.
    static DesktopSession *const it = new DesktopSession(QCoreApplication::instance());
    return *it;
}

DesktopSession::DesktopSession(QObject *parent)
    : QObject(parent)
{
    watchLock();
}

// ---- Idle -----------------------------------------------------------------------------------

std::optional<qint64> DesktopSession::idleFrom(IdleSource source)
{
    switch (source) {
    case IdleSource::Mutter:
        return askNumber(call("org.gnome.Mutter.IdleMonitor", "/org/gnome/Mutter/IdleMonitor/Core",
                              "org.gnome.Mutter.IdleMonitor", "GetIdletime"));
    case IdleSource::Cinnamon:
        return askNumber(call("org.cinnamon.Muffin.IdleMonitor", "/org/cinnamon/Muffin/IdleMonitor/Core",
                              "org.cinnamon.Muffin.IdleMonitor", "GetIdletime"));
    case IdleSource::ScreenSaver:
        // KDE, in milliseconds. An error under Wayland.
        return askNumber(call("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver",
                              "org.freedesktop.ScreenSaver", "GetSessionIdleTime"));
    case IdleSource::X11:
        return x11IdleMs();
    default:
        return std::nullopt;
    }
}

std::optional<qint64> DesktopSession::idleMs()
{
    if (m_idleSource == IdleSource::None)
        return std::nullopt;
    if (m_idleSource != IdleSource::Unknown)
        return idleFrom(m_idleSource);
    // The X server first: no round trip through another program, and never in another unit.
    for (const IdleSource s : {IdleSource::X11, IdleSource::Mutter, IdleSource::Cinnamon, IdleSource::ScreenSaver}) {
        if (const std::optional<qint64> ms = idleFrom(s)) {
            m_idleSource = s;
            qInfo() << "DesktopSession: idle time from source" << int(s);
            return ms;
        }
    }
    m_idleSource = IdleSource::None;
    qInfo() << "DesktopSession: this desktop does not tell the idle time; "
               "Away follows the screen lock only";
    return std::nullopt;
}

// ---- Lock -----------------------------------------------------------------------------------

void DesktopSession::watchLock()
{
    // Two sources, as no desktop has to provide either: logind's LockedHint (GNOME, KDE) and the
    // screen saver interfaces' ActiveChanged (all of them, under their own names).
    for (const char *name : {"org.freedesktop.ScreenSaver", "org.gnome.ScreenSaver",
                             "org.cinnamon.ScreenSaver", "org.mate.ScreenSaver", "org.xfce.ScreenSaver"})
        QDBusConnection::sessionBus().connect(QString(), QString(), QLatin1String(name),
                                              QStringLiteral("ActiveChanged"), this, SLOT(onSaverActive(bool)));

    // "session/auto" can be asked but emits no signals: those come from the session's real path.
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    QDBusMessage ask = call("org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                            "org.freedesktop.DBus.Properties", "GetAll");
    ask << QStringLiteral("org.freedesktop.login1.Session");
    auto *props = new QDBusPendingCallWatcher(bus.asyncCall(ask), this);
    connect(props, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *w;
        if (reply.isError()) {
            qInfo().noquote() << "DesktopSession: no login session:" << reply.error().message();
            return;
        }
        const QVariantMap all = reply.value();
        update(m_lockedHint, all.value(QStringLiteral("LockedHint")).toBool());
        QDBusMessage find = call("org.freedesktop.login1", "/org/freedesktop/login1",
                                 "org.freedesktop.login1.Manager", "GetSession");
        find << all.value(QStringLiteral("Id")).toString();
        auto *path = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(find), this);
        connect(path, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *p) {
            p->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> where = *p;
            if (where.isError())
                return;
            QDBusConnection::systemBus().connect(
                QStringLiteral("org.freedesktop.login1"), where.value().path(),
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                this, SLOT(onSessionProperties(QString,QVariantMap,QStringList)));
        });
    });
}

void DesktopSession::onSessionProperties(const QString &, const QVariantMap &changed, const QStringList &)
{
    const auto it = changed.constFind(QStringLiteral("LockedHint"));
    if (it != changed.cend())
        update(m_lockedHint, it->toBool());
}

void DesktopSession::onSaverActive(bool active)
{
    update(m_saverActive, active);
}

void DesktopSession::update(bool &flag, bool value)
{
    const bool before = isLocked();
    flag = value;
    if (isLocked() != before)
        emit lockedChanged(isLocked());
}

// ---- Keep awake ----------------------------------------------------------------------------

void DesktopSession::setKeepAwake(bool on)
{
    m_wantAwake = on;
    if (on && !m_release && !m_asking)
        askToStayAwake();
    else if (!on && m_release)
        letSleep();
    // Off while the request is still under way: its answer finds nobody wants it, and gives it back.
}

void DesktopSession::letSleep()
{
    const std::function<void()> release = std::move(m_release);
    m_release = nullptr;
    release();
    qInfo() << "DesktopSession: the screen may turn off again";
}

void DesktopSession::askToStayAwake()
{
    m_asking = true;
    auto granted = [this](std::function<void()> release) {
        m_asking = false;
        m_release = std::move(release);
        if (m_wantAwake)
            qInfo() << "DesktopSession: screen kept on";
        else
            letSleep();
    };

    QDBusMessage ask = call("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver",
                            "org.freedesktop.ScreenSaver", "Inhibit");
    ask.setAutoStartService(true);
    ask << QStringLiteral("TalQ") << QStringLiteral("In a call or playing a video");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ask), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, granted](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<uint> cookie = *w;
        if (!cookie.isError()) {
            granted([id = cookie.value()]() {
                QDBusMessage m = call("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver",
                                      "org.freedesktop.ScreenSaver", "UnInhibit");
                m << id;
                QDBusConnection::sessionBus().asyncCall(m);
            });
            return;
        }
        // Desktops without that service, and sandboxes: the portal.
        QDBusMessage portal = call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                   "org.freedesktop.portal.Inhibit", "Inhibit");
        portal.setAutoStartService(true);
        constexpr uint kSuspend = 4, kIdle = 8;
        portal << QString() << (kSuspend | kIdle)
               << QVariantMap{{QStringLiteral("reason"), QStringLiteral("In a call or playing a video")}};
        auto *p = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(portal), this);
        connect(p, &QDBusPendingCallWatcher::finished, this, [this, granted](QDBusPendingCallWatcher *p) {
            p->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> handle = *p;
            if (handle.isError()) {
                m_asking = false;
                qWarning().noquote() << "DesktopSession: cannot keep the screen on:" << handle.error().message();
                return;
            }
            granted([path = handle.value().path()]() {
                QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
                    QStringLiteral("org.freedesktop.portal.Desktop"), path,
                    QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Close")));
            });
        });
    });
}

} // namespace talq
