#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <gst/gst.h>

// What the user shares of the screen, on Linux.
//
// Programs do not read the screen there, they ask the desktop: xdg-desktop-portal shows a chooser of
// the desktop's own, and gives a PipeWire stream of what was picked. That works on Wayland and on the
// big X11 desktops. An X11 desktop without it is read directly, see makeX11Source().
//
// One object is one permission: it lasts until the object is deleted, or until the user takes it back
// in the desktop (ended()). A share that has to start over gets another source from it, unasked.

namespace talq {

class ScreenCast : public QObject
{
    Q_OBJECT

public:
    explicit ScreenCast(QObject *parent = nullptr);
    ~ScreenCast() override;

    // Whether sharing goes through the desktop here. Asks over D-Bus.
    static bool usesPortal();
    // For the diagnostics.
    static QString description();

    // Shows the desktop's chooser, over the window `windowId` when the platform can say so. Answers
    // with one of ready(), cancelled() and failed().
    void ask(quintptr windowId);

    // From ready() on.
    bool isWindow() const { return m_isWindow; }
    int screenIndex() const { return m_screenIndex; }   // in QGuiApplication::screens(); -1: not known

    // The pictures, at most `fps` a second and a few a second while nothing changes. Floating; nullptr
    // when it cannot be had. Blocks for the answer of the portal.
    GstElement *makeSource(int fps);

    // A screen of an X11 desktop, by its place in QGuiApplication::screens().
    static GstElement *makeX11Source(int screenIndex, int fps);

signals:
    void ready();
    void cancelled();
    void failed(const QString &reason);
    void ended();

private slots:
    void onResponse(uint code, const QVariantMap &results);

private:
    using Next = std::function<void(const QVariantMap &)>;
    void request(const QString &method, QVariantList arguments, QVariantMap options, Next next);
    void onStarted(const QVariantMap &results);
    void fail(const QString &why);

    QString m_session;     // object paths
    QString m_request;     // the one the desktop is working on
    Next m_next;
    uint m_node = 0;
    bool m_isWindow = false;
    int m_screenIndex = -1;
};

} // namespace talq
