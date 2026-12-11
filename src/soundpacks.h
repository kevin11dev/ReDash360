#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Settings > Preferences > Sound Pack: where the dashboard's sounds come from.
// Your own sounds sit straight in ~/.local/share/ReDash360/sounds; a pack is a
// folder of its own in there. A pack can use the dashboard's names (move.wav,
// select.wav, ... see Sounds.qml), or be a Steam Deck sound pack made for
// Decky's Audio Loader (a pack.json, or the Deck's own names), so the packs
// people make for the Deck work here as they are. Only .wav files play.
class SoundPacks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Goes up when something in the sounds folder changes (a pack or a sound
    // added, removed or renamed), for bindings to look again
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit SoundPacks(QObject *parent = nullptr);

    int revision() const { return m_revision; }

    // The packs, A-Z: [{id: its folder's name, name, author ("" if it doesn't
    // say), count: how many of the dashboard's sounds it has}]. Folders with
    // none of them (a Deck music pack, say) aren't packs here.
    Q_INVOKABLE QVariantList packs() const;

    // A pack's sounds ("" = your own, straight in the sounds folder), by the
    // dashboard's names: {"move": [file URL, ...], ...}. A sound the pack
    // doesn't have isn't in it. More than one file: one of them each time.
    Q_INVOKABLE QVariantMap sounds(const QString &pack) const;

signals:
    void changed();

private:
    void watch();               // the sounds folder, its packs and their pack.json

    QString m_folder;
    QFileSystemWatcher m_watcher;
    QTimer m_settle;            // a copy or unzip changes a lot at once: look once it's done
    int m_revision = 0;
};