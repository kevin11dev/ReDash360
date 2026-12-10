#include "gameoptions.h"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

namespace {

// ---- The graphics cards ------------------------------------------------------

struct Card
{
    QString id;                 // its PCI address: "0000:01:00.0"
    QString name;               // "NVIDIA GeForce RTX 4060 Max-Q / Mobile"
    QString kind;               // "dedicated" or "integrated"
    QString driver;             // "nvidia", "amdgpu", "i915", "xe", "nouveau"...
    QString vendor;             // "0x10de" NVIDIA, "0x1002" AMD, "0x8086" Intel
    bool primary = false;       // the one the PC started on (it shows the desktop)
};

QString readText(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
}

// A card's model from the list of PCI IDs (hwdata's pci.ids): the part in
// brackets is the one on the box ("AD107M [GeForce RTX 4060 Max-Q / Mobile]")
QString pciName(const QString &idsFile, const QString &vendor, const QString &device)
{
    QFile file(idsFile);
    if (vendor.isEmpty() || device.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray vendorStart = vendor.toLatin1() + "  ";
    const QByteArray deviceStart = '\t' + device.toLatin1() + "  ";
    bool inVendor = false;
    while (!file.atEnd()) {
        const QByteArray line = file.readLine();
        if (line.startsWith('#'))
            continue;
        if (!line.startsWith('\t')) {           // the next maker
            if (inVendor)
                break;
            inVendor = line.startsWith(vendorStart);
        } else if (inVendor && line.startsWith(deviceStart)) {
            QString name = QString::fromUtf8(line.mid(deviceStart.size())).trimmed();
            const qsizetype open = name.lastIndexOf('[');
            const qsizetype close = name.lastIndexOf(']');
            if (open >= 0 && close > open)
                name = name.mid(open + 1, close - open - 1);
            return name;
        }
    }
    return {};
}

// The graphics cards in /sys/class/drm, each once (not their outputs, like
// card0-DP-1, nor a stand-in that only shows the screen, like simpledrm)
QList<Card> readCards(const QString &drmFolder, const QStringList &idsFiles)
{
    QList<Card> cards;
    QSet<QString> seen;
    const QDir drm(drmFolder);
    for (const QString &entry : drm.entryList({ "card*" }, QDir::Dirs, QDir::Name)) {
        if (entry.contains('-'))
            continue;
        const QString device = drm.filePath(entry) + "/device";
        Card card;
        for (const QString &line : readText(device + "/uevent").split('\n')) {
            if (line.startsWith("PCI_SLOT_NAME="))
                card.id = line.mid(14);
            else if (line.startsWith("DRIVER="))
                card.driver = line.mid(7);
        }
        if (card.id.isEmpty() || card.driver.isEmpty() || seen.contains(card.id))
            continue;
        seen << card.id;
        card.vendor = readText(device + "/vendor");
        card.primary = readText(device + "/boot_vga") == "1";

        const QString maker = card.vendor == "0x10de" ? "NVIDIA" : card.vendor == "0x1002" ? "AMD"
                                                               : card.vendor == "0x8086" ? "Intel" : "";
        QString model;
        for (const QString &idsFile : idsFiles) {
            model = pciName(idsFile, card.vendor.mid(2), readText(device + "/device").mid(2));
            if (!model.isEmpty())
                break;
        }
        if (card.vendor == "0x1002" && !model.contains("Radeon"))
            model.clear();                      // just its code name ("Phoenix1")
        if (model.isEmpty())
            card.name = maker == "AMD" ? "AMD Radeon graphics" : maker.isEmpty() ? "Graphics card" : maker + " graphics";
        else
            card.name = maker.isEmpty() || model.startsWith(maker) ? model : maker + " " + model;
        cards << card;
    }

    // Which is the gaming card: NVIDIA's always, Intel's only an Arc A or B
    // card (the rest are built into the processor), and AMD's by what else
    // is in the PC: with Intel it's the gaming one, with NVIDIA the built-in
    // one, and next to another AMD the one the PC didn't start on
    const auto has = [&](const QString &vendor, const Card &not_) {
        return std::any_of(cards.cbegin(), cards.cend(),
                           [&](const Card &other) { return other.vendor == vendor && other.id != not_.id; });
    };
    static const QRegularExpression arcCard("\\bArc(\\(TM\\))? [AB]\\d");
    for (Card &card : cards) {
        bool dedicated;
        if (card.vendor == "0x10de")
            dedicated = true;
        else if (card.vendor == "0x8086")
            dedicated = arcCard.match(card.name).hasMatch();
        else if (card.vendor == "0x1002")
            dedicated = has("0x8086", card) ? true : has("0x10de", card) ? false : !card.primary;
        else
            dedicated = !card.primary;
        card.kind = dedicated ? "dedicated" : "integrated";
    }
    std::stable_sort(cards.begin(), cards.end(), [](const Card &a, const Card &b) {
        return a.kind == "dedicated" && b.kind != "dedicated";
    });
    return cards;
}

const QList<Card> &systemCards()
{
    static const QList<Card> cards = readCards("/sys/class/drm",
                                               { "/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids" });
    return cards;
}

// "0000:01:00.0" -> "pci-0000_01_00_0", as DRI_PRIME takes it
QString primeName(QString id)
{
    return "pci-" + id.replace(':', '_').replace('.', '_');
}

// What tells a game to run on this card, as NAME=value. NVIDIA's own driver
// takes its "render offload" settings (what prime-run sets); the others
// (Mesa's: AMD, Intel, nouveau) take DRI_PRIME with the card's address, and
// with NVIDIA's driver in the PC too, Vulkan games are told to leave its card
// out. Nothing for a card that isn't there anymore, or with just one.
QStringList variablesFor(const QList<Card> &cards, const QString &id)
{
    const auto chosen = std::find_if(cards.cbegin(), cards.cend(), [&](const Card &card) { return card.id == id; });
    if (cards.size() < 2 || chosen == cards.cend())
        return {};
    QStringList variables;
    if (chosen->driver == "nvidia") {
        if (!chosen->primary)
            variables << "__NV_PRIME_RENDER_OFFLOAD=1";
        variables << "__VK_LAYER_NV_optimus=NVIDIA_only" << "__GLX_VENDOR_LIBRARY_NAME=nvidia";
    } else {
        variables << "DRI_PRIME=" + primeName(chosen->id);
        if (std::any_of(cards.cbegin(), cards.cend(), [](const Card &card) { return card.driver == "nvidia"; }))
            variables << "__VK_LAYER_NV_optimus=non_NVIDIA_only" << "__GLX_VENDOR_LIBRARY_NAME=mesa";
    }
    return variables;
}

// The card's id if it's still in the PC, with another to choose from; else ""
QString knownCard(const QString &id)
{
    const QList<Card> &cards = systemCards();
    if (cards.size() < 2)
        return {};
    return std::any_of(cards.cbegin(), cards.cend(), [&](const Card &card) { return card.id == id; }) ? id : QString();
}

// ---- What's saved ------------------------------------------------------------
// In ReDash360.conf: [gameOptions] games={"<a game's command>": {"card": ..., "mangohud": ...}}.
// For Steam's games, only the ones waiting to go into Steam.

QJsonObject storedGames()
{
    return QJsonDocument::fromJson(QSettings().value("gameOptions/games").toString().toUtf8()).object();
}

void storeGames(const QJsonObject &games)
{
    QSettings settings;
    if (games.isEmpty())
        settings.remove("gameOptions/games");
    else
        settings.setValue("gameOptions/games", QString::fromUtf8(QJsonDocument(games).toJson(QJsonDocument::Compact)));
}

QString steamAppId(const QString &command)
{
    static const QRegularExpression id("steam://rungameid/(\\d+)");
    return id.match(command).captured(1);
}

bool isHeroic(const QString &command)
{
    return command.contains("heroic://");
}

// ---- Steam's settings ----------------------------------------------------------
// Steam keeps them as text (.vdf): "name" "value", and "name" { ... } for a
// section. Each account's launch options are in its localconfig.vdf, under
// UserLocalConfigStore > Software > Valve > Steam > apps > <the game's id>.

QByteArray escaped(QByteArray text)
{
    return text.replace('\\', "\\\\").replace('"', "\\\"");
}

QByteArray unescaped(const QByteArray &text)
{
    QByteArray plain;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i) == '\\' && i + 1 < text.size()) {
            const char next = text.at(++i);
            plain += next == 'n' ? '\n' : next == 't' ? '\t' : next;
        } else {
            plain += text.at(i);
        }
    }
    return plain;
}

class Vdf
{
public:
    explicit Vdf(const QByteArray &text) : m_text(text) { m_ok = parse(); }

    bool ok() const { return m_ok; }
    QByteArray text() const { return m_text; }

    // The value at this path (sections, then the name), whatever the case of
    // the names; "" if it isn't there
    QString value(const QList<QByteArray> &path) const
    {
        const QList<Entry> *entries = &m_entries;
        for (qsizetype i = 0; m_ok && i < path.size(); ++i) {
            const bool last = i == path.size() - 1;
            const Entry *entry = find(*entries, path.at(i), !last);
            if (!entry)
                return {};
            if (last)
                return QString::fromUtf8(unescaped(contents(entry->value)));
            entries = &entry->entries;
        }
        return {};
    }

    // Set it, adding any of its sections that aren't there yet. Everything
    // else stays exactly as it was. False if it can't be: not a file like
    // that, or no outermost section
    bool setValue(const QList<QByteArray> &path, const QString &value)
    {
        const QByteArray quoted = '"' + escaped(value.toUtf8()) + '"';
        for (qsizetype added = 0; m_ok && added <= path.size(); ++added) {
            const QList<Entry> *entries = &m_entries;
            int close = -1;                     // the closing brace of the section we're in
            for (qsizetype i = 0; i < path.size(); ++i) {
                const bool last = i == path.size() - 1;
                const Entry *entry = find(*entries, path.at(i), !last);
                if (entry && last) {
                    const Token &old = m_tokens.at(entry->value);
                    m_text.replace(old.start, old.end - old.start, quoted);
                    m_ok = parse();
                    return m_ok;
                }
                if (!entry) {
                    if (close < 0)
                        return false;
                    const QByteArray tabs(i, '\t');
                    const QByteArray name = '"' + escaped(path.at(i)) + '"';
                    insertBefore(close, last ? tabs + name + "\t\t" + quoted + "\n"
                                             : tabs + name + "\n" + tabs + "{\n" + tabs + "}\n");
                    m_ok = parse();
                    if (last)
                        return m_ok;
                    break;                      // and again, into the section just added
                }
                entries = &entry->entries;
                close = entry->close;
            }
        }
        return false;
    }

private:
    struct Token { qsizetype start; qsizetype end; char kind; };    // a "string" (with its quotes), { or }
    struct Entry
    {
        QByteArray name;
        int value = -1;                         // a value: its token
        int close = -1;                         // a section: its closing brace's token...
        QList<Entry> entries;                   // ...and what's in it
    };

    bool parse()
    {
        m_tokens.clear();
        m_entries.clear();
        for (qsizetype i = 0; i < m_text.size(); ++i) {
            const char c = m_text.at(i);
            if (c == '"') {
                qsizetype end = i + 1;
                while (end < m_text.size() && m_text.at(end) != '"')
                    end += m_text.at(end) == '\\' ? 2 : 1;
                if (end >= m_text.size())
                    return false;
                m_tokens.append({ i, end + 1, '"' });
                i = end;
            } else if (c == '{' || c == '}') {
                m_tokens.append({ i, i + 1, c });
            } else if (c == '/' && i + 1 < m_text.size() && m_text.at(i + 1) == '/') {
                while (i < m_text.size() && m_text.at(i) != '\n')  // a comment
                    ++i;
            }
        }
        int at = 0;
        return read(at, m_entries) && at == m_tokens.size();
    }

    // The entries from token "at" to the end of their section
    bool read(int &at, QList<Entry> &entries) const
    {
        while (at < m_tokens.size() && m_tokens.at(at).kind == '"') {
            Entry entry;
            entry.name = unescaped(contents(at));
            if (++at >= m_tokens.size())
                return false;
            if (m_tokens.at(at).kind == '"') {
                entry.value = at++;
            } else if (m_tokens.at(at).kind == '{') {
                ++at;
                if (!read(at, entry.entries) || at >= m_tokens.size() || m_tokens.at(at).kind != '}')
                    return false;
                entry.close = at++;
            } else {
                return false;
            }
            entries.append(entry);
        }
        return true;
    }

    QByteArray contents(int token) const
    {
        const Token &t = m_tokens.at(token);
        return m_text.mid(t.start + 1, t.end - t.start - 2);
    }

    static const Entry *find(const QList<Entry> &entries, const QByteArray &name, bool section)
    {
        for (const Entry &entry : entries) {
            if ((entry.close >= 0) == section && entry.name.compare(name, Qt::CaseInsensitive) == 0)
                return &entry;
        }
        return nullptr;
    }

    // On its own line just before the section's closing brace
    void insertBefore(int closeToken, const QByteArray &lines)
    {
        const qsizetype brace = m_tokens.at(closeToken).start;
        qsizetype at = brace;
        while (at > 0 && (m_text.at(at - 1) == '\t' || m_text.at(at - 1) == ' '))
            --at;
        if (at > 0 && m_text.at(at - 1) == '\n')
            m_text.insert(at, lines);
        else
            m_text.insert(brace, '\n' + lines);
    }

    QByteArray m_text;
    QList<Token> m_tokens;
    QList<Entry> m_entries;
    bool m_ok = false;
};

QList<QByteArray> launchOptionsPath(const QString &appId)
{
    return { "UserLocalConfigStore", "Software", "Valve", "Steam", "apps", appId.toUtf8(), "LaunchOptions" };
}

// Every Steam account's localconfig.vdf, the one used last first
QStringList steamConfigs()
{
    const QString home = QDir::homePath();
    QList<QFileInfo> files;
    QSet<QString> seen;                         // ~/.steam/steam is a link to the first one
    for (const QString &steam : { home + "/.local/share/Steam", home + "/.steam/steam",
                                 home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam" }) {
        const QDir userdata(steam + "/userdata");
        for (const QString &account : userdata.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QFileInfo file(userdata.filePath(account + "/config/localconfig.vdf"));
            if (file.exists() && !seen.contains(file.canonicalFilePath())) {
                seen << file.canonicalFilePath();
                files << QFileInfo(file.canonicalFilePath());
            }
        }
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() > b.lastModified();
    });
    QStringList paths;
    for (const QFileInfo &file : std::as_const(files))
        paths << file.filePath();
    return paths;
}

// ---- Launch options -----------------------------------------------------------
// Steam's launch options for a game: "WORDS %command% MORE". The words before
// %command% are settings (NAME=value) and programs that start the game
// (mangohud, prime-run); the ones after go to the game.

// The words these options use, as a whole word each
const QRegularExpression &ourWords()
{
    static const QRegularExpression words(
        "(?:^|\\s)(?:(?:DRI_PRIME|__NV_PRIME_RENDER_OFFLOAD|__VK_LAYER_NV_optimus|__GLX_VENDOR_LIBRARY_NAME"
        "|MANGOHUD)=\\S*|mangohud|prime-run)(?=\\s|$)");
    return words;
}

struct Choice
{
    QString card;
    bool mangohud = false;
};

// What a game's launch options say: which card, and MangoHud
Choice readLaunchOptions(const QString &options, const QList<Card> &cards)
{
    Choice choice;
    const qsizetype at = options.indexOf("%command%");
    if (at < 0)
        return choice;
    static const QRegularExpression space("\\s+");
    for (const QString &word : options.left(at).split(space, Qt::SkipEmptyParts)) {
        if (word == "mangohud" || (word.startsWith("MANGOHUD=") && word != "MANGOHUD=0")) {
            choice.mangohud = true;
        } else if (word.startsWith("DRI_PRIME=")) {
            const QString value = word.mid(10);
            for (const Card &card : cards) {
                if (value == primeName(card.id) || (value == "1" && !card.primary)) {
                    choice.card = card.id;
                    break;
                }
            }
        } else if (word == "prime-run" || word == "__NV_PRIME_RENDER_OFFLOAD=1"
                   || word == "__VK_LAYER_NV_optimus=NVIDIA_only") {
            for (const Card &card : cards) {
                if (card.driver == "nvidia")
                    choice.card = card.id;
            }
        }
    }
    if (cards.size() < 2)
        choice.card.clear();
    return choice;
}

// The launch options with these words in front of %command% instead of any
// of ours that were there. Everything else stays as it was.
QString writeLaunchOptions(const QString &options, const QStringList &words)
{
    const qsizetype at = options.indexOf("%command%");
    QString before = at < 0 ? QString() : options.left(at);
    const QString after = at >= 0 ? options.mid(at + 9)
                          : options.trimmed().isEmpty() ? QString() : " " + options.trimmed();  // all for the game
    before.remove(ourWords());
    before = before.trimmed();

    QStringList start = words;
    if (!before.isEmpty())
        start << before;
    if (!start.isEmpty())
        return start.join(' ') + " %command%" + after;
    if (at < 0)
        return options;
    return after.trimmed().isEmpty() ? QString() : "%command%" + after;
}

QStringList wordsFor(const Choice &choice)
{
    QStringList words = variablesFor(systemCards(), choice.card);
    if (choice.mangohud)
        words << "mangohud";
    return words;
}

// ---- Flatpaks -------------------------------------------------------------------
// A game in a Flatpak (Faugus's Flatpak, an emulator's) runs in its sandbox,
// where the MangoHud installed with pacman can't reach. It needs MangoHud's
// Flatpak version, org.freedesktop.Platform.VulkanLayer.MangoHud, in the
// version that goes with the Flatpak's runtime (26.08 for one on GNOME 51).

// The app in "flatpak run [options] <app> ...": the first word after run
// that isn't an option. "" if it isn't a Flatpak
QString flatpakApp(const QString &program, const QStringList &arguments)
{
    if (QFileInfo(program).fileName() != "flatpak")
        return {};
    const qsizetype run = arguments.indexOf("run");
    for (qsizetype i = run + 1; run >= 0 && i < arguments.size(); ++i) {
        if (!arguments.at(i).startsWith('-'))
            return arguments.at(i);
    }
    return {};
}

QString flatpakApp(const QString &command)
{
    QStringList arguments = QProcess::splitCommand(command);
    const QString program = arguments.isEmpty() ? QString() : arguments.takeFirst();
    return flatpakApp(program, arguments);
}

// A value from a Flatpak's metadata file: [Group], then name=value lines
QString metadataValue(const QString &path, const QString &group, const QString &name)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    bool inGroup = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith('['))
            inGroup = line == '[' + group + ']';
        else if (inGroup && line.section('=', 0, 0).trimmed() == name)
            return line.section('=', 1).trimmed();
    }
    return {};
}

// Is MangoHud's Flatpak version installed, in the version this app's runtime
// takes? Flatpak installs either for you or for the whole PC: both are looked
// in. If the version can't be worked out, any version will do.
bool flatpakHasMangoHud(const QString &app)
{
    const QStringList installs = { QDir::homePath() + "/.local/share/flatpak", "/var/lib/flatpak" };
    QString runtime;                            // "org.gnome.Platform/x86_64/51"
    for (const QString &install : installs) {
        if (runtime.isEmpty())
            runtime = metadataValue(install + "/app/" + app + "/current/active/metadata", "Application", "runtime");
    }
    QString version;                            // "26.08"
    for (const QString &install : installs) {
        if (!runtime.isEmpty() && version.isEmpty())
            version = metadataValue(install + "/runtime/" + runtime + "/active/metadata",
                                    "Extension org.freedesktop.Platform.VulkanLayer", "version");
    }
    const QString arch = runtime.section('/', 1, 1).isEmpty() ? QString("x86_64") : runtime.section('/', 1, 1);
    for (const QString &install : installs) {
        const QDir mangohud(install + "/runtime/org.freedesktop.Platform.VulkanLayer.MangoHud/" + arch);
        if (version.isEmpty() ? !mangohud.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()
                              : QFileInfo::exists(mangohud.filePath(version + "/active")))
            return true;
    }
    return false;
}

// Can MangoHud show over this game? With MangoHud's own program, or for a
// Flatpak, with its Flatpak version
bool mangoHudReady(const QString &command)
{
    const QString app = flatpakApp(command);
    return app.isEmpty() ? !QStandardPaths::findExecutable("mangohud").isEmpty() : flatpakHasMangoHud(app);
}

} // namespace

GameOptions::GameOptions(QObject *parent)
    : QObject(parent)
{
}

QVariantList GameOptions::cards() const
{
    QVariantList list;
    const QList<Card> &cards = systemCards();
    if (cards.size() < 2)
        return list;
    for (const Card &card : cards)
        list << QVariantMap{ { "id", card.id }, { "name", card.name }, { "kind", card.kind } };
    return list;
}

bool GameOptions::hasMangoHud() const
{
    return !QStandardPaths::findExecutable("mangohud").isEmpty();
}

bool GameOptions::canSet(const QString &command) const
{
    return !command.isEmpty() && !isHeroic(command);
}

QVariantMap GameOptions::get(const QString &command) const
{
    const QString appId = steamAppId(command);
    const QJsonObject saved = storedGames().value(command).toObject();
    QVariantMap options{ { "steam", !appId.isEmpty() }, { "waiting", false },
                        { "flatpak", !flatpakApp(command).isEmpty() }, { "mangohudReady", mangoHudReady(command) } };

    // A Steam game's are its launch options in Steam, unless new ones are waiting to go in
    if (!appId.isEmpty() && saved.isEmpty()) {
        const QStringList configs = steamConfigs();
        QString launchOptions;
        if (!configs.isEmpty()) {
            QFile file(configs.first());
            if (file.open(QIODevice::ReadOnly))
                launchOptions = Vdf(file.readAll()).value(launchOptionsPath(appId));
        }
        const Choice choice = readLaunchOptions(launchOptions, systemCards());
        options["card"] = choice.card;
        options["mangohud"] = choice.mangohud;
        return options;
    }
    options["card"] = knownCard(saved.value("card").toString());
    options["mangohud"] = saved.value("mangohud").toBool();
    options["waiting"] = !appId.isEmpty();
    return options;
}

void GameOptions::setCard(const QString &command, const QString &card)
{
    set(command, knownCard(card), get(command).value("mangohud").toBool());
}

void GameOptions::setMangoHud(const QString &command, bool on)
{
    set(command, get(command).value("card").toString(), on);
}

void GameOptions::set(const QString &command, const QString &card, bool mangohud)
{
    if (!canSet(command))
        return;
    const bool steam = !steamAppId(command).isEmpty();
    QJsonObject games = storedGames();
    if (card.isEmpty() && !mangohud && !steam)
        games.remove(command);                  // as if never set
    else
        games.insert(command, QJsonObject{ { "card", card }, { "mangohud", mangohud } });
    storeGames(games);
    if (steam && !steamRunning())
        writeSteam();
    ++m_revision;
    emit changed();
}

void GameOptions::apply(const QString &command, QString &program, QStringList &arguments,
                        QProcessEnvironment &environment)
{
    if (!steamAppId(command).isEmpty() || isHeroic(command))
        return;
    const QJsonObject saved = storedGames().value(command).toObject();
    if (saved.isEmpty())
        return;
    const QStringList variables = variablesFor(systemCards(), saved.value("card").toString());
    const bool mangohud = saved.value("mangohud").toBool();

    // A Flatpak only gets what's handed in with --env, and MangoHud from its
    // Flatpak version (MangoHud's own program can't reach in there)
    if (QFileInfo(program).fileName() == "flatpak") {
        const qsizetype run = arguments.indexOf("run");
        if (run < 0)
            return;
        const QString app = flatpakApp(program, arguments);
        if (mangohud && !flatpakHasMangoHud(app))
            qWarning("Game options: %s is a Flatpak, so MangoHud needs its Flatpak version,"
                     " org.freedesktop.Platform.VulkanLayer.MangoHud, which isn't installed", qPrintable(app));
        QStringList extra;
        for (const QString &variable : variables)
            extra << "--env=" + variable;
        if (mangohud)
            extra << "--env=MANGOHUD=1";
        for (qsizetype i = extra.size() - 1; i >= 0; --i)
            arguments.insert(run + 1, extra.at(i));
    } else {
        for (const QString &variable : variables)
            environment.insert(variable.section('=', 0, 0), variable.section('=', 1));
        const QString mangohudProgram = QStandardPaths::findExecutable("mangohud");
        if (mangohud && !mangohudProgram.isEmpty()) {
            arguments.prepend(program);
            program = mangohudProgram;
        }
    }
    qInfo("Game options: %s%s", qPrintable(variables.isEmpty() ? QString("the card the game picks")
                                                               : variables.join(' ')),
          mangohud ? ", with MangoHud" : "");
}

bool GameOptions::steamWaiting(const QString &command)
{
    return !steamAppId(command).isEmpty() && storedGames().contains(command);
}

void GameOptions::writeSteam()
{
    QJsonObject games = storedGames();
    QStringList waiting;
    for (auto it = games.constBegin(); it != games.constEnd(); ++it) {
        if (!steamAppId(it.key()).isEmpty())
            waiting << it.key();
    }
    const QStringList configs = steamConfigs();
    if (waiting.isEmpty() || configs.isEmpty())
        return;

    // Into every Steam account's settings: they're the game's, whoever plays it
    bool written = true;
    for (const QString &path : configs) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            written = false;
            continue;
        }
        Vdf vdf(file.readAll());
        file.close();
        if (!vdf.ok()) {
            qWarning("Game options: can't read Steam's settings in %s", qPrintable(path));
            written = false;
            continue;
        }
        bool edited = false;
        for (const QString &command : std::as_const(waiting)) {
            const QJsonObject saved = games.value(command).toObject();
            const QList<QByteArray> place = launchOptionsPath(steamAppId(command));
            const QString old = vdf.value(place);
            const QString now = writeLaunchOptions(old, wordsFor({ saved.value("card").toString(),
                                                                  saved.value("mangohud").toBool() }));
            if (now == old)
                continue;
            if (vdf.setValue(place, now)) {
                edited = true;
                qInfo("Game options: Steam game %s's launch options: \"%s\"",
                      qPrintable(steamAppId(command)), qPrintable(now));
            } else {
                written = false;
            }
        }
        if (!edited)
            continue;
        QSaveFile save(path);
        const QByteArray text = vdf.text();
        if (!save.open(QIODevice::WriteOnly) || save.write(text) != text.size() || !save.commit()) {
            qWarning("Game options: can't save Steam's settings in %s", qPrintable(path));
            written = false;
        }
    }
    if (!written)
        return;
    for (const QString &command : std::as_const(waiting))
        games.remove(command);                  // Steam has them now
    storeGames(games);
}

bool GameOptions::steamRunning()
{
    const QDir proc("/proc");
    for (const QString &entry : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        // "1234 (steam) S ...": its name, then its state (Z: it has finished)
        QFile stat(proc.filePath(entry + "/stat"));
        if (!stat.open(QIODevice::ReadOnly))
            continue;
        const QByteArray line = stat.readAll();
        const qsizetype open = line.indexOf('(');
        const qsizetype close = line.lastIndexOf(')');
        if (open < 0 || close < open || close + 2 >= line.size())
            continue;
        const QByteArray name = line.mid(open + 1, close - open - 1);
        if ((name == "steam" || name == "steam.sh") && line.at(close + 2) != 'Z')
            return true;
    }
    return false;
}