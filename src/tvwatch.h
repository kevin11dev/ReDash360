#pragma once

#include <QHash>
#include <QObject>
#include <QStandardPaths>
#include <QStringList>
#include <QTimer>

// Plug a TV into the HDMI port and it's noticed, with its sound, without
// typing anything.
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

    // The graphics cards asleep with a port that has nothing plugged in
    // ("card1"), the ones to wake to look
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

    // What we changed, to put back when the screen is unplugged
    QString m_soundBefore;                  // the output sound played through
    QHash<QString, QString> m_profileBefore; // card -> its profile
    int m_attempt = 0;                      // a newer plug-in cancels an older one's tries
};