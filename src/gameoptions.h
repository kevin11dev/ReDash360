#pragma once

#include <QObject>
#include <QProcessEnvironment>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Each game's own options, chosen on its details page (X on a game in My
// Games): which graphics card it runs on, on a PC with two (a laptop's own and
// its gaming one), and MangoHud, the overlay with the frame rate, on or off.
//
// Steam's games get them as their launch options in Steam (the same box as
// the game's Properties > Launch Options there), since Steam starts them.
// Steam only reads those when it starts and writes them back when it quits,
// so they go in while Steam is closed: straight away if it is, otherwise
// when you next play the game (Launcher closes Steam first). Heroic has its
// own options for both, so its games are left to it. Every other game (ROMs,
// Faugus, Game Folders, RecompLauncher) gets them when ReDash360 starts it.
class GameOptions : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The graphics cards, when there's more than one to choose from, the
    // gaming one first: [{id: "0000:01:00.0", name: "NVIDIA GeForce RTX 4060",
    // kind: "dedicated" or "integrated"}]. Empty with just one.
    Q_PROPERTY(QVariantList cards READ cards CONSTANT)
    // Is MangoHud installed?
    Q_PROPERTY(bool hasMangoHud READ hasMangoHud NOTIFY changed)
    // Goes up whenever a game's options change, for bindings to look again
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit GameOptions(QObject *parent = nullptr);

    QVariantList cards() const;
    bool hasMangoHud() const;
    int revision() const { return m_revision; }

    // Can they be set here for this game? Not for Heroic's
    Q_INVOKABLE bool canSet(const QString &command) const;

    // {card: "" (the game picks) or a card's id, mangohud: true or false,
    //  steam: true for a Steam game, waiting: true while a Steam game's are
    //  waiting for Steam to close}
    Q_INVOKABLE QVariantMap get(const QString &command) const;
    Q_INVOKABLE void setCard(const QString &command, const QString &card);
    Q_INVOKABLE void setMangoHud(const QString &command, bool on);

    // For Launcher::run(): this game's options, put into how it's started.
    // Nothing for Steam's and Heroic's games, which their launchers start.
    static void apply(const QString &command, QString &program, QStringList &arguments,
                      QProcessEnvironment &environment);

    // Steam: are this game's options waiting to go into Steam? And put all
    // that are waiting in, which only works while Steam is closed
    static bool steamWaiting(const QString &command);
    static void writeSteam();
    static bool steamRunning();

signals:
    void changed();

private:
    void set(const QString &command, const QString &card, bool mangohud);

    int m_revision = 0;
};