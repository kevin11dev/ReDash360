#pragma once

#include <QHash>
#include <QMap>
#include <QObject>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>

class BluetoothBus;

// Settings > Bluetooth: your Bluetooth headphones, speakers and controllers,
// through BlueZ (Linux's Bluetooth service) over D-Bus. Turning Bluetooth on
// and off, looking for devices nearby, pairing and connecting (nothing to type:
// it says yes for you, like a console does), disconnecting and forgetting.
// Every call runs in the background, so the dashboard never waits on it.
// Linux only; elsewhere it says so.
//
// When headphones or a speaker connect, from here or by turning them on, all
// sound moves to them, and back to where it was when they go.
class Bluetooth : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // There's a Bluetooth adapter and BlueZ is running
    Q_PROPERTY(bool available READ available NOTIFY changed)

    // Why not, or what's wrong ("" when all is well)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

    Q_PROPERTY(bool powered READ powered NOTIFY changed)

    // Looking for devices nearby right now
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)

    // Your paired devices first (connected ones first, then A-Z), then the
    // ones nearby while it's looking (the closest first):
    // [{address, name, kind, paired, connected, battery (-1: not known)}]
    // kind: "headset", "speaker", "controller", "keyboard", "mouse", "phone",
    // "computer" or "other"
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)

    // The device being paired or connected right now ("" when none)
    Q_PROPERTY(QString busy READ busy NOTIFY changed)

    // Bluetooth headphones or a speaker are connected (the dashboard's sounds
    // keep them awake, or they'd miss the start of every sound)
    Q_PROPERTY(bool audioConnected READ audioConnected NOTIFY changed)

public:
    // busAddress: "" for the system bus, another one for testing. pactl:
    // PipeWire and PulseAudio both answer it
    explicit Bluetooth(QObject *parent = nullptr, const QString &busAddress = {},
                       const QString &pactl = QStandardPaths::findExecutable("pactl"));

    bool available() const { return !m_adapter.isEmpty(); }
    QString problem() const { return m_problem; }
    bool powered() const { return m_powered; }
    bool scanning() const { return m_scanning; }
    QVariantList devices() const { return m_list; }
    QString busy() const;
    bool audioConnected() const;

    Q_INVOKABLE void setPowered(bool on);

    // Look for devices nearby, for 30 seconds (turns Bluetooth on first)
    Q_INVOKABLE void startScan();
    Q_INVOKABLE void stopScan();

    // Connect to one, pairing it first if it isn't paired yet
    Q_INVOKABLE void connectDevice(const QString &address);
    Q_INVOKABLE void disconnectDevice(const QString &address);

    // Unpair it: it has to be paired again to be used
    Q_INVOKABLE void forget(const QString &address);

    // A device's kind from the icon name BlueZ gives it ("audio-headset" -> "headset")
    static QString kindOf(const QString &icon);

    // A BlueZ error in words, for the card that says what went wrong
    static QString explain(const QString &error, const QString &message);

signals:
    void changed();
    void failed(const QString &name, const QString &why);
    void connected(const QString &name, const QString &kind);
    void disconnected(const QString &name, const QString &kind);
    void soundMoved(const QString &name);       // sound now plays through it

private:
    friend class BluetoothBus;
    using Interfaces = QMap<QString, QVariantMap>;
    using Done = std::function<void(bool ok, const QString &error, const QString &message)>;

    void load();
    void loaded(const QMap<QString, Interfaces> &objects);
    void clear();
    void publish();
    void call(const QString &path, const QString &interface, const QString &method,
              const QVariantList &arguments, const Done &done = {}, int timeoutMs = 25000);
    void setBlueZProperty(const QString &path, const QString &interface, const QString &name,
                          const QVariant &value, const Done &done = {});
    void connectPath(const QString &path);
    void fail(const QString &path, const QString &error, const QString &message);

    // What BlueZ says has changed
    void interfacesAdded(const QString &path, const Interfaces &interfaces);
    void interfacesRemoved(const QString &path, const QStringList &interfaces);
    void propertiesChanged(const QString &path, const QString &interface, const QVariantMap &changes);
    void deviceChanged(const QString &path, const QVariantMap &before);

    QString pathOf(const QString &address) const;
    QString nameOf(const QString &path) const;
    static bool isAudio(const QVariantMap &device);

    void soundToDevice(const QString &address, const QString &name, int triesLeft);
    void soundBack(const QString &address);
    QByteArray pactl(const QStringList &arguments) const;

    BluetoothBus *m_dbus = nullptr;
    QString m_pactl;
    QString m_adapter;                          // its D-Bus path ("/org/bluez/hci0"); "" = none
    bool m_powered = false;
    bool m_scanning = false;
    QString m_problem;
    QHash<QString, QVariantMap> m_devices;      // path -> its Device1 properties (+ "Battery")
    QVariantList m_list;
    QString m_busy;                             // path of the one being paired or connected
    QTimer m_scanTimer;

    // Sound moved to a device: back to this output when it goes
    QString m_soundAddress;
    QString m_soundBefore;
    int m_soundAttempt = 0;                     // a newer connection cancels an older one's tries
};