#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

// Settings > Preferences > Dim Screen: the dashboard goes dark by itself when
// nothing's been pressed for a while, like the 360 did, and any button, key,
// click or mouse move brings it back (that first press only wakes it, so it
// doesn't open anything). While it's on and the dashboard is in front, the
// desktop is asked not to dim or turn off the screen itself, so it's the
// dashboard's dimming you see. It never turns the screen off itself. In a
// game or on the desktop it does nothing.
class ScreenDim : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Minutes with nothing pressed before it dims; 0 = never (and the desktop dims as usual)
    Q_PROPERTY(int minutes READ minutes WRITE setMinutes NOTIFY minutesChanged)
    // Is the dashboard the window in front? Only then does it count, dim, or keep the desktop from dimming
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)
    // Dark now (Main.qml draws it)
    Q_PROPERTY(bool dimmed READ dimmed NOTIFY dimmedChanged)

public:
    explicit ScreenDim(QObject *parent = nullptr);
    ~ScreenDim() override;

    int minutes() const { return m_minutes; }
    void setMinutes(int minutes);
    bool watching() const { return m_watching; }
    void setWatching(bool watching);
    bool dimmed() const { return m_dimmed; }

signals:
    void minutesChanged();
    void watchingChanged();
    void dimmedChanged();

protected:
    // Every key, click and mouse move in the app comes through here while it's watching
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool on() const { return m_minutes > 0 && m_watching; }
    void update();              // after minutes or watching change
    void check();               // the timer: time to dim yet?
    void setDimmed(bool dimmed);
    void keepScreenOn(bool keep);

    int m_minutes = 0;
    bool m_watching = false;
    bool m_dimmed = false;
    bool m_filtering = false;
    QElapsedTimer m_lastInput;  // restarted by every press, so the timer itself isn't touched each time
    QTimer m_timer;

    // The press that woke it: its key (and the key's repeats) and the mouse
    // button are kept from the dashboard until they're let go
    int m_wakeKey = 0;
    bool m_wakeButton = false;
    QPointF m_mouseAt{-1, -1};

    // The desktop's "don't dim" (org.freedesktop.ScreenSaver Inhibit)
    bool m_keepScreenOn = false;
    bool m_asking = false;
    uint m_cookie = 0;
};