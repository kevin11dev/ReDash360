#include "uninstaller.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

#include <memory>

namespace {

// One key from a .desktop file's [Desktop Entry]
QString desktopKey(const QString &path, const QString &key)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    bool inEntry = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith('['))
            inEntry = (line == "[Desktop Entry]");
        else if (inEntry && line.startsWith(key + "="))
            return line.mid(key.size() + 1).trimmed();
    }
    return {};
}

// What the dashboard needs to work, and what you'd need to put anything back
bool isProtected(const QString &package)
{
    static const QStringList keep = {
        "sddm", "plasma-workspace", "plasma-desktop", "systemsettings", "kwin", "hyprland", "uwsm",
        "konsole", "kitty", "dolphin", "discover", "gnome-software", "flatpak", "pacman", "sudo",
        "networkmanager", "plasma-nm", "pipewire", "wireplumber", "polkit",
    };
    return package.startsWith("redash360") || keep.contains(package);
}

// The last thing a program said that looks like what went wrong
QString lastError(const QString &output)
{
    const QStringList lines = output.split('\n', Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const QString line = it->trimmed();
        if (line.startsWith("error:", Qt::CaseInsensitive))
            return line.mid(6).trimmed();
    }
    return lines.isEmpty() ? QString() : lines.last().trimmed();
}

}

Uninstaller::Uninstaller(QObject *parent)
    : QObject(parent)
{
}

QVariantMap Uninstaller::check(const QString &desktopFile) const
{
    if (desktopFile.isEmpty())
        return { { "kind", "" }, { "why", "ReDash360 can't tell how this app was installed." } };

    // A Flatpak's .desktop file says which it is
    const QString flatpakId = desktopKey(desktopFile, "X-Flatpak");
    if (!flatpakId.isEmpty() || desktopFile.contains("/flatpak/exports/")) {
        return { { "kind", "flatpak" },
                { "id", flatpakId.isEmpty() ? QFileInfo(desktopFile).completeBaseName() : flatpakId },
                { "password", false } };
    }

    // Otherwise the package it came in, if any
    QProcess owner;
    owner.start(pacman, { "-Qqo", desktopFile });
    const bool answered = owner.waitForFinished(3000);
    const QString package = QString::fromUtf8(owner.readAllStandardOutput()).section('\n', 0, 0).trimmed();
    if (!answered || owner.exitStatus() != QProcess::NormalExit || owner.exitCode() != 0 || package.isEmpty()) {
        return { { "kind", "" },
                { "why", "It wasn't installed from an app store, so it can't be uninstalled from here. "
                        "Exit to Desktop to remove it." } };
    }
    if (isProtected(package))
        return { { "kind", "" }, { "why", "It's part of your system, so it stays." } };
    return { { "kind", "package" }, { "id", package }, { "password", true } };
}

void Uninstaller::uninstall(const QString &desktopFile, const QString &name, const QString &password)
{
    if (m_state == "working")
        return;
    m_name = name;
    m_error.clear();
    const QVariantMap how = check(desktopFile);
    const QString kind = how.value("kind").toString();
    const QString id = how.value("id").toString();
    if (kind.isEmpty()) {
        fail(how.value("why").toString());
        return;
    }
    m_state = "working";
    emit changed();

    if (kind == "flatpak") {
        // From the place it's installed in: yours, or the whole computer's
        QStringList where;
        if (desktopFile.startsWith(QDir::homePath() + "/.local/share/flatpak/"))
            where << "--user";
        else if (desktopFile.startsWith("/var/lib/flatpak/"))
            where << "--system";
        qInfo("Uninstall: %s (Flatpak %s)", qPrintable(name), qPrintable(id));
        run(flatpak, QStringList { "uninstall", "--noninteractive", "-y", "--delete-data" } + where + QStringList { id },
            [this, where](int code, const QString &output) {
                if (code != 0) {
                    const QString why = lastError(output);
                    fail(why.contains("authoriz", Qt::CaseInsensitive) || why.contains("not allowed", Qt::CaseInsensitive)
                             ? "Your account isn't allowed to uninstall apps."
                             : "Flatpak couldn't uninstall it: " + why);
                    return;
                }
                // Then the runtimes it brought that nothing else uses
                run(flatpak, QStringList { "uninstall", "--noninteractive", "-y", "--unused" } + where,
                    [this](int, const QString &) { succeed(); });
            });
        return;
    }

    // A package: the password first, so a wrong one says so
    m_password = password;
    qInfo("Uninstall: %s (package %s)", qPrintable(name), qPrintable(id));
    run(sudo, { "-S", "-k", "-p", "", "-v" }, [this, id](int code, const QString &) {
        if (code != 0) {
            fail("That password didn't work. Try again.");
            return;
        }
        run(sudo, { "-S", "-k", "-p", "", pacman, "-Rns", "--noconfirm", id }, [this](int code, const QString &output) {
            if (code == 0) {
                succeed();
                return;
            }
            static const QRegularExpression neededBy("required by (\\S+)");
            const QRegularExpressionMatch needed = neededBy.match(output);
            if (needed.hasMatch())
                fail(needed.captured(1) + " needs it, so it can't be uninstalled on its own.");
            else if (output.contains("lock database"))
                fail("Something else is installing or updating right now. Try again when it's finished.");
            else
                fail("It couldn't be uninstalled: " + lastError(output));
        }, true);
    }, true);
}

void Uninstaller::fail(const QString &why)
{
    m_password.fill(QChar(0));
    m_password.clear();
    m_error = why;
    m_state = "failed";
    qInfo("Uninstall: %s wasn't uninstalled: %s", qPrintable(m_name), qPrintable(why));
    emit changed();
    emit finished(false);
}

void Uninstaller::succeed()
{
    m_password.fill(QChar(0));
    m_password.clear();
    m_state = "done";
    qInfo("Uninstall: %s uninstalled", qPrintable(m_name));
    emit changed();
    emit finished(true);
}

// Run a program and hand what it said (and printed as errors) to done. With
// the password, sudo -S reads it from here: never on the command line or on
// disk, and -k makes sudo always read it, so none is left over.
void Uninstaller::run(const QString &program, const QStringList &arguments,
                      std::function<void(int, const QString &)> done, bool withPassword)
{
    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LC_ALL", "C");                  // its messages in English, to read them
    process->setProcessEnvironment(environment);

    auto finished = std::make_shared<bool>(false);
    auto end = [process, done, finished](int code) {
        if (*finished)
            return;
        *finished = true;
        const QString output = QString::fromUtf8(process->readAll());
        process->deleteLater();
        done(code, output);
    };
    connect(process, &QProcess::finished, this, [end](int code, QProcess::ExitStatus status) {
        end(status == QProcess::NormalExit ? code : -1);
    });
    connect(process, &QProcess::errorOccurred, this, [end](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            end(-1);
    });

    process->start(program, arguments);
    if (withPassword) {
        process->write(m_password.toUtf8() + '\n');
        process->closeWriteChannel();
    }
}