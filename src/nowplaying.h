#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#ifdef HAVE_QTDBUS
#include <QDBusMessage>
#else
class QDBusMessage;
#endif

// What's playing on the PC (Spotify, a browser, a music player, ...), for the
// Guide's Media blade, and its playback buttons. Every player that can be
// controlled from outside says so over D-Bus (MPRIS, what playerctl uses);
// this follows the one you played something on last. Linux only; elsewhere
// nothing is ever playing.
class NowPlaying : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Something is playing or paused
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)

    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString artist READ artist NOTIFY changed)
    Q_PROPERTY(QString album READ album NOTIFY changed)
    Q_PROPERTY(QString art READ art NOTIFY changed)             // the cover's address, "" when none
    Q_PROPERTY(QString player READ player NOTIFY changed)       // "Spotify"

    // How long it is and how far in, in milliseconds (length 0: not known)
    Q_PROPERTY(qint64 length READ length NOTIFY changed)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)

    Q_PROPERTY(bool shuffle READ shuffle NOTIFY changed)

    // While true (the Guide is open), position moves along every half second
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

public:
    explicit NowPlaying(QObject *parent = nullptr);

    bool available() const;
    bool playing() const;
    QString title() const;
    QString artist() const;
    QString album() const;
    QString art() const;
    QString player() const;
    qint64 length() const;
    qint64 position() const;
    bool shuffle() const;
    bool watching() const { return m_watching; }
    void setWatching(bool watching);

    Q_INVOKABLE void playPause();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    Q_INVOKABLE void toggleShuffle();
    Q_INVOKABLE void volumeUp();

signals:
    void changed();
    void positionChanged();
    void watchingChanged();

private slots:
    void nameOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);
    void seeked(qlonglong position, const QDBusMessage &message);

private:
    struct Player {
        QString owner;                  // its connection on the bus (":1.42")
        QString identity;               // "Spotify"
        QString status;                 // "Playing", "Paused" or "Stopped"
        QString title, artist, album, art;
        qint64 length = 0;              // milliseconds
        qint64 position = 0;            // milliseconds, when it was last told...
        QElapsedTimer since;            // ...this long ago
        double rate = 1;
        bool shuffle = false;
        double volume = 1;
        qint64 lastActive = 0;          // when it last started playing (or turned up)
    };

    void addPlayer(const QString &name);
    void readPlayer(const QString &name, const QVariantMap &properties);
    void readPosition(const QString &name);
    QString nameOf(const QString &owner) const;
    void call(const QString &method);
    void setPlayerProperty(const QString &property, const QVariant &value);
    void pickCurrent();
    const Player *currentPlayer() const;

    QHash<QString, Player> m_players;   // by their name on the bus ("org.mpris.MediaPlayer2.spotify")
    QString m_current;                  // the one shown
    qint64 m_counter = 0;               // for lastActive
    bool m_watching = false;
    QTimer m_tick;                      // moves position along while watching
};