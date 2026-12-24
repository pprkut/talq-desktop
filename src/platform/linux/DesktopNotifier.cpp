#include "platform/linux/DesktopNotifier.h"
#include "platform/linux/AppId.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QGuiApplication>

namespace {
const QString kService = QStringLiteral("org.freedesktop.Notifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
}

DesktopNotifier::DesktopNotifier(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kService, kPath, kService, QStringLiteral("ActionInvoked"),
                this, SLOT(onAction(uint,QString)));
    bus.connect(kService, kPath, kService, QStringLiteral("NotificationClosed"),
                this, SLOT(onClosed(uint,uint)));
    bus.connect(kService, kPath, kService, QStringLiteral("ActivationToken"),
                this, SLOT(onActivationToken(uint,QString)));

    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(
        kService, kPath, kService, QStringLiteral("GetCapabilities"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QStringList> reply = *w;
        m_available = !reply.isError();
        m_markup = m_available && reply.value().contains(QStringLiteral("body-markup"));
        if (!m_available)
            qInfo().noquote() << "DesktopNotifier: no notification service, using TalQ's own pop-ups:"
                              << reply.error().message();
    });
}

bool DesktopNotifier::isOnlyChoice()
{
    return QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
}

bool DesktopNotifier::wanted(const QString &style) const
{
    return m_available && (isOnlyChoice() || style == QLatin1String("windows"));
}

void DesktopNotifier::notify(const QString &title, const QString &message, const QString &token)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("Notify"));
    const QVariantMap hints{
        {QStringLiteral("desktop-entry"), QString::fromLatin1(talq::linuxdesktop::kAppId)},
        {QStringLiteral("category"), QStringLiteral("im.received")},
        // NotificationManager has already played the sound the user picked, or none.
        {QStringLiteral("suppress-sound"), true},
    };
    m << QStringLiteral("TalQ") << (token.isEmpty() ? 0u : m_shown.value(token, 0u))
      << QString::fromLatin1(talq::linuxdesktop::kAppId) << title
      << (m_markup ? message.toHtmlEscaped() : message)
      << QStringList{QStringLiteral("default"), tr("Open")} << hints << -1;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, token](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<uint> id = *w;
        if (id.isError())
            qWarning().noquote() << "DesktopNotifier:" << id.error().message();
        else
            m_shown.insert(token, id.value());
    });
}

void DesktopNotifier::onAction(uint id, const QString &action)
{
    // The signal reaches every program on the bus; only our own pop-ups count.
    const QString token = m_shown.key(id, QString());
    if (action == QLatin1String("default") && m_shown.value(token, 0u) == id)
        emit clicked(token);
}

void DesktopNotifier::onClosed(uint id, uint)
{
    m_shown.removeIf([id](const std::pair<const QString &, uint &> &e) { return e.second == id; });
}

void DesktopNotifier::onActivationToken(uint id, const QString &token)
{
    // Comes just before the click. Qt reads it from here when the window asks to be raised;
    // without it a Wayland desktop does not let a window take the focus.
    for (const uint shown : std::as_const(m_shown))
        if (shown == id)
            qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
}
