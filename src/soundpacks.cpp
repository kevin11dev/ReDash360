#include "soundpacks.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace {

// The dashboard's sounds (Sounds.qml), and the Steam Deck sounds a Deck pack
// has for each, the closest first
struct Sound
{
    const char *name;
    QList<const char *> deck;
};

const QList<Sound> &dashboardSounds()
{
    static const QList<Sound> sounds = {
        { "move", { "deck_ui_navigation" } },
        { "tab", { "deck_ui_tab_transition_01" } },
        { "select", { "deck_ui_default_activation" } },
        { "back", { "deck_ui_out_of_game_detail", "deck_ui_hide_modal" } },
        { "guide-open", { "deck_ui_side_menu_fly_in" } },
        { "guide-close", { "deck_ui_side_menu_fly_out" } },
        { "notification", { "deck_ui_toast", "deck_ui_message_toast" } },
        { "achievement", { "deck_ui_achievement_toast" } },
        };
    return sounds;
}

QJsonObject readPackJson(const QDir &dir)
{
    QFile file(dir.filePath("pack.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

// A folder's .wav files by their name in lower case ("move.wav" ->
// "/.../Move.WAV"), since packs aren't careful about case
QHash<QString, QString> wavFiles(const QDir &dir)
{
    QHash<QString, QString> files;
    for (const QFileInfo &file : dir.entryInfoList(QDir::Files | QDir::Readable)) {
        if (file.suffix().compare("wav", Qt::CaseInsensitive) == 0)
            files.insert(file.fileName().toLower(), file.absoluteFilePath());
    }
    return files;
}

} // namespace

SoundPacks::SoundPacks(QObject *parent)
    : QObject(parent)
    , m_folder(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/ReDash360/sounds")
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(500);
    connect(&m_settle, &QTimer::timeout, this, [this] {
        watch();                                // a new pack's folder is watched too
        ++m_revision;
        emit changed();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_settle, qOverload<>(&QTimer::start));
    watch();
}

void SoundPacks::watch()
{
    QStringList paths = { m_folder };
    for (const QFileInfo &pack : QDir(m_folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        paths << pack.absoluteFilePath();
        if (QFile::exists(pack.absoluteFilePath() + "/pack.json"))
            paths << pack.absoluteFilePath() + "/pack.json";
    }
    const QStringList watched = m_watcher.directories() + m_watcher.files();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    paths.removeIf([](const QString &path) { return !QFileInfo::exists(path); });
    if (!paths.isEmpty())
        m_watcher.addPaths(paths);
}

QVariantList SoundPacks::packs() const
{
    QVariantList packs;
    for (const QFileInfo &folder : QDir(m_folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const int count = sounds(folder.fileName()).size();
        if (count == 0)
            continue;
        const QJsonObject json = readPackJson(QDir(folder.absoluteFilePath()));
        const QString name = json.value("name").toString().trimmed();
        packs << QVariantMap {
            { "id", folder.fileName() },
            { "name", name.isEmpty() ? folder.fileName() : name },
            { "author", json.value("author").toString().trimmed() },
            { "count", count },
            };
    }
    std::sort(packs.begin(), packs.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(),
                                                          Qt::CaseInsensitive) < 0;
    });
    return packs;
}

// For each of the dashboard's sounds, the first of: a file with its own name
// (move.wav), the files pack.json gives for its Deck sound, a file with the
// Deck sound's name
QVariantMap SoundPacks::sounds(const QString &pack) const
{
    if (pack.contains('/') || pack == "." || pack == "..")
        return {};
    const QDir dir(pack.isEmpty() ? m_folder : m_folder + "/" + pack);
    const QHash<QString, QString> files = wavFiles(dir);
    if (files.isEmpty())
        return {};
    const QJsonObject mappings = pack.isEmpty() ? QJsonObject()
                                                : readPackJson(dir).value("mappings").toObject();

    const auto urls = [&files](const QStringList &names) {
        QVariantList found;
        for (const QString &name : names) {
            const QString path = files.value(name.toLower());
            if (!path.isEmpty() && !found.contains(QUrl::fromLocalFile(path).toString()))
                found << QUrl::fromLocalFile(path).toString();
        }
        return found;
    };

    QVariantMap sounds;
    for (const Sound &sound : dashboardSounds()) {
        QVariantList found = urls({ QString::fromLatin1(sound.name) + ".wav" });
        for (const char *deck : sound.deck) {
            if (!found.isEmpty())
                break;
            const QString deckFile = QString::fromLatin1(deck) + ".wav";
            QStringList mapped;
            for (const QJsonValue &value : mappings.value(deckFile).toArray())
                mapped << value.toString();
            found = urls(mapped);
            if (found.isEmpty())
                found = urls({ deckFile });
        }
        if (!found.isEmpty())
            sounds.insert(QString::fromLatin1(sound.name), found);
    }
    return sounds;
}