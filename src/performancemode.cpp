#include "performancemode.h"

#include "appwindows.h"
#include "launcher.h"

#include <iterator>

#ifdef HAVE_QTDBUS
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#endif

namespace {

constexpr int CheckMs = 3000;       // look for a running game every 3 seconds
constexpr int GoneMs = 10000;       // gone this long, the game has closed (not just its launcher handing over to it)
constexpr int ChargerMs = 3000;     // after the charger goes in, Plasma sets its own profile first

// power-profiles-daemon's name on the system bus, and its older one
struct Service
{
    const char *name;
    const char *path;
};
const Service services[] = {
    { "org.freedesktop.UPower.PowerProfiles", "/org/freedesktop/UPower/PowerProfiles" },
    { "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles" },
    };

} // namespace

PerformanceMode::PerformanceMode(QObject *parent)
    : QObject(parent)
{
    m_timer.setInterval(CheckMs);
    connect(&m_timer, &QTimer::timeout, this, &PerformanceMode::check);

#ifdef HAVE_QTDBUS
    QDBusConnection::systemBus().connect("org.freedesktop.UPower", "/org/freedesktop/UPower",
                                         "org.freedesktop.DBus.Properties", "PropertiesChanged", this,
                                         SLOT(powerChanged(QString, QVariantMap, QStringList)));
#endif
    findService(0);
}

PerformanceMode::~PerformanceMode()
{
    release();
}

void PerformanceMode::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    emit enabledChanged();

    if (enabled) {
        m_timer.start();
        check();
    } else {
        m_timer.stop();
        m_playing = false;
        release();
    }
}

void PerformanceMode::findService(int index)
{
#ifdef HAVE_QTDBUS
    if (m_finding)
        return;
    if (index >= int(std::size(services))) {
        qInfo("Performance mode: power-profiles-daemon isn't running, so the power profile stays as it is");
        return;
    }
    m_finding = true;

    // Its Profiles: [{"Profile": "performance", "Driver": ...}, ...]
    QDBusMessage call = QDBusMessage::createMethodCall(services[index].name, services[index].path,
                                                       "org.freedesktop.DBus.Properties", "Get");
    call << QString(services[index].name) << QString("Profiles");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, index](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        m_finding = false;
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isError()) {
            findService(index + 1);
            return;
        }

        bool performance = false;
        const QDBusArgument profiles = reply.value().variant().value<QDBusArgument>();
        profiles.beginArray();
        while (!profiles.atEnd()) {
            QVariantMap profile;
            profiles >> profile;
            if (profile.value("Profile").toString() == "performance")
                performance = true;
        }
        profiles.endArray();

        m_service = index;
        QDBusConnection::systemBus().connect(services[index].name, services[index].path, services[index].name,
                                             "ProfileReleased", this, SLOT(profileReleased(uint)));
        if (!performance)
            qInfo("Performance mode: this PC has no Performance power profile");
        if (performance != m_available) {
            m_available = performance;
            emit availableChanged();
        }
        if (m_playing)
            hold();
    });
#else
    Q_UNUSED(index)
#endif
}

void PerformanceMode::check()
{
    if (!m_enabled)
        return;

    // A game: one running anywhere that Steam or Proton runs, or the one in
    // front, started by a launcher (Heroic, Lutris... native Linux games too)
    if (Launcher::gameRunning() || Launcher::isGameProcess(AppWindows::frontApp())) {
        m_lastSeen.restart();
        if (!m_playing) {
            m_playing = true;
            m_letGo = false;
            m_failed = false;
            if (!m_available && m_service < 0)
                findService(0);         // maybe it wasn't running yet when the dashboard started
        }
        hold();
    } else if (m_playing && m_lastSeen.elapsed() >= GoneMs) {
        m_playing = false;
        release();
    }
}

void PerformanceMode::hold()
{
#ifdef HAVE_QTDBUS
    if (!m_available || m_cookie || m_asking || m_letGo || m_failed)
        return;
    m_asking = true;

    QDBusMessage call = QDBusMessage::createMethodCall(services[m_service].name, services[m_service].path,
                                                       services[m_service].name, "HoldProfile");
    call << QString("performance") << QString("Playing a game") << QString("ReDash360");
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        m_asking = false;
        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isError()) {
            qWarning("Performance mode: couldn't switch to the Performance power profile: %s",
                     qPrintable(reply.error().message()));
            m_failed = true;            // not again until the next game
            return;
        }
        m_cookie = reply.value();
        if (!m_playing || !m_enabled) { // the game closed (or this was turned off) while it asked
            release();
            return;
        }
        qInfo("Performance mode: on, while the game runs");
    });
#endif
}

void PerformanceMode::release()
{
#ifdef HAVE_QTDBUS
    if (!m_cookie)
        return;
    QDBusMessage call = QDBusMessage::createMethodCall(services[m_service].name, services[m_service].path,
                                                       services[m_service].name, "ReleaseProfile");
    call << m_cookie;
    QDBusConnection::systemBus().send(call);    // nothing to wait for
    m_cookie = 0;
    qInfo("Performance mode: off, back to the power profile you had");
#endif
}

void PerformanceMode::profileReleased(uint cookie)
{
    if (!m_cookie || cookie != m_cookie)
        return;                         // someone else's, or ours that we let go of
    m_cookie = 0;
    if (m_playing) {
        m_letGo = true;
        qInfo("Performance mode: the power profile was changed while playing, so it stays as it is "
              "until the next game (or the charger goes in)");
    }
}

void PerformanceMode::powerChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated)
{
    Q_UNUSED(invalidated)
    if (interface != "org.freedesktop.UPower" || !changed.contains("OnBattery") || changed.value("OnBattery").toBool())
        return;
    // The charger went in: Plasma switches to its profile for that, then
    // Performance again if a game's still running
    QTimer::singleShot(ChargerMs, this, [this]() {
        if (m_playing && m_enabled) {
            m_letGo = false;
            hold();
        }
    });
}