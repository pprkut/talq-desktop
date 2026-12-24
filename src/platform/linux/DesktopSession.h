#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <optional>

// What TalQ asks of the desktop session over D-Bus: how long nobody has touched the computer,
// whether the screen is locked, and to keep the screen on. Windows answers these with
// GetLastInputInfo, WTS session messages and SetThreadExecutionState.
//
// Every question may go unanswered: which services exist depends on the desktop. GUI thread only.
namespace talq {

class DesktopSession : public QObject
{
    Q_OBJECT
public:
    static DesktopSession &instance();

    // Milliseconds since the last input anywhere on the desktop; nothing when this desktop does
    // not say. GNOME and Cinnamon answer always; the others on X11 only, as Wayland has no such query.
    std::optional<qint64> idleMs();

    // The screen is locked, or its screen saver is on.
    bool isLocked() const { return m_lockedHint || m_saverActive; }

    // Holds the screen on (and with it the computer awake) until switched off again.
    void setKeepAwake(bool on);

signals:
    void lockedChanged(bool locked);

private slots:
    void onSessionProperties(const QString &interface, const QVariantMap &changed, const QStringList &);
    void onSaverActive(bool active);

private:
    explicit DesktopSession(QObject *parent = nullptr);
    void watchLock();
    void update(bool &flag, bool value);
    void askToStayAwake();
    void letSleep();

    enum class IdleSource { Unknown, Mutter, Cinnamon, ScreenSaver, X11, None };
    std::optional<qint64> idleFrom(IdleSource source);
    IdleSource m_idleSource = IdleSource::Unknown;

    bool m_lockedHint = false;
    bool m_saverActive = false;

    bool m_wantAwake = false;
    bool m_asking = false;
    std::function<void()> m_release;   // set while the request stands
};

} // namespace talq
