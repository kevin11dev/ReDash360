#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Settings > Preferences > Performance While Playing: while a game is
// running, the PC uses its Performance power profile, so the game gets the
// full speed of the processor and graphics card. When the game closes it
// goes straight back to the profile it was on (Balanced, say), so it isn't
// running flat out the rest of the time.
//
// It asks power-profiles-daemon (or tuned-ppd), the same thing Plasma's and
// GNOME's power profile switch use, to hold Performance while the game runs.
// A hold ends by itself if ReDash360 quits or crashes, so the PC is never
// left on Performance. If the profile is changed while you play (you pick
// one, or Plasma does as the charger comes out), that one is kept until the
// next game, or until the charger goes back in.
class PerformanceMode : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Turned on and off in Preferences (Main.qml binds it)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    // Is there a Performance profile to switch to? power-profiles-daemon is
    // running, and this PC has one
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)

public:
    explicit PerformanceMode(QObject *parent = nullptr);
    ~PerformanceMode() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool available() const { return m_available; }

signals:
    void enabledChanged();
    void availableChanged();

private slots:
    // power-profiles-daemon: a hold has ended
    void profileReleased(uint cookie);
    // UPower: the charger went in or came out
    void powerChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void findService(int index);    // which power-profiles-daemon there is, and if it has Performance
    void check();                   // the timer: is a game running?
    void hold();
    void release();

    bool m_enabled = false;
    bool m_available = false;
    bool m_finding = false;
    int m_service = -1;             // in services[] (performancemode.cpp); -1: none found
    QTimer m_timer;

    bool m_playing = false;
    QElapsedTimer m_lastSeen;       // when the game was last seen running
    bool m_asking = false;          // a HoldProfile on its way
    uint m_cookie = 0;              // the hold we have; 0: none
    bool m_letGo = false;           // someone else changed the profile during this game
    bool m_failed = false;          // the hold was refused; said so once
};