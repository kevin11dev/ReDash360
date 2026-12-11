#include "gamelibrary.h"
#include "roms.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QHash>
#include <QSet>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QElapsedTimer>
#include <QThread>

#include <memory>

namespace {

// Steam "games" that are really tools; hide them
bool isSteamTool(const QString &name)
{
    return name.startsWith("Proton")
    || name.startsWith("Steam Linux Runtime")
        || name.startsWith("Steamworks Common")
        || name.startsWith("Steam Runtime");
}

QString readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(file.readAll());
}

// First match of `"key"   "value"` in a Steam .vdf/.acf file
QString vdfValue(const QString &text, const QString &key)
{
    const QRegularExpression re("\"" + key + "\"\\s+\"([^\"]*)\"");
    return re.match(text).captured(1);
}

// Parse a JSON file; returns an empty document if it's missing or broken
QJsonDocument readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll());
}

// Where Settings > Preferences keeps the extra folders: [library] in ReDash360.conf
QString folderKey(const QString &kind)
{
    return kind == "roms" ? "library/romFolders" : "library/gameFolders";
}

QStringList savedFolders(const QString &kind)
{
    return QSettings().value(folderKey(kind)).toStringList();
}

// A path as one argument for Launcher.run(), quotes and all
QString quoted(QString text)
{
    text.replace("\"", "\"\"\"");
    return "\"" + text + "\"";
}

// "Celeste-1.4.0.0-x86_64" / "hollow_knight" -> "Celeste" / "hollow knight"
QString gameName(QString name)
{
    static const QRegularExpression trailing("[-_ ]*(v?\\d+(\\.\\d+)+|x86_64|x86|amd64|linux|appimage)$",
                                             QRegularExpression::CaseInsensitiveOption);
    for (int i = 0; i < 4; ++i)
        name.remove(trailing);
    name.replace('_', ' ');
    return name.simplified();
}

// "~/Games/x.exe" or "$HOME/Games/x.exe" -> "/home/you/Games/x.exe", the way
// Faugus reads its paths (variables that aren't set stay as they are)
QString expandPath(QString path)
{
    if (path == "~" || path.startsWith("~/"))
        path.replace(0, 1, QDir::homePath());
    static const QRegularExpression variable("\\$(\\w+)|\\$\\{(\\w+)\\}");
    int from = 0;
    QRegularExpressionMatch match;
    while ((match = variable.match(path, from)).hasMatch()) {
        const QString name = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
        from = match.capturedEnd();
        if (!qEnvironmentVariableIsSet(qPrintable(name)))
            continue;
        const QString value = qEnvironmentVariable(qPrintable(name));
        path.replace(match.capturedStart(), match.capturedLength(), value);
        from = match.capturedStart() + value.size();
    }
    return path;
}

// The program a .desktop file starts: 'Exec="/path/x" --play y' or 'Exec=/path/x %u' -> /path/x
QString desktopProgram(const QString &file)
{
    static const QRegularExpression exec("^Exec=(.*)$", QRegularExpression::MultilineOption);
    const QString line = exec.match(readFile(file)).captured(1).trimmed();
    if (line.startsWith('"'))
        return line.mid(1, line.indexOf('"', 1) - 1);
    return line.section(' ', 0, 0);
}

// How to start RecompLauncher: installed (its AUR package puts it in
// /usr/bin), or the AppImage that your app menu, its autostart or one of its
// game shortcuts on the desktop starts
QString recompLauncherProgram()
{
    if (!QStandardPaths::findExecutable("recomplauncher").isEmpty())
        return "recomplauncher";
    const QString home = QDir::homePath();
    const QStringList folders = { home + "/.local/share/applications", home + "/.config/autostart",
                                 QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) };
    static const QRegularExpression ours("recomp-?launcher", QRegularExpression::CaseInsensitiveOption);
    for (const QString &folder : folders) {
        for (const QFileInfo &file : QDir(folder).entryInfoList({ "*.desktop" }, QDir::Files)) {
            const QFileInfo program(desktopProgram(file.absoluteFilePath()));
            if (ours.match(program.fileName()).hasMatch() && program.isFile() && program.isExecutable())
                return quoted(program.absoluteFilePath());
        }
    }
    return {};
}

// A recomp's picture of a kind ("cover": tall, "hero": wide) from
// RecompLauncher's list of recomps, picked the way it does: the project's own
// first, else the game's. Its addresses are on recomplauncher.com.
QString recompArt(const QJsonObject &entry, const QString &kind)
{
    const QString avatar = entry.value("developer_avatar").toString();
    QString url = entry.value("project_" + kind).toString();
    if (url.isEmpty() || url == avatar)
        url = entry.value(kind).toString();
    if (url.isEmpty() || url == avatar)
        return {};
    if (url.startsWith("http"))
        return url;
    return "https://recomplauncher.com" + (url.startsWith('/') ? url : "/" + url);
}

// Each game's command -> the folder it has to be started in, from the last refresh()
QHash<QString, QString> &startFolders()
{
    static QHash<QString, QString> folders;
    return folders;
}

// The commands that run a game themselves, from the last refresh()
QSet<QString> &directCommands()
{
    static QSet<QString> commands;
    return commands;
}

} // namespace

GameLibrary::GameLibrary(QObject *parent)
    : QAbstractListModel(parent)
{
    // The games you've hidden and the covers you chose
    QSettings settings;
    const QStringList hidden = settings.value("library/hidden").toStringList();
    m_hidden = QSet<QString>(hidden.cbegin(), hidden.cend());
    const QJsonObject covers = QJsonDocument::fromJson(settings.value("library/covers").toString().toUtf8()).object();
    for (auto it = covers.constBegin(); it != covers.constEnd(); ++it)
        m_covers.insert(it.key(), it.value().toString());

    // The first look straight away, so Home has the games from the start
    QElapsedTimer took;
    took.start();
    apply(scanAll(savedFolders("games"), savedFolders("roms")), took.elapsed());
}

GameLibrary::~GameLibrary()
{
    if (m_scan) {
        m_scan->wait();                         // it only reads, so it's let finish
        delete m_scan;
    }
}

int GameLibrary::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_games.size();
}

QVariant GameLibrary::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_games.size())
        return {};

    const Game &game = m_games.at(index.row());
    switch (role) {
    case NameRole:    return game.name;
    case SourceRole:  return game.source;
    case CommandRole: return game.command;
    case CoverRole:   return m_covers.value(game.command, game.cover);
    case BannerRole:  return m_covers.contains(game.command) ? QString() : game.banner;
    }
    return {};
}

QHash<int, QByteArray> GameLibrary::roleNames() const
{
    // These are the names you use in QML delegates: model.name, model.cover, ...
    return {
        { NameRole, "name" },
        { SourceRole, "source" },
        { CommandRole, "command" },
        { CoverRole, "cover" },
        { BannerRole, "banner" },
        };
}

// Your cover instead of the game's own, and instead of its banner too, so
// it's your picture on Home and in Recent as well
QVariantMap GameLibrary::toMap(const Game &game) const
{
    const QString cover = m_covers.value(game.command);
    return {
        {"name", game.name},
        {"source", game.source},
        {"command", game.command},
        {"cover", cover.isEmpty() ? game.cover : cover},
        {"banner", cover.isEmpty() ? game.banner : QString()},
        {"hero", game.hero},
        {"system", game.system},
        {"hidden", m_hidden.contains(game.command)},
        {"ownCover", !cover.isEmpty()}
    };
}

QVariantList GameLibrary::all() const
{
    QVariantList list;
    for (const Game &game : m_games)
        list << toMap(game);
    return list;
}

QVariantMap GameLibrary::find(const QString &command) const
{
    for (const Game &game : m_games) {
        if (game.command == command)
            return toMap(game);
    }
    return {};
}

void GameLibrary::setHidden(const QString &command, bool hidden)
{
    if (command.isEmpty() || m_hidden.contains(command) == hidden)
        return;
    if (hidden)
        m_hidden.insert(command);
    else
        m_hidden.remove(command);
    tidied();
}

void GameLibrary::setCover(const QString &command, const QString &file)
{
    if (command.isEmpty() || m_covers.value(command) == file)
        return;
    if (file.isEmpty())
        m_covers.remove(command);
    else
        m_covers.insert(command, file);
    tidied();
}

void GameLibrary::tidied()
{
    QStringList hidden(m_hidden.cbegin(), m_hidden.cend());
    hidden.sort();
    QJsonObject covers;
    for (auto it = m_covers.cbegin(); it != m_covers.cend(); ++it)
        covers.insert(it.key(), it.value());
    QSettings settings;
    settings.setValue("library/hidden", hidden);
    settings.setValue("library/covers", QString::fromUtf8(QJsonDocument(covers).toJson(QJsonDocument::Compact)));

    beginResetModel();
    endResetModel();
    emit countChanged();
}

// Looking again takes a moment with a big library (every launcher's list,
// every ROM folder), so it's done on a thread of its own: My Games opens
// straight away with the games it had, and changes only if the look finds
// something different. Asked again while it looks, it looks once more after.
void GameLibrary::refresh()
{
    if (m_scan) {
        m_scanAgain = true;
        return;
    }
    const QStringList gameFolders = savedFolders("games");     // the settings, read here
    const QStringList romFolders = savedFolders("roms");
    struct Found { QList<Game> games; qint64 ms = 0; };
    auto found = std::make_shared<Found>();
    m_scan = QThread::create([found, gameFolders, romFolders] {
        QElapsedTimer took;
        took.start();
        found->games = scanAll(gameFolders, romFolders);
        found->ms = took.elapsed();
    });
    connect(m_scan, &QThread::finished, this, [this, found] {
        m_scan->deleteLater();
        m_scan = nullptr;
        apply(found->games, found->ms);
        if (m_scanAgain) {
            m_scanAgain = false;
            refresh();
        }
    });
    m_scan->start(QThread::LowPriority);
}

QList<Game> GameLibrary::scanAll(const QStringList &gameFolders, const QStringList &romFolders)
{
    QList<Game> games = scanSteam();
    games += scanHeroic();
    games += scanFaugus();
    games += scanRecompLauncher();
    games += scanFolders(gameFolders);
    games += scanRoms(romFolders);

    std::sort(games.begin(), games.end(), [](const Game &a, const Game &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return games;
}

void GameLibrary::apply(const QList<Game> &games, qint64 ms)
{
    if (games == m_games)
        return;                                 // nothing new: nothing on screen is built again
    qInfo("Games: %lld (looked in %lld ms)", qint64(games.size()), ms);

    startFolders().clear();
    directCommands().clear();
    for (const Game &game : std::as_const(games)) {
        if (!game.folder.isEmpty())
            startFolders().insert(game.command, game.folder);
        if (game.direct)
            directCommands().insert(game.command);
    }

    beginResetModel();      // tell views the whole list is about to change
    m_games = games;
    endResetModel();
    emit countChanged();
    fetchCoverLists();
}

// libretro's lists of covers for the consoles you have ROMs for, once a month
// (see roms.h). Once they're all in, the games are looked at again, so the
// ROMs get the right covers.
void GameLibrary::fetchCoverLists()
{
    for (const QString &console : coverListsToFetch(m_games)) {
        if (m_coverListsTried.contains(console))
            continue;
        m_coverListsTried << console;
        if (!m_network)
            m_network = new QNetworkAccessManager(this);
        QNetworkReply *reply = m_network->get(QNetworkRequest(coverListUrl(console)));
        ++m_coverListsPending;
        connect(reply, &QNetworkReply::finished, this, [this, reply, console] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError && saveCoverList(console, reply->readAll()))
                m_coverListsSaved = true;
            else
                qWarning("Box art: couldn't get libretro's list of %s covers: %s",
                         qPrintable(console), qPrintable(reply->errorString()));
            if (--m_coverListsPending == 0 && m_coverListsSaved) {
                m_coverListsSaved = false;
                refresh();
            }
        });
    }
}

QString GameLibrary::startFolder(const QString &command)
{
    return startFolders().value(command);
}

bool GameLibrary::isDirect(const QString &command)
{
    return directCommands().contains(command);
}

QStringList GameLibrary::gameFolders() const
{
    return savedFolders("games");
}

QStringList GameLibrary::romFolders() const
{
    return savedFolders("roms");
}

void GameLibrary::addFolder(const QString &kind, const QString &path)
{
    // A path, or a file:// URL from a folder list in QML
    QString folder = path.startsWith("file:") ? QUrl(path).toLocalFile() : path;
    folder = QDir::cleanPath(folder);
    QStringList folders = savedFolders(kind);
    if (folder.isEmpty() || folders.contains(folder))
        return;
    folders << folder;
    QSettings().setValue(folderKey(kind), folders);
    emit foldersChanged();
    refresh();
}

void GameLibrary::removeFolder(const QString &kind, const QString &path)
{
    QStringList folders = savedFolders(kind);
    if (!folders.removeAll(path))
        return;
    QSettings().setValue(folderKey(kind), folders);
    emit foldersChanged();
    refresh();
}

// Games in folders you chose, that no launcher knows about: an AppImage, or a
// folder with a Linux game in it (GOG's start.sh, itch.io's .x86_64, a program
// named like the folder). Each starts in its own folder, as games expect.
// Windows games belong in Faugus or Heroic, which run them with Proton.
QList<Game> GameLibrary::scanFolders(const QStringList &folders)
{
    QList<Game> games;
    QStringList seen;
    const auto add = [&](const QString &name, const QString &program, const QString &workingDir, const QString &cover) {
        if (seen.contains(program))
            return;
        seen << program;
        Game game;
        game.name = gameName(name);
        game.source = "Linux";
        game.direct = true;
        // env -C: start it from its own folder; a script runs through sh even if it isn't executable
        game.command = "env -C " + quoted(workingDir) + " "
                       + (program.endsWith(".sh") ? "sh " : "") + quoted(program);
        game.cover = cover;
        if (!game.name.isEmpty())
            games << game;
    };
    const auto picture = [](const QDir &dir) {
        for (const QString &file : { "cover.png", "cover.jpg", "folder.jpg", "folder.png", "support/icon.png", "icon.png" }) {
            if (dir.exists(file))
                return QUrl::fromLocalFile(dir.filePath(file)).toString();
        }
        return QString();
    };

    for (const QString &folder : folders) {
        const QDir dir(folder);
        if (!dir.exists())
            continue;

        for (const QFileInfo &file : dir.entryInfoList({ "*.AppImage", "*.appimage" }, QDir::Files))
            add(file.completeBaseName(), file.absoluteFilePath(), file.absolutePath(), "");

        for (const QFileInfo &sub : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QDir game(sub.absoluteFilePath());
            QString program;
            if (game.exists("start.sh"))                                        // GOG
                program = game.filePath("start.sh");
            for (const QString &pattern : { QString("*.AppImage"), QString("*.x86_64") }) {
                if (program.isEmpty()) {
                    const QStringList found = game.entryList({ pattern }, QDir::Files, QDir::Name);
                    if (!found.isEmpty())
                        program = game.filePath(found.first());
                }
            }
            if (program.isEmpty()) {                                            // a program named like the folder
                for (const QFileInfo &file : game.entryInfoList(QDir::Files | QDir::Executable)) {
                    if (file.completeBaseName().compare(sub.fileName(), Qt::CaseInsensitive) == 0
                        && file.suffix().isEmpty()) {
                        program = file.absoluteFilePath();
                        break;
                    }
                }
            }
            if (program.isEmpty()) {                                            // its only launch script
                const QStringList scripts = game.entryList({ "*.sh" }, QDir::Files);
                if (scripts.size() == 1)
                    program = game.filePath(scripts.first());
            }
            if (!program.isEmpty())
                add(sub.fileName(), program, game.absolutePath(), picture(game));
        }
    }
    return games;
}

QList<Game> GameLibrary::scanSteam()
{
    // Normal install, the ~/.steam symlink, and the Flatpak version
    const QString home = QDir::homePath();
    const QStringList roots = {
        home + "/.local/share/Steam",
        home + "/.steam/steam",
        home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam",
    };

    QList<Game> games;
    QSet<QString> seenIds;
    QSet<QString> seenLibraries;                // ~/.steam/steam is a link to the first: each is read once

    for (const QString &root : roots) {
        if (!QDir(root + "/steamapps").exists())
            continue;

        // Every Steam library folder (other drives too), plus the main one
        QStringList libraries = { root };
        const QString folders = readFile(root + "/steamapps/libraryfolders.vdf");
        static const QRegularExpression pathRe("\"path\"\\s+\"([^\"]+)\"");
        for (auto it = pathRe.globalMatch(folders); it.hasNext();)
            libraries << it.next().captured(1);

        for (const QString &library : std::as_const(libraries)) {
            QDir steamapps(library + "/steamapps");
            const QString real = steamapps.canonicalPath();
            if (real.isEmpty() || seenLibraries.contains(real))
                continue;
            seenLibraries << real;
            const QStringList manifests = steamapps.entryList({ "appmanifest_*.acf" }, QDir::Files);

            for (const QString &manifest : manifests) {
                const QString text = readFile(steamapps.filePath(manifest));
                const QString id = vdfValue(text, "appid");
                const QString name = vdfValue(text, "name");
                if (id.isEmpty() || name.isEmpty() || isSteamTool(name) || seenIds.contains(id))
                    continue;
                seenIds << id;

                Game game;
                game.name = name;
                game.source = "Steam";
                game.command = "steam steam://rungameid/" + id;

                // Steam's own cached pictures, in the game's folder or a
                // folder inside it: one look finds all three
                QString cover, header, hero;
                QDirIterator art(root + "/appcache/librarycache/" + id,
                                 { "library_600x900*.jpg", "header.jpg", "library_hero.jpg" }, QDir::Files,
                                 QDirIterator::Subdirectories);
                while (art.hasNext()) {
                    const QString file = art.next();
                    QString &kind = art.fileName() == "header.jpg" ? header
                                    : art.fileName() == "library_hero.jpg" ? hero : cover;
                    if (kind.isEmpty())
                        kind = file;
                }
                const QString cdn = "https://cdn.cloudflare.steamstatic.com/steam/apps/" + id;

                // The tall 600x900 cover, cached or from Steam's image server
                game.cover = cover.isEmpty() ? cdn + "/library_600x900.jpg" : QUrl::fromLocalFile(cover).toString();
                // Wide store banner (header.jpg) for wide tiles
                game.banner = header.isEmpty() ? cdn + "/header.jpg" : QUrl::fromLocalFile(header).toString();
                // Hero art: the wide picture at the top of the game's library
                // page, without the logo. Fits the Open Tray tile best.
                game.hero = hero.isEmpty() ? cdn + "/library_hero.jpg" : QUrl::fromLocalFile(hero).toString();

                games << game;
            }
        }
    }
    return games;
}

QList<Game> GameLibrary::scanHeroic()
{
    // Normal install and the Flatpak version
    const QString home = QDir::homePath();
    const QStringList roots = {
        home + "/.config/heroic",
        home + "/.var/app/com.heroicgameslauncher.hgl/config/heroic",
    };

    // Heroic keeps one cached library per store: file name + the key holding the list
    struct Store { QString file; QString key; };
    const QList<Store> stores = {
        { "/store_cache/legendary_library.json", "library" },   // Epic
        { "/store_cache/gog_library.json", "games" },           // GOG
        { "/store_cache/nile_library.json", "library" },        // Amazon
        { "/sideload_apps/library.json", "games" },             // added by hand
    };

    QList<Game> games;
    for (const QString &root : roots) {
        for (const Store &store : stores) {
            const QJsonArray list = readJson(root + store.file).object().value(store.key).toArray();

            for (const QJsonValue &value : list) {
                const QJsonObject info = value.toObject();
                if (!info.value("is_installed").toBool())
                    continue;
                if (info.value("install").toObject().value("is_dlc").toBool())
                    continue;

                const QString appName = info.value("app_name").toString();
                const QString runner = info.value("runner").toString();

                Game game;
                game.name = info.value("title").toString();
                game.source = "Heroic";
                // gui=false: start the game without showing Heroic's own window
                game.command = "xdg-open heroic://launch?appName="
                               + QString::fromUtf8(QUrl::toPercentEncoding(appName))
                               + "&runner=" + runner + "&gui=false";
                game.cover = info.value("art_square").toString().replace("{ext}", "jpg");
                game.banner = info.value("art_cover").toString().replace("{ext}", "jpg");

                if (!game.name.isEmpty() && !appName.isEmpty())
                    games << game;
            }
        }
    }
    return games;
}

QList<Game> GameLibrary::scanFaugus()
{
    // Current location, the older one, and the Flatpak version
    const QString home = QDir::homePath();
    struct Install { QString dataDir; QString launch; };
    const QList<Install> installs = {
        { home + "/.local/share/faugus-launcher", "faugus-launcher" },
        { home + "/.config/faugus-launcher", "faugus-launcher" },
        { home + "/.var/app/io.github.Faugus.faugus-launcher/data/faugus-launcher",
         "flatpak run io.github.Faugus.faugus-launcher" },
        };

    QList<Game> games;
    QStringList seenIds;
    for (const Install &install : installs) {
        const QJsonArray list = readJson(install.dataDir + "/games.json").array();

        for (const QJsonValue &value : list) {
            const QJsonObject info = value.toObject();
            const QString id = info.value("gameid").toString();
            // Skip hidden games, and Steam games Faugus only links to (the Steam scan has them)
            if (id.isEmpty() || seenIds.contains(id) || info.value("hidden").toBool()
                || info.value("runner").toString() == "Steam")
                continue;
            seenIds << id;

            Game game;
            game.name = info.value("title").toString();
            if (game.name.isEmpty())
                game.name = id;
            game.source = "Faugus";
            game.command = install.launch + " --game " + id;

            const QString exe = expandPath(info.value("path").toString());
            if (!exe.isEmpty() && QFileInfo(exe).absoluteDir().exists())
                game.folder = QFileInfo(exe).absolutePath();

            const QString cover = install.dataDir + "/covers/" + id + ".png";
            if (QFile::exists(cover))
                game.cover = QUrl::fromLocalFile(cover).toString();

            const QString banner = install.dataDir + "/banners/" + id + ".png";
            if (QFile::exists(banner))
                game.banner = QUrl::fromLocalFile(banner).toString();

            games << game;
        }
    }
    return games;
}

// RecompLauncher's recomps: the ones installed in its library (library.json,
// in its own folder or its Flatpak's). A Linux build starts straight from its
// own program, in its own folder, without RecompLauncher or its Easy Setup in
// between. A Windows build goes through RecompLauncher (--play, the way its own
// shortcuts start games), since RecompLauncher runs those with Proton; it shows
// no window of its own then, and closes with the game. Pictures: the ones you
// picked in RecompLauncher, else the ones from its list of recomps.
QList<Game> GameLibrary::scanRecompLauncher()
{
    const QString home = QDir::homePath();
    struct Install { QString dataDir; QString flatpak; };
    const QList<Install> installs = {
        { home + "/.local/share/com.recomplauncher.app", "" },
        { home + "/.var/app/com.recomplauncher.RecompLauncher/data/com.recomplauncher.app",
         "com.recomplauncher.RecompLauncher" },
        };

    QList<Game> games;
    QStringList seenIds;
    for (const Install &install : installs) {
        const QJsonObject installed = readJson(install.dataDir + "/library.json").object()
        .value("installed").toObject();
        if (installed.isEmpty())
            continue;
        const QString launcher = install.flatpak.isEmpty() ? recompLauncherProgram()
                                                           : "flatpak run " + install.flatpak;
        const QJsonArray catalog = readJson(install.dataDir + "/cache/pc-catalog.json").object()
                                       .value("apps").toArray();
        const QDir dataDir(install.dataDir);

        for (auto it = installed.constBegin(); it != installed.constEnd(); ++it) {
            const QJsonObject info = it.value().toObject();
            const QString id = info.value("id").toString(it.key());
            static const QRegularExpression plainId("^[A-Za-z0-9._-]+$");
            if (!plainId.match(id).hasMatch() || seenIds.contains(id))
                continue;
            const QString path = info.value("path").toString();
            if (path.isEmpty() || !QDir(path).exists())
                continue;                       // on a drive that isn't plugged in

            // Its own program, when it's a Linux build that can start by itself
            const QFileInfo program(QDir(path).filePath(info.value("exe").toString()));
            const bool own = !info.value("proton").toBool() && !info.value("exe").toString().isEmpty()
                             && program.isFile() && (program.isExecutable() || program.suffix() == "sh");

            Game game;
            if (own)
                game.command = "env -C " + quoted(path) + " "
                               + (program.suffix() == "sh" ? "sh " : "") + quoted(program.absoluteFilePath());
            else if (!launcher.isEmpty())
                game.command = launcher + " --play " + id;
            else
                continue;                       // a Windows build, and no RecompLauncher to start it
            seenIds << id;

            game.name = info.value("name").toString();
            if (game.name.isEmpty())
                game.name = id;
            game.source = "RecompLauncher";
            game.direct = true;                 // marked as a game (RecompLauncher passes it on to the game)

            for (const QJsonValue &value : catalog) {
                const QJsonObject entry = value.toObject();
                if (entry.value("id").toString() == id) {
                    game.cover = recompArt(entry, "cover");
                    game.hero = recompArt(entry, "hero");
                    break;
                }
            }
            const QString cover = info.value("cover_file").toString();
            if (!cover.isEmpty() && QFile::exists(dataDir.filePath(cover)))
                game.cover = QUrl::fromLocalFile(dataDir.filePath(cover)).toString();
            const QString hero = info.value("hero_file").toString();
            if (!hero.isEmpty() && QFile::exists(dataDir.filePath(hero)))
                game.hero = QUrl::fromLocalFile(dataDir.filePath(hero)).toString();
            game.banner = game.hero;

            games << game;
        }
    }
    return games;
}