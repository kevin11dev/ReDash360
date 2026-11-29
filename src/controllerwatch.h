#pragma once

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <functional>

#define SDL_MAIN_HANDLED
#include <SDL.h>

// SDL finds most controllers itself, straight away, but can miss one that
// Linux only lets you use a moment after it appears (a Bluetooth controller
// coming back, often). This compares the controllers Linux has with SDL's,
// and when Linux has one SDL hasn't got, twice running, SDL starts over to
// find it (lookAgain).
//
// It looks every 100 ms for 10 seconds after anything comes or goes in
// /dev/input, and every second the rest of the time, so a controller Linux
// is slow to hand over is still found within about 2 seconds.
class ControllerWatch
{
public:
    explicit ControllerWatch(std::function<void()> lookAgain,
                             const QString &devices = "/dev/input",
                             const QString &sysfs = "/sys/class/input")
        : m_lookAgain(std::move(lookAgain))
        , m_devices(devices)
        , m_sysfs(sysfs)
    {
        m_quick.setInterval(100);
        QObject::connect(&m_quick, &QTimer::timeout, &m_quick, [this] {
            look();
            if (m_since.elapsed() > 10000)
                m_quick.stop();
        });
        m_steady.setInterval(1000);
        QObject::connect(&m_steady, &QTimer::timeout, &m_steady, [this] { look(); });
        m_steady.start();

        QObject::connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_quick, [this] {
            m_since.start();
            m_missing = 0;
            m_quick.start();
        });
        m_watcher.addPath(devices);
    }

    // The controllers Linux has ("event12"). With devices ("/dev/input"),
    // only the ones you can use already (Linux gives you a new one a moment
    // after it appears)
    static QStringList gamepadDevices(const QString &sysfs = "/sys/class/input", const QString &devices = {})
    {
        constexpr int ButtonSouth = 0x130;
        constexpr int WordBits = QT_POINTER_SIZE * 8;
        QStringList found;
        const QDir folder(sysfs);
        for (const QString &device : folder.entryList({ "event*" }, QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot)) {
            QFile keys(folder.filePath(device + "/device/capabilities/key"));
            if (!keys.open(QIODevice::ReadOnly))
                continue;
            QStringList words = QString::fromLatin1(keys.readAll()).simplified().split(' ', Qt::SkipEmptyParts);
            std::reverse(words.begin(), words.end());     // the lowest first
            const int word = ButtonSouth / WordBits;
            if (word < words.size() && (words.at(word).toULongLong(nullptr, 16) >> (ButtonSouth % WordBits)) & 1
                && (devices.isEmpty() || QFileInfo(devices + "/" + device).isReadable()))
                found << device;
        }
        return found;
    }

    static int gamepadsOnSystem(const QString &sysfs = "/sys/class/input", const QString &devices = {})
    {
        return gamepadDevices(sysfs, devices).size();
    }

private:
    // SDL starts over only for a controller it hasn't been given that
    // chance for, so one it never takes (a few devices look like a
    // controller and aren't) doesn't make it start over every second. One
    // that goes and comes back (the same name, often) gets a new chance.
    void look()
    {
        const QStringList devices = gamepadDevices(m_sysfs, m_devices);
        m_tried.erase(std::remove_if(m_tried.begin(), m_tried.end(),
                                     [&devices](const QString &device) { return !devices.contains(device); }),
                      m_tried.end());
        const bool fresh = std::any_of(devices.cbegin(), devices.cend(),
                                       [this](const QString &device) { return !m_tried.contains(device); });
        if (devices.size() <= SDL_NumJoysticks() || !fresh) {
            m_missing = 0;
            return;
        }
        if (++m_missing >= 2) {
            m_missing = 0;
            m_tried = devices;
            m_lookAgain();
        }
    }

    std::function<void()> m_lookAgain;
    QString m_devices;
    QString m_sysfs;
    QFileSystemWatcher m_watcher;
    QTimer m_quick;                 // just after something came or went
    QTimer m_steady;                // the rest of the time
    QElapsedTimer m_since;
    QStringList m_tried;            // SDL started over with these there
    int m_missing = 0;
};