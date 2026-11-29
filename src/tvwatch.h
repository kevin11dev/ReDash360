#pragma once

#include <QHash>
#include <QObject>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>

#include <atomic>
#include <memory>

// Plug a TV into the HDMI port and it's noticed, with its sound, without
// typing anything.
//
// On many laptops the HDMI port belongs to the graphics card that sleeps when
// nothing uses it, and asleep it doesn't notice a cable. So on the charger,
// the cards with HDMI or DisplayPort ports are kept awake while the dashboard
// runs: read now and then (their PCI details, the way lspci does), before
// they'd nap. One that's asleep wakes once and then stays awake, so it
// notices a TV straight away. Not woken over and over, which you'd see as a
// stutter (each time a card wakes, the desktop looks at its screens again).
// On battery they're left to sleep.
//
// When a TV or monitor is plugged in, its sound output is turned on if it
// isn't yet, and sound switches to it. Unplugged, sound goes back.
class TvWatch : public QObject
{
    Q_OBJECT

public:
    // The folders it reads (Linux's), and pactl, which PipeWire and
    // PulseAudio both answer; other ones for testing
    explicit TvWatch(QObject *parent = nullptr,
                     const QString &drm = "/sys/class/drm",
                     const QString &power = "/sys/class/power_supply",
                     const QString &pactl = QStandardPaths::findExecutable("pactl"));

    // The screens plugged into a port ("card1-HDMI-A-1"), not the laptop's own
    static QStringList screens(const QString &drm);

    // The graphics cards a TV could be plugged into: with a port that has
    // nothing plugged in, and that can sleep ("card1")
    static QStringList emptyCards(const QString &drm);

    // Those of them asleep now
    static QStringList sleepingCards(const QString &drm);

    // Look now (it also looks by itself every few seconds)
    void look();

    // How often it looks, in milliseconds
    int lookEvery() const { return m_timer.interval(); }

signals:
    void screensChanged(const QStringList &screens);

private:
    void wake(const QString &card);
    void soundToScreen(int triesLeft);
    void soundBack();
    QByteArray pactl(const QStringList &arguments) const;

    QString m_drm;
    QString m_power;
    QString m_pactl;
    QStringList m_screens;
    QTimer m_timer;
    QStringList m_woken;                    // said once per card in the log
    QHash<QString, std::shared_ptr<std::atomic_bool>> m_waking;   // card -> still waking from last time

    // What we changed, to put back when the screen is unplugged
    QString m_soundBefore;                  // the output sound played through
    QHash<QString, QString> m_profileBefore; // card -> its profile
    int m_attempt = 0;                      // a newer plug-in cancels an older one's tries
};