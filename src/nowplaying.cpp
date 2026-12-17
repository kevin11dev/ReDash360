#include "nowplaying.h"

#ifdef HAVE_QTDBUS
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#endif

namespace {
const QString Prefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString Path = QStringLiteral("/org/mpris/MediaPlayer2");
const QString PlayerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString RootInterface = QStringLiteral("org.mpris.MediaPlayer2");
const QString PropertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");

#ifdef HAVE_QTDBUS
// A dictionary inside a D-Bus reply comes as a QDBusArgument still to be read
QVariantMap toMap(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>())
        return qdbus_cast<QVariantMap>(value.value<QDBusArgument>());
    return value.toMap();
}

QVariant unwrap(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        return value.value<QDBusVariant>().variant();
    return value;
}

// Call something on the session bus without waiting, and hand the reply to done
template <typename Done>
void ask(QObject *context, const QDBusMessage &message, Done done)
{
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [watcher, done] {
        watcher->deleteLater();
        if (!watcher->isError())
            done(watcher->reply());
    });
}
#endif
}

NowPlaying::NowPlaying(QObject *parent)
    : QObject(parent)
{
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, &NowPlaying::positionChanged);

#ifdef HAVE_QTDBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;

    // Players coming and going
    bus.connect("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged",
                this, SLOT(nameOwnerChanged(QString,QString,QString)));

    // Any player saying what changed (they all live at the same path)
    bus.connect(QString(), Path, PropertiesInterface, "PropertiesChanged",
                this, SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    bus.connect(QString(), Path, PlayerInterface, "Seeked", this, SLOT(seeked(qlonglong,QDBusMessage)));

    // The players already running
    ask(this, QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                             "org.freedesktop.DBus", "ListNames"),
        [this](const QDBusMessage &reply) {
            const QStringList names = reply.arguments().value(0).toStringList();
            for (const QString &name : names) {
                if (name.startsWith(Prefix))
                    addPlayer(name);
            }
        });
#endif
}

void NowPlaying::nameOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner)
{
    if (!name.startsWith(Prefix))
        return;
    if (newOwner.isEmpty()) {
        m_players.remove(name);
        pickCurrent();
    } else if (oldOwner.isEmpty() || !m_players.contains(name)) {
        addPlayer(name);
    } else {
        m_players[name].owner = newOwner;
    }
}

// A new player: what it's called, who it is on the bus, and what it's playing
void NowPlaying::addPlayer(const QString &name)
{
#ifdef HAVE_QTDBUS
    m_players.insert(name, Player{});

    QDBusMessage owner = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                        "org.freedesktop.DBus", "GetNameOwner");
    owner << name;
    ask(this, owner, [this, name](const QDBusMessage &reply) {
        if (m_players.contains(name))
            m_players[name].owner = reply.arguments().value(0).toString();
    });

    QDBusMessage identity = QDBusMessage::createMethodCall(name, Path, PropertiesInterface, "Get");
    identity << RootInterface << QStringLiteral("Identity");
    ask(this, identity, [this, name](const QDBusMessage &reply) {
        if (!m_players.contains(name))
            return;
        m_players[name].identity = unwrap(reply.arguments().value(0)).toString();
        if (name == m_current)
            emit changed();
    });

    QDBusMessage all = QDBusMessage::createMethodCall(name, Path, PropertiesInterface, "GetAll");
    all << PlayerInterface;
    ask(this, all, [this, name](const QDBusMessage &reply) {
        if (m_players.contains(name))
            readPlayer(name, toMap(reply.arguments().value(0)));
    });
#else
    Q_UNUSED(name)
#endif
}

void NowPlaying::readPlayer(const QString &name, const QVariantMap &properties)
{
    Player &player = m_players[name];
    bool positionMoved = false;

    if (properties.contains("PlaybackStatus")) {
        const QString status = unwrap(properties.value("PlaybackStatus")).toString();
        if (status == "Playing" && player.status != "Playing")
            player.lastActive = ++m_counter;    // the one you just pressed play on
        if (status != player.status)
            positionMoved = true;
        player.status = status;
    }

    if (properties.contains("Metadata")) {
        const QVariantMap metadata = toMap(unwrap(properties.value("Metadata")));
        const QString title = metadata.value("xesam:title").toString();
        const QVariant artist = metadata.value("xesam:artist");
        if (title != player.title) {
            player.position = 0;                // a new song starts at the start
            player.since.restart();
            positionMoved = true;
        }
        player.title = title;
        player.artist = artist.userType() == QMetaType::QStringList ? artist.toStringList().join(", ")
                                                                    : artist.toString();
        player.album = metadata.value("xesam:album").toString();
        player.art = metadata.value("mpris:artUrl").toString();
        player.length = metadata.value("mpris:length").toLongLong() / 1000;
        if (player.lastActive == 0 && !title.isEmpty())
            player.lastActive = ++m_counter;
    }

    if (properties.contains("Position")) {
        player.position = unwrap(properties.value("Position")).toLongLong() / 1000;
        player.since.restart();
    }
    if (properties.contains("Rate"))
        player.rate = unwrap(properties.value("Rate")).toDouble();
    if (properties.contains("Shuffle"))
        player.shuffle = unwrap(properties.value("Shuffle")).toBool();
    if (properties.contains("Volume"))
        player.volume = unwrap(properties.value("Volume")).toDouble();

    // Players don't say how far in they are as it moves, only where it was
    // when asked: ask again after a pause, a play or a new song
    if (positionMoved && !properties.contains("Position"))
        readPosition(name);

    pickCurrent();
    emit changed();
    emit positionChanged();
}

void NowPlaying::readPosition(const QString &name)
{
#ifdef HAVE_QTDBUS
    QDBusMessage position = QDBusMessage::createMethodCall(name, Path, PropertiesInterface, "Get");
    position << PlayerInterface << QStringLiteral("Position");
    ask(this, position, [this, name](const QDBusMessage &reply) {
        if (!m_players.contains(name))
            return;
        Player &player = m_players[name];
        player.position = unwrap(reply.arguments().value(0)).toLongLong() / 1000;
        player.since.restart();
        if (name == m_current)
            emit positionChanged();
    });
#else
    Q_UNUSED(name)
#endif
}

// Which player a signal came from: signals carry its connection (":1.42"), not its name
QString NowPlaying::nameOf(const QString &owner) const
{
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
        if (it.value().owner == owner)
            return it.key();
    }
    return {};
}

void NowPlaying::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                   const QStringList &invalidated, const QDBusMessage &message)
{
#ifdef HAVE_QTDBUS
    const QString name = nameOf(message.service());
    if (name.isEmpty() || interface != PlayerInterface)
        return;
    readPlayer(name, changed);
    if (!invalidated.isEmpty()) {               // changed, but it didn't say to what: ask
        QDBusMessage all = QDBusMessage::createMethodCall(name, Path, PropertiesInterface, "GetAll");
        all << PlayerInterface;
        ask(this, all, [this, name](const QDBusMessage &reply) {
            if (m_players.contains(name))
                readPlayer(name, toMap(reply.arguments().value(0)));
        });
    }
#else
    Q_UNUSED(interface) Q_UNUSED(changed) Q_UNUSED(invalidated) Q_UNUSED(message)
#endif
}

// You skipped ahead or back in the player itself
void NowPlaying::seeked(qlonglong position, const QDBusMessage &message)
{
#ifdef HAVE_QTDBUS
    const QString name = nameOf(message.service());
    if (name.isEmpty())
        return;
    m_players[name].position = position / 1000;
    m_players[name].since.restart();
    if (name == m_current)
        emit positionChanged();
#else
    Q_UNUSED(position) Q_UNUSED(message)
#endif
}

// The one shown: the one playing that you started last, or else the last one
// that played (paused now), or else one that has a song loaded
void NowPlaying::pickCurrent()
{
    QString best;
    auto rank = [](const Player &player) {
        if (player.status == "Playing")
            return 3;
        if (player.status == "Paused")
            return 2;
        return player.title.isEmpty() ? 0 : 1;
    };
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
        if (rank(it.value()) == 0)
            continue;
        if (best.isEmpty()) {
            best = it.key();
            continue;
        }
        const Player &now = it.value(), &before = *m_players.constFind(best);
        if (rank(now) > rank(before) || (rank(now) == rank(before) && now.lastActive > before.lastActive))
            best = it.key();
    }
    if (best != m_current) {
        m_current = best;
        emit changed();
        emit positionChanged();
    }
    if (m_watching && playing())
        m_tick.start();
    else
        m_tick.stop();
}

const NowPlaying::Player *NowPlaying::currentPlayer() const
{
    auto it = m_players.constFind(m_current);
    return it == m_players.cend() ? nullptr : &it.value();
}

bool NowPlaying::available() const
{
    const Player *player = currentPlayer();
    return player && (player->status == "Playing" || player->status == "Paused");
}

bool NowPlaying::playing() const
{
    const Player *player = currentPlayer();
    return player && player->status == "Playing";
}

QString NowPlaying::title() const
{
    const Player *player = currentPlayer();
    return player ? player->title : QString();
}

QString NowPlaying::artist() const
{
    const Player *player = currentPlayer();
    return player ? player->artist : QString();
}

QString NowPlaying::album() const
{
    const Player *player = currentPlayer();
    return player ? player->album : QString();
}

QString NowPlaying::art() const
{
    const Player *player = currentPlayer();
    return player ? player->art : QString();
}

QString NowPlaying::player() const
{
    const Player *player = currentPlayer();
    if (!player)
        return {};
    if (!player->identity.isEmpty())
        return player->identity;
    QString name = m_current.mid(Prefix.size()).section('.', 0, 0);     // "firefox.instance_1_23" -> "firefox"
    if (!name.isEmpty())
        name[0] = name[0].toUpper();
    return name;
}

qint64 NowPlaying::length() const
{
    const Player *player = currentPlayer();
    return player ? player->length : 0;
}

qint64 NowPlaying::position() const
{
    const Player *player = currentPlayer();
    if (!player)
        return 0;
    qint64 position = player->position;
    if (player->status == "Playing" && player->since.isValid())
        position += qint64(player->since.elapsed() * player->rate);
    if (player->length > 0)
        position = qMin(position, player->length);
    return qMax<qint64>(0, position);
}

bool NowPlaying::shuffle() const
{
    const Player *player = currentPlayer();
    return player && player->shuffle;
}

void NowPlaying::setWatching(bool watching)
{
    if (watching == m_watching)
        return;
    m_watching = watching;
    emit watchingChanged();
    if (watching && !m_current.isEmpty())
        readPosition(m_current);                // it may have drifted while nobody looked
    pickCurrent();
}

void NowPlaying::call(const QString &method)
{
#ifdef HAVE_QTDBUS
    if (m_current.isEmpty())
        return;
    QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(m_current, Path, PlayerInterface, method),
                                       QDBus::NoBlock);
#else
    Q_UNUSED(method)
#endif
}

void NowPlaying::setPlayerProperty(const QString &property, const QVariant &value)
{
#ifdef HAVE_QTDBUS
    if (m_current.isEmpty())
        return;
    QDBusMessage set = QDBusMessage::createMethodCall(m_current, Path, PropertiesInterface, "Set");
    set << PlayerInterface << property << QVariant::fromValue(QDBusVariant(value));
    QDBusConnection::sessionBus().call(set, QDBus::NoBlock);
#else
    Q_UNUSED(property) Q_UNUSED(value)
#endif
}

void NowPlaying::playPause() { call("PlayPause"); }
void NowPlaying::previous() { call("Previous"); }
void NowPlaying::stop() { call("Stop"); }
void NowPlaying::next() { call("Next"); }

void NowPlaying::toggleShuffle()
{
    setPlayerProperty("Shuffle", !shuffle());
}

void NowPlaying::volumeUp()
{
    const Player *player = currentPlayer();
    if (player)
        setPlayerProperty("Volume", qMin(1.0, player->volume + 0.1));
}