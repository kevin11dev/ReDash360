#include "bluetooth.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <algorithm>

#ifdef HAVE_QTDBUS
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#endif

namespace {

const QString BlueZ = QStringLiteral("org.bluez");
const QString AdapterInterface = QStringLiteral("org.bluez.Adapter1");
const QString DeviceInterface = QStringLiteral("org.bluez.Device1");
const QString BatteryInterface = QStringLiteral("org.bluez.Battery1");
const QString AgentPath = QStringLiteral("/org/redash360/bluetooth");

constexpr int ScanMs = 30000;                   // how long it looks for devices
constexpr int SoundTries = 15;                  // a headset's sound output shows up a moment after it connects

// Services a device plays sound with: A2DP (music), HFP and HSP (headsets)
const QStringList AudioServices = { "0000110b-", "0000111e-", "00001108-" };

}

#ifdef HAVE_QTDBUS

// Says yes to pairing for ReDash360, the way a console does: there's nothing
// to type and no code to compare ("NoInputNoOutput"). Only used for the
// pairing the dashboard starts itself; the desktop's own agent stays the
// PC's default for everything else.
class BluetoothAgent : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    using QObject::QObject;

public slots:
    void Release() {}
    QString RequestPinCode(const QDBusObjectPath &) { return QStringLiteral("0000"); }
    void DisplayPinCode(const QDBusObjectPath &, const QString &) {}
    uint RequestPasskey(const QDBusObjectPath &) { return 0; }
    void DisplayPasskey(const QDBusObjectPath &, uint, ushort) {}
    void RequestConfirmation(const QDBusObjectPath &, uint) {}
    void RequestAuthorization(const QDBusObjectPath &) {}
    void AuthorizeService(const QDBusObjectPath &, const QString &) {}
    void Cancel() {}
};

// The D-Bus side: the connection, BlueZ's signals, and the agent
class BluetoothBus : public QObject
{
    Q_OBJECT

public:
    BluetoothBus(Bluetooth *owner, const QString &address)
        : QObject(owner)
        , bus(address.isEmpty() ? QDBusConnection::systemBus()
                                : QDBusConnection::connectToBus(address, QStringLiteral("redash360-bluetooth")))
        , owner(owner)
    {
    }

    // Plain values for the rest: an object path as its text
    static QVariantMap plain(QVariantMap properties)
    {
        for (auto it = properties.begin(); it != properties.end(); ++it) {
            if (it.value().canConvert<QDBusObjectPath>() && it.value().userType() == qMetaTypeId<QDBusObjectPath>())
                it.value() = it.value().value<QDBusObjectPath>().path();
        }
        return properties;
    }

    static Bluetooth::Interfaces interfacesOf(const QVariant &value)
    {
        Bluetooth::Interfaces interfaces;
        value.value<QDBusArgument>() >> interfaces;
        for (auto it = interfaces.begin(); it != interfaces.end(); ++it)
            it.value() = plain(it.value());
        return interfaces;
    }

    void registerAgent()
    {
        if (!agent) {
            agent = new BluetoothAgent(this);
            if (!bus.registerObject(AgentPath, agent, QDBusConnection::ExportAllSlots))
                qWarning("Bluetooth: couldn't offer the pairing agent");
        }
        owner->call("/org/bluez", "org.bluez.AgentManager1", "RegisterAgent",
                    { QVariant::fromValue(QDBusObjectPath(AgentPath)), QStringLiteral("NoInputNoOutput") },
                    [](bool ok, const QString &error, const QString &message) {
                        if (!ok && !error.endsWith(".AlreadyExists"))
                            qWarning("Bluetooth: no pairing agent: %s", qPrintable(message));
                    });
    }

    QDBusConnection bus;
    Bluetooth *owner;
    BluetoothAgent *agent = nullptr;

public slots:
    void onInterfacesAdded(const QDBusMessage &message)
    {
        owner->interfacesAdded(message.arguments().value(0).value<QDBusObjectPath>().path(),
                               interfacesOf(message.arguments().value(1)));
    }

    void onInterfacesRemoved(const QDBusMessage &message)
    {
        owner->interfacesRemoved(message.arguments().value(0).value<QDBusObjectPath>().path(),
                                 qdbus_cast<QStringList>(message.arguments().value(1)));
    }

    void onPropertiesChanged(const QDBusMessage &message)
    {
        owner->propertiesChanged(message.path(), message.arguments().value(0).toString(),
                                 plain(qdbus_cast<QVariantMap>(message.arguments().value(1))));
    }
};

#else

class BluetoothBus : public QObject
{
};

#endif

Bluetooth::Bluetooth(QObject *parent, const QString &busAddress, const QString &pactl)
    : QObject(parent)
    , m_pactl(pactl)
{
    m_scanTimer.setSingleShot(true);
    m_scanTimer.setInterval(ScanMs);
    connect(&m_scanTimer, &QTimer::timeout, this, &Bluetooth::stopScan);

#ifdef HAVE_QTDBUS
    m_dbus = new BluetoothBus(this, busAddress);
    QDBusConnection &bus = m_dbus->bus;
    if (!bus.isConnected()) {
        m_problem = QStringLiteral("Bluetooth can't be reached: the system's message bus isn't answering.");
        return;
    }

    bus.connect(BlueZ, "/", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded",
                m_dbus, SLOT(onInterfacesAdded(QDBusMessage)));
    bus.connect(BlueZ, "/", "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved",
                m_dbus, SLOT(onInterfacesRemoved(QDBusMessage)));
    bus.connect(BlueZ, QString(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
                m_dbus, SLOT(onPropertiesChanged(QDBusMessage)));

    // BlueZ starting later, or again (after an update, say)
    auto *watcher = new QDBusServiceWatcher(BlueZ, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Bluetooth::load);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        clear();
        m_problem = QStringLiteral("Bluetooth isn't running on this PC.");
        publish();
    });

    load();
#else
    Q_UNUSED(busAddress)
    m_problem = QStringLiteral("Bluetooth settings are for Linux. Use Windows' own Bluetooth settings.");
#endif
}

QString Bluetooth::busy() const
{
    return m_devices.value(m_busy).value("Address").toString();
}

bool Bluetooth::audioConnected() const
{
    return std::any_of(m_devices.cbegin(), m_devices.cend(), [](const QVariantMap &device) {
        return device.value("Connected").toBool() && isAudio(device);
    });
}

// Everything BlueZ knows, in one go: the adapter and every device
void Bluetooth::load()
{
#ifdef HAVE_QTDBUS
    QDBusMessage message = QDBusMessage::createMethodCall(BlueZ, "/", "org.freedesktop.DBus.ObjectManager",
                                                          "GetManagedObjects");
    auto *watcher = new QDBusPendingCallWatcher(m_dbus->bus.asyncCall(message, 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            clear();
            m_problem = explain(reply.errorName(), reply.errorMessage());
            qInfo("Bluetooth: %s", qPrintable(reply.errorMessage()));
            publish();
            return;
        }
        QMap<QString, Interfaces> objects;
        const QDBusArgument list = reply.arguments().value(0).value<QDBusArgument>();
        list.beginMap();
        while (!list.atEnd()) {
            QDBusObjectPath path;
            Interfaces interfaces;
            list.beginMapEntry();
            list >> path >> interfaces;
            list.endMapEntry();
            for (auto it = interfaces.begin(); it != interfaces.end(); ++it)
                it.value() = BluetoothBus::plain(it.value());
            objects.insert(path.path(), interfaces);
        }
        list.endMap();
        loaded(objects);
    });
#endif
}

void Bluetooth::loaded(const QMap<QString, Interfaces> &objects)
{
    clear();
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        if (it.value().contains(AdapterInterface) && m_adapter.isEmpty()) {
            m_adapter = it.key();
            m_powered = it.value().value(AdapterInterface).value("Powered").toBool();
        }
    }
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        if (!it.value().contains(DeviceInterface))
            continue;
        QVariantMap device = it.value().value(DeviceInterface);
        if (device.value("Adapter").toString() != m_adapter)
            continue;                           // only the first adapter's (a laptop has one)
        if (it.value().contains(BatteryInterface))
            device.insert("Battery", it.value().value(BatteryInterface).value("Percentage"));
        m_devices.insert(it.key(), device);
    }
    m_problem = m_adapter.isEmpty() ? QStringLiteral("This PC has no Bluetooth.") : QString();
#ifdef HAVE_QTDBUS
    if (!m_adapter.isEmpty())
        m_dbus->registerAgent();
#endif
    publish();
}

void Bluetooth::clear()
{
    m_adapter.clear();
    m_devices.clear();
    m_powered = false;
    m_scanning = false;
    m_busy.clear();
    m_scanTimer.stop();
}

void Bluetooth::interfacesAdded(const QString &path, const Interfaces &interfaces)
{
    if (interfaces.contains(AdapterInterface) && m_adapter.isEmpty()) {
        load();                                 // a Bluetooth dongle plugged in: start over
        return;
    }
    if (interfaces.contains(DeviceInterface)) {
        const QVariantMap device = interfaces.value(DeviceInterface);
        if (device.value("Adapter").toString() != m_adapter)
            return;
        m_devices.insert(path, device);
    }
    if (interfaces.contains(BatteryInterface) && m_devices.contains(path))
        m_devices[path].insert("Battery", interfaces.value(BatteryInterface).value("Percentage"));
    publish();
}

void Bluetooth::interfacesRemoved(const QString &path, const QStringList &interfaces)
{
    if (path == m_adapter && interfaces.contains(AdapterInterface)) {
        clear();
        m_problem = QStringLiteral("This PC has no Bluetooth.");
    } else if (interfaces.contains(DeviceInterface) && m_devices.contains(path)) {
        const QVariantMap before = m_devices.take(path);
        if (before.value("Connected").toBool())
            soundBack(before.value("Address").toString());
        if (m_busy == path)
            m_busy.clear();
    } else if (interfaces.contains(BatteryInterface) && m_devices.contains(path)) {
        m_devices[path].remove("Battery");
    }
    publish();
}

void Bluetooth::propertiesChanged(const QString &path, const QString &interface, const QVariantMap &changes)
{
    if (interface == AdapterInterface && path == m_adapter) {
        if (changes.contains("Powered"))
            m_powered = changes.value("Powered").toBool();
        if (changes.contains("Discovering") && !changes.value("Discovering").toBool() && m_scanning) {
            m_scanning = false;                 // stopped by something else
            m_scanTimer.stop();
        }
        if (!m_powered) {
            m_scanning = false;
            m_scanTimer.stop();
        }
        publish();
    } else if (interface == DeviceInterface && m_devices.contains(path)) {
        const QVariantMap before = m_devices.value(path);
        for (auto it = changes.cbegin(); it != changes.cend(); ++it)
            m_devices[path].insert(it.key(), it.value());
        deviceChanged(path, before);
        publish();
    } else if (interface == BatteryInterface && m_devices.contains(path) && changes.contains("Percentage")) {
        m_devices[path].insert("Battery", changes.value("Percentage"));
        publish();
    }
}

// Connected or disconnected: say so, and move the sound
void Bluetooth::deviceChanged(const QString &path, const QVariantMap &before)
{
    const QVariantMap device = m_devices.value(path);
    const bool was = before.value("Connected").toBool();
    const bool now = device.value("Connected").toBool();
    if (was == now)
        return;
    const QString name = nameOf(path);
    const QString kind = kindOf(device.value("Icon").toString());
    const QString address = device.value("Address").toString();
    if (now) {
        qInfo("Bluetooth: %s connected", qPrintable(name));
        if (m_busy == path)
            m_busy.clear();
        emit connected(name, kind);
        if (isAudio(device)) {
            ++m_soundAttempt;
            if (m_soundAddress.isEmpty())       // where sound plays now, to go back to after
                m_soundBefore = QJsonDocument::fromJson(pactl({ "-f", "json", "info" })).object()
                                    .value("default_sink_name").toString();
            soundToDevice(address, name, SoundTries);
        }
    } else {
        qInfo("Bluetooth: %s disconnected", qPrintable(name));
        emit disconnected(name, kind);
        soundBack(address);
    }
}

void Bluetooth::publish()
{
    QList<QVariantMap> paired, nearby;
    for (auto it = m_devices.cbegin(); it != m_devices.cend(); ++it) {
        const QVariantMap &device = it.value();
        const bool isPaired = device.value("Paired").toBool();
        // Nearby ones while it looks (and the one it's pairing), with a name:
        // a bare address means nothing to you
        if (!isPaired && !((m_scanning || it.key() == m_busy) && device.contains("Name")))
            continue;
        const QVariantMap item = {
            { "address", device.value("Address").toString() },
            { "name", nameOf(it.key()) },
            { "kind", kindOf(device.value("Icon").toString()) },
            { "paired", isPaired },
            { "connected", device.value("Connected").toBool() },
            { "battery", device.contains("Battery") ? device.value("Battery").toInt() : -1 },
            { "strength", device.contains("RSSI") ? device.value("RSSI").toInt() : -999 },
            };
        (isPaired ? paired : nearby) << item;
    }
    std::sort(paired.begin(), paired.end(), [](const QVariantMap &a, const QVariantMap &b) {
        if (a.value("connected").toBool() != b.value("connected").toBool())
            return a.value("connected").toBool();
        return a.value("name").toString().compare(b.value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    std::sort(nearby.begin(), nearby.end(), [](const QVariantMap &a, const QVariantMap &b) {
        if (a.value("strength").toInt() != b.value("strength").toInt())
            return a.value("strength").toInt() > b.value("strength").toInt();
        return a.value("name").toString().compare(b.value("name").toString(), Qt::CaseInsensitive) < 0;
    });
    m_list.clear();
    for (const QVariantMap &item : std::as_const(paired))
        m_list << item;
    for (const QVariantMap &item : std::as_const(nearby))
        m_list << item;
    emit changed();
}

void Bluetooth::call(const QString &path, const QString &interface, const QString &method,
                     const QVariantList &arguments, const Done &done, int timeoutMs)
{
#ifdef HAVE_QTDBUS
    QDBusMessage message = QDBusMessage::createMethodCall(BlueZ, path, interface, method);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(m_dbus->bus.asyncCall(message, timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, done] {
        watcher->deleteLater();
        const QDBusMessage reply = watcher->reply();
        if (done)
            done(reply.type() != QDBusMessage::ErrorMessage, reply.errorName(), reply.errorMessage());
    });
#else
    Q_UNUSED(path) Q_UNUSED(interface) Q_UNUSED(method) Q_UNUSED(arguments) Q_UNUSED(timeoutMs)
    if (done)
        done(false, QString(), m_problem);
#endif
}

void Bluetooth::setBlueZProperty(const QString &path, const QString &interface, const QString &name,
                                 const QVariant &value, const Done &done)
{
#ifdef HAVE_QTDBUS
    call(path, "org.freedesktop.DBus.Properties", "Set",
         { interface, name, QVariant::fromValue(QDBusVariant(value)) }, done);
#else
    Q_UNUSED(path) Q_UNUSED(interface) Q_UNUSED(name) Q_UNUSED(value)
    if (done)
        done(false, QString(), m_problem);
#endif
}

void Bluetooth::setPowered(bool on)
{
    if (m_adapter.isEmpty())
        return;
    setBlueZProperty(m_adapter, AdapterInterface, "Powered", on,
                     [this](bool ok, const QString &error, const QString &message) {
                         if (!ok)
                             emit failed(QStringLiteral("Bluetooth"), explain(error, message));
                     });
}

void Bluetooth::startScan()
{
    if (m_adapter.isEmpty())
        return;
    const auto stopped = [this](const QString &error, const QString &message) {
        m_scanning = false;
        m_scanTimer.stop();
        publish();
        emit failed(QStringLiteral("Bluetooth"), explain(error, message));
    };
    const auto start = [this, stopped] {
        call(m_adapter, AdapterInterface, "StartDiscovery", {},
             [stopped](bool ok, const QString &error, const QString &message) {
                 if (!ok && !error.endsWith(".InProgress"))
                     stopped(error, message);
             });
    };
    m_scanning = true;
    m_scanTimer.start();
    publish();
    if (m_powered) {
        start();
        return;
    }
    setBlueZProperty(m_adapter, AdapterInterface, "Powered", true,
                     [start, stopped](bool ok, const QString &error, const QString &message) {
                         if (ok)
                             start();
                         else
                             stopped(error, message);
                     });
}

void Bluetooth::stopScan()
{
    m_scanTimer.stop();
    if (!m_scanning)
        return;
    m_scanning = false;
    if (!m_adapter.isEmpty())
        call(m_adapter, AdapterInterface, "StopDiscovery", {});
    publish();
}

void Bluetooth::connectDevice(const QString &address)
{
    const QString path = pathOf(address);
    if (path.isEmpty() || !m_busy.isEmpty())
        return;
    m_busy = path;
    // Looking for devices gets in the way of pairing: stop, but keep this one in the list
    m_scanTimer.stop();
    if (m_scanning) {
        m_scanning = false;
        call(m_adapter, AdapterInterface, "StopDiscovery", {});
    }
    publish();

    if (m_devices.value(path).value("Paired").toBool()) {
        connectPath(path);
        return;
    }
    qInfo("Bluetooth: pairing %s", qPrintable(nameOf(path)));
    call(path, DeviceInterface, "Pair", {}, [this, path](bool ok, const QString &error, const QString &message) {
        if (!ok && !error.endsWith(".AlreadyExists")) {
            fail(path, error, message);
            return;
        }
        // Trusted: it can connect by itself from now on (a headset turned on, a controller woken)
        setBlueZProperty(path, DeviceInterface, "Trusted", true);
        connectPath(path);
    }, 60000);
}

void Bluetooth::connectPath(const QString &path)
{
    call(path, DeviceInterface, "Connect", {}, [this, path](bool ok, const QString &error, const QString &message) {
        if (!ok && !error.endsWith(".AlreadyConnected")) {
            fail(path, error, message);
            return;
        }
        if (m_busy == path) {
            m_busy.clear();
            publish();
        }
    }, 30000);
}

void Bluetooth::fail(const QString &path, const QString &error, const QString &message)
{
    qWarning("Bluetooth: %s: %s %s", qPrintable(nameOf(path)), qPrintable(error), qPrintable(message));
    if (m_busy == path)
        m_busy.clear();
    publish();
    emit failed(nameOf(path), explain(error, message));
}

void Bluetooth::disconnectDevice(const QString &address)
{
    const QString path = pathOf(address);
    if (!path.isEmpty())
        call(path, DeviceInterface, "Disconnect", {}, [this, path](bool ok, const QString &error, const QString &message) {
            if (!ok)
                fail(path, error, message);
        });
}

void Bluetooth::forget(const QString &address)
{
    const QString path = pathOf(address);
    if (path.isEmpty())
        return;
#ifdef HAVE_QTDBUS
    call(m_adapter, AdapterInterface, "RemoveDevice", { QVariant::fromValue(QDBusObjectPath(path)) },
         [this, path](bool ok, const QString &error, const QString &message) {
             if (!ok)
                 fail(path, error, message);
         });
#endif
}

QString Bluetooth::pathOf(const QString &address) const
{
    for (auto it = m_devices.cbegin(); it != m_devices.cend(); ++it) {
        if (it.value().value("Address").toString().compare(address, Qt::CaseInsensitive) == 0)
            return it.key();
    }
    return {};
}

// Its name: the one you gave it, else its own, else its address
QString Bluetooth::nameOf(const QString &path) const
{
    const QVariantMap device = m_devices.value(path);
    for (const char *key : { "Alias", "Name", "Address" }) {
        const QString name = device.value(key).toString();
        if (!name.isEmpty())
            return name;
    }
    return QStringLiteral("Bluetooth device");
}

bool Bluetooth::isAudio(const QVariantMap &device)
{
    const QString kind = kindOf(device.value("Icon").toString());
    if (kind == "headset" || kind == "speaker")
        return true;
    const QStringList services = device.value("UUIDs").toStringList();
    return std::any_of(services.cbegin(), services.cend(), [](const QString &uuid) {
        return std::any_of(AudioServices.cbegin(), AudioServices.cend(),
                           [&uuid](const QString &audio) { return uuid.startsWith(audio, Qt::CaseInsensitive); });
    });
}

QString Bluetooth::kindOf(const QString &icon)
{
    if (icon == "audio-headset" || icon == "audio-headphones")
        return QStringLiteral("headset");
    if (icon == "audio-card" || icon == "audio-speakers")
        return QStringLiteral("speaker");
    if (icon == "input-gaming")
        return QStringLiteral("controller");
    if (icon == "input-keyboard")
        return QStringLiteral("keyboard");
    if (icon == "input-mouse" || icon == "input-tablet")
        return QStringLiteral("mouse");
    if (icon == "phone")
        return QStringLiteral("phone");
    if (icon == "computer")
        return QStringLiteral("computer");
    return QStringLiteral("other");
}

QString Bluetooth::explain(const QString &error, const QString &message)
{
    const QString both = error + " " + message;
    if (both.contains("rfkill", Qt::CaseInsensitive) || error.endsWith(".Blocked"))
        return QStringLiteral("Bluetooth is switched off on this PC, by airplane mode or a Bluetooth key or switch.");
    if (error.contains(".Authentication"))
        return QStringLiteral("It didn't accept the pairing. Put it in pairing mode again, then try once more.");
    if (message.contains("profile-unavailable"))
        return QStringLiteral("This PC can't play sound through it yet: PipeWire's Bluetooth support "
                              "(pipewire-pulse and wireplumber) has to be installed.");
    if (error.endsWith(".NoReply") || error.endsWith(".Timeout") || error.endsWith(".ConnectionAttemptFailed")
        || message.contains("page-timeout") || message.contains("Host is down")
        || message.contains("connection-abort") || message.contains("Page Timeout"))
        return QStringLiteral("It didn't answer. Make sure it's turned on, close by and in pairing mode, then try again.");
    if (error.endsWith(".InProgress"))
        return QStringLiteral("It's still connecting. Give it a moment.");
    if (error.endsWith(".NotReady"))
        return QStringLiteral("Bluetooth isn't ready yet. Try again in a moment.");
    if (error.endsWith(".ServiceUnknown") || error.endsWith(".NameHasNoOwner"))
        return QStringLiteral("Bluetooth isn't running on this PC. To start it: sudo systemctl enable --now bluetooth");
    if (error.endsWith(".AccessDenied"))
        return QStringLiteral("This account isn't allowed to use Bluetooth.");
    if (message.isEmpty())
        return QStringLiteral("Something went wrong.");
    return QStringLiteral("Something went wrong (%1).").arg(message);
}

// ---- Sound -------------------------------------------------------------------

// Sound to its output, once it shows up (a moment after it connects)
void Bluetooth::soundToDevice(const QString &address, const QString &name, int triesLeft)
{
    if (m_pactl.isEmpty())
        return;
    const QString underscored = QString(address).replace(':', '_');
    QString sink;
    const QJsonArray sinks = QJsonDocument::fromJson(pactl({ "-f", "json", "list", "sinks" })).array();
    for (const QJsonValue &value : sinks) {
        const QJsonObject output = value.toObject();
        const QString outputAddress = output.value("properties").toObject().value("api.bluez5.address").toString();
        if (outputAddress.compare(address, Qt::CaseInsensitive) == 0
            || output.value("name").toString().contains(underscored, Qt::CaseInsensitive)) {
            sink = output.value("name").toString();
            break;
        }
    }
    if (sink.isEmpty()) {
        if (triesLeft > 0) {
            const int attempt = m_soundAttempt;
            QTimer::singleShot(1000, this, [this, attempt, address, name, triesLeft] {
                if (attempt == m_soundAttempt)
                    soundToDevice(address, name, triesLeft - 1);
            });
        } else {
            qInfo("Bluetooth: %s has no sound output, so sound stays where it is", qPrintable(name));
        }
        return;
    }
    m_soundAddress = address;
    qInfo("Bluetooth: sound to %s (%s)", qPrintable(name), qPrintable(sink));
    pactl({ "set-default-sink", sink });
    emit soundMoved(name);
}

// It's gone: sound back where it played before
void Bluetooth::soundBack(const QString &address)
{
    if (m_soundAddress.isEmpty() || m_soundAddress.compare(address, Qt::CaseInsensitive) != 0) {
        ++m_soundAttempt;                       // stops its tries, if it hadn't got there yet
        return;
    }
    ++m_soundAttempt;
    const QString before = m_soundBefore;
    m_soundAddress.clear();
    m_soundBefore.clear();
    if (before.isEmpty())
        return;
    const QJsonArray sinks = QJsonDocument::fromJson(pactl({ "-f", "json", "list", "sinks" })).array();
    const bool there = std::any_of(sinks.cbegin(), sinks.cend(), [&before](const QJsonValue &value) {
        return value.toObject().value("name").toString() == before;
    });
    if (!there)
        return;                                 // gone too (the TV unplugged): the system picks
    qInfo("Bluetooth: sound back to %s", qPrintable(before));
    pactl({ "set-default-sink", before });
}

QByteArray Bluetooth::pactl(const QStringList &arguments) const
{
    if (m_pactl.isEmpty())
        return {};
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LC_ALL", "C");
    process.setProcessEnvironment(environment);
    process.start(m_pactl, arguments);
    if (!process.waitForFinished(1500)) {
        process.kill();                         // the sound server isn't answering
        process.waitForFinished(200);
        return {};
    }
    if (process.exitCode() != 0)
        return {};
    return process.readAllStandardOutput();
}

#ifdef HAVE_QTDBUS
#include "bluetooth.moc"
#endif