#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Your Steam achievements, read straight from Steam's own files
// (~/.local/share/Steam/appcache/stats): no API key, works offline and with a
// private profile. Only games you have installed count. Linux only; elsewhere
// everything is empty.
//
// It keeps an eye on those files, so it reads them again by itself when Steam
// changes them, and says when you've just unlocked something (unlocked()).
class Achievements : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // The newest 9, newest first: [{name, description, icon, appId, time}]
    Q_PROPERTY(QVariantList recent READ recent NOTIFY changed)

    // How many achievements you've unlocked
    Q_PROPERTY(int total READ total NOTIFY changed)

    // Every installed game with achievements, the one you unlocked something
    // in most recently first: [{appId, name, unlocked, total, last}]
    Q_PROPERTY(QVariantList games READ games NOTIFY changed)

public:
    explicit Achievements(QObject *parent = nullptr);

    QVariantList recent() const { return m_recent; }
    int total() const { return m_total; }
    QVariantList games() const { return m_games; }

    // Every achievement in one game, unlocked ones first (newest first), then
    // the locked ones: [{name, description, icon, unlocked, time, hidden}]
    Q_INVOKABLE QVariantList forGame(const QString &appId) const;

    // Read Steam's files again (e.g. after playing)
    Q_INVOKABLE void refresh();

signals:
    void changed();

    // One you've just unlocked, while the dashboard is running:
    // {name, description, icon, appId, game}
    void unlocked(const QVariantMap &achievement);

private:
    void watch(const QStringList &paths);
    void lookForUnlocks();

    QVariantList m_recent;
    int m_total = 0;
    QVariantList m_games;
    QHash<QString, QString> m_statsFiles;       // game -> its UserGameStats file

    QFileSystemWatcher m_watcher;               // Steam's stats folders and files
    QTimer m_settle;                            // Steam writes in bursts: read once it's done
    QHash<QString, qint64> m_known;             // "game/stat/bit" -> when, as of the last read
    QHash<QString, QDateTime> m_modified;       // each stats file -> when Steam last wrote it
    bool m_readBefore = false;                  // the first read is what you had already
};