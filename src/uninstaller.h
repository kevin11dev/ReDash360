#pragma once

#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>

// Uninstalling an app from the dashboard (My Apps and Add-ons), with what
// came with it:
// - A Flatpak goes with its settings and saved data, and the runtimes it
//   brought that nothing else uses (flatpak uninstall --delete-data, then
//   --unused). On Arch and CachyOS your account can do that without a password.
// - A normal package goes with the packages it brought that nothing else
//   needs (pacman -Rns). That takes your password, which goes to sudo the
//   way the updater's does. Its settings in your home folder stay.
// ReDash360 itself, and the desktop and login screen it needs, stay put.
class Uninstaller : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // "" (nothing yet), "working", "done" or "failed"
    Q_PROPERTY(QString state READ state NOTIFY changed)

    // The app being uninstalled, and what went wrong if it didn't work
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit Uninstaller(QObject *parent = nullptr);

    QString state() const { return m_state; }
    QString name() const { return m_name; }
    QString error() const { return m_error; }

    // How the app with this .desktop file can be uninstalled:
    //   {kind: "flatpak", id, password: false}
    //   {kind: "package", id, password: true}
    //   {kind: "", why}: it can't be from here, and why
    Q_INVOKABLE QVariantMap check(const QString &desktopFile) const;

    // Uninstall it: password for a package, "" for a Flatpak
    Q_INVOKABLE void uninstall(const QString &desktopFile, const QString &name, const QString &password = {});

    // The programs it runs (other ones for testing)
    QString flatpak = "flatpak";
    QString pacman = "pacman";
    QString sudo = "sudo";

signals:
    void changed();
    void finished(bool uninstalled);

private:
    void run(const QString &program, const QStringList &arguments,
             std::function<void(int, const QString &)> done, bool withPassword = false);
    void fail(const QString &why);
    void succeed();

    QString m_state;
    QString m_name;
    QString m_error;
    QString m_password;
};