#pragma once

#include <QHash>
#include <QObject>
#include <QString>

// Pop-ups through the desktop's own notification service (org.freedesktop.Notifications).
//
// TalQ's own pop-ups (ui/NotificationStack) place themselves in the corner of the screen. Under
// Wayland no program can place its windows, so there the desktop's notifications are the only ones
// that end up where they belong. On X11 the user picks (Settings > Notifications).
class DesktopNotifier : public QObject
{
    Q_OBJECT
public:
    explicit DesktopNotifier(QObject *parent = nullptr);

    // Whether a pop-up should go here rather than to TalQ's own stack.
    bool wanted(const QString &style) const;
    // True where the user has no say: TalQ's own pop-ups cannot work here.
    static bool isOnlyChoice();

    // `token` is the conversation; a second message of it replaces the first one's pop-up.
    void notify(const QString &title, const QString &message, const QString &token);

signals:
    void clicked(const QString &token);

private slots:
    void onAction(uint id, const QString &action);
    void onClosed(uint id, uint reason);
    void onActivationToken(uint id, const QString &token);

private:
    bool m_available = false;
    bool m_markup = false;
    QHash<QString, uint> m_shown;   // conversation -> its pop-up on screen
};
