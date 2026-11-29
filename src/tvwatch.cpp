#include "tvwatch.h"

#include "battery.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>

#include <thread>

namespace {

constexpr int LookMs = 3000;                // how often to look: before a card naps (after 5 seconds)
constexpr int SoundTries = 15;              // a TV's sound shows up a few seconds after its picture

QString readText(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(file.readAll()).trimmed();
}

// Each graphics card is a "card1" folder, and each of its connectors a
// "card1-HDMI-A-1" one. The laptop's own screen (eDP, LVDS, DSI) and virtual
// ones aren't ports you plug into.
QStringList connectors(const QString &drm)
{
    static const QRegularExpression connector("^card\\d+-");
    static const QRegularExpression own("^card\\d+-(eDP|LVDS|DSI|Writeback|Virtual|SPI)");
    QStringList ports;
    for (const QString &name : QDir(drm).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (connector.match(name).hasMatch() && !own.match(name).hasMatch())
            ports << name;
    }
    return ports;
}

bool plugged(const QString &drm, const QString &port)
{
    return readText(drm + "/" + port + "/status") == "connected";
}

// "output:hdmi-stereo+input:analog-stereo" -> its "output:..." or "input:..." part
QString part(const QString &profile, const QString &kind)
{
    for (const QString &piece : profile.split('+')) {
        if (piece.startsWith(kind))
            return piece;
    }
    return {};
}

bool toScreen(const QString &name)
{
    const QString lower = name.toLower();
    return lower.contains("hdmi") || lower.contains("displayport");
}

// The profile that turns on a card's sound to the screen ("" if it's already
// on, or the card can't). One that keeps the card's microphone as it is, so
// on a laptop whose speakers and HDMI share a card, only the speakers go.
QString screenProfile(const QJsonObject &card)
{
    const QString active = card.value("active_profile").toString();
    if (toScreen(part(active, "output:")))
        return {};
    const QString input = part(active, "input:");
    QString best;
    int bestPriority = -1;
    const QJsonObject profiles = card.value("profiles").toObject();
    for (auto it = profiles.begin(); it != profiles.end(); ++it) {
        const QJsonObject profile = it.value().toObject();
        if (!profile.value("available").toBool() || !toScreen(part(it.key(), "output:")))
            continue;                           // nothing plugged into it, or not a screen's
        if (active != "off" && part(it.key(), "input:") != input)
            continue;
        const int priority = profile.value("priority").toInt();
        if (priority > bestPriority) {
            best = it.key();
            bestPriority = priority;
        }
    }
    return best;
}

// The sound output of a screen that's plugged in: an HDMI or DisplayPort
// socket with something in it
QString screenSink(const QJsonArray &sinks)
{
    for (const QJsonValue &value : sinks) {
        const QJsonObject sink = value.toObject();
        for (const QJsonValue &port : sink.value("ports").toArray()) {
            const QJsonObject socket = port.toObject();
            if (toScreen(socket.value("name").toString()) && socket.value("availability").toString() == "available")
                return sink.value("name").toString();
        }
    }
    return {};
}

}

TvWatch::TvWatch(QObject *parent, const QString &drm, const QString &power, const QString &pactl)
    : QObject(parent)
    , m_drm(drm)
    , m_power(power)
    , m_pactl(pactl)
    , m_screens(screens(drm))
{
    connect(&m_timer, &QTimer::timeout, this, &TvWatch::look);
    m_timer.start(LookMs);
    QTimer::singleShot(0, this, &TvWatch::look);
}

QStringList TvWatch::screens(const QString &drm)
{
    QStringList list;
    for (const QString &port : connectors(drm)) {
        if (plugged(drm, port))
            list << port;
    }
    list.sort();
    return list;
}

QStringList TvWatch::emptyCards(const QString &drm)
{
    QStringList cards, inUse;
    const QStringList ports = connectors(drm);
    for (const QString &port : ports) {
        if (plugged(drm, port))
            inUse << port.section('-', 0, 0);               // "card1-HDMI-A-1" -> "card1"
    }
    for (const QString &port : ports) {
        const QString card = port.section('-', 0, 0);
        if (cards.contains(card) || inUse.contains(card))
            continue;                                       // showing a screen, so it's awake anyway
        const QString sleep = readText(drm + "/" + card + "/device/power/runtime_status");
        if (sleep == "active" || sleep == "suspended")
            cards << card;
    }
    return cards;
}

QStringList TvWatch::sleepingCards(const QString &drm)
{
    QStringList cards;
    for (const QString &card : emptyCards(drm)) {
        if (readText(drm + "/" + card + "/device/power/runtime_status") == "suspended")
            cards << card;
    }
    return cards;
}

void TvWatch::look()
{
    // On the charger, the cards a TV could be plugged into are kept awake;
    // on battery they sleep
    const Battery::Reading battery = Battery::read(m_power);
    if (!battery.present || battery.pluggedIn) {
        const QStringList asleep = sleepingCards(m_drm);
        for (const QString &card : emptyCards(m_drm))
            wake(card);
        if (!asleep.isEmpty())
            QTimer::singleShot(1500, this, &TvWatch::look);    // awake, it's found the TV by then
    }

    const QStringList now = screens(m_drm);
    if (now == m_screens)
        return;
    bool added = false;
    for (const QString &screen : now) {
        if (!m_screens.contains(screen)) {
            qInfo("TV: %s plugged in", qPrintable(screen));
            added = true;
        }
    }
    for (const QString &screen : std::as_const(m_screens)) {
        if (!now.contains(screen))
            qInfo("TV: %s unplugged", qPrintable(screen));
    }
    m_screens = now;
    emit screensChanged(now);

    if (added) {
        ++m_attempt;
        soundToScreen(SoundTries);
    } else if (now.isEmpty()) {
        soundBack();
    }
}

// Reading a card's PCI details wakes it for a few seconds, like lspci does,
// or keeps it awake a few seconds more. Waking takes up to a second or so, so
// it's done on a thread of its own: the dashboard, and the controller, carry
// on meanwhile.
void TvWatch::wake(const QString &card)
{
    if (!m_woken.contains(card)) {
        qInfo("TV: keeping %s awake while on the charger, so it notices a TV", qPrintable(card));
        m_woken << card;
    }
    std::shared_ptr<std::atomic_bool> &busy = m_waking[card];
    if (!busy)
        busy = std::make_shared<std::atomic_bool>(false);
    if (busy->exchange(true))
        return;                                 // still waking from last time
    const QString path = m_drm + "/" + card + "/device/config";
    std::thread([path, busy] {
        QFile details(path);
        if (details.open(QIODevice::ReadOnly))
            details.read(64);
        *busy = false;
    }).detach();
}

void TvWatch::soundToScreen(int triesLeft)
{
    if (m_pactl.isEmpty())
        return;

    // Its sound turned on, on a card that has it off
    const QJsonArray cards = QJsonDocument::fromJson(pactl({ "-f", "json", "list", "cards" })).array();
    for (const QJsonValue &value : cards) {
        const QJsonObject card = value.toObject();
        const QString profile = screenProfile(card);
        if (profile.isEmpty())
            continue;
        const QString name = card.value("name").toString();
        if (!m_profileBefore.contains(name))
            m_profileBefore.insert(name, card.value("active_profile").toString());
        qInfo("TV: turning on the screen's sound (%s on %s)", qPrintable(profile), qPrintable(name));
        pactl({ "set-card-profile", name, profile });
    }

    // Then sound to it
    const QString sink = screenSink(QJsonDocument::fromJson(pactl({ "-f", "json", "list", "sinks" })).array());
    if (sink.isEmpty()) {
        if (triesLeft > 0) {
            const int attempt = m_attempt;
            QTimer::singleShot(1000, this, [this, attempt, triesLeft] {
                if (attempt == m_attempt)
                    soundToScreen(triesLeft - 1);
            });
        } else {
            qInfo("TV: the screen has no sound output, so sound stays where it is");
        }
        return;
    }
    const QString current = QJsonDocument::fromJson(pactl({ "-f", "json", "info" })).object()
                                .value("default_sink_name").toString();
    if (sink == current)
        return;
    if (m_soundBefore.isEmpty())
        m_soundBefore = current;
    qInfo("TV: sound to %s", qPrintable(sink));
    pactl({ "set-default-sink", sink });
}

// Unplugged: sound back where it was
void TvWatch::soundBack()
{
    ++m_attempt;                                // stops any tries still going
    for (auto it = m_profileBefore.cbegin(); it != m_profileBefore.cend(); ++it)
        pactl({ "set-card-profile", it.key(), it.value() });
    const bool profiles = !m_profileBefore.isEmpty();
    m_profileBefore.clear();

    if (m_soundBefore.isEmpty())
        return;
    const QString before = m_soundBefore;
    m_soundBefore.clear();
    qInfo("TV: sound back to %s", qPrintable(before));
    // A card that's just been switched back takes a moment to bring its outputs back
    QTimer::singleShot(profiles ? 500 : 0, this, [this, before] { pactl({ "set-default-sink", before }); });
}

QByteArray TvWatch::pactl(const QStringList &arguments) const
{
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LC_ALL", "C");
    process.setProcessEnvironment(environment);
    process.start(m_pactl, arguments);
    if (!process.waitForFinished(1500)) {
        process.kill();                         // the sound server isn't answering
        process.waitForFinished(200);
        return {};
    }
    if (process.exitCode() != 0)
        return {};
    return process.readAllStandardOutput();
}