#include "audiosettings.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

AudioSettings::AudioSettings(QObject *parent)
    : QObject(parent)
    , m_pactl(QStandardPaths::findExecutable("pactl"))
{
    m_refreshSoon.setSingleShot(true);
    m_refreshSoon.setInterval(150);
    connect(&m_refreshSoon, &QTimer::timeout, this, &AudioSettings::refresh);
    refresh();
    listen();
}

AudioSettings::~AudioSettings()
{
    if (m_events) {
        m_events->disconnect(this);
        m_events->kill();
        m_events->waitForFinished(500);
    }
}

// Run pactl, and hand what it printed to done
void AudioSettings::run(const QStringList &arguments, std::function<void(const QByteArray &)> done)
{
    if (m_pactl.isEmpty())
        return;
    auto *process = new QProcess(this);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LC_ALL", "C");
    process->setProcessEnvironment(environment);
    connect(process, &QProcess::finished, this, [process, done](int exitCode) {
        if (done && exitCode == 0)
            done(process->readAllStandardOutput());
        process->deleteLater();
    });
    process->start(m_pactl, arguments);
}

// Which output is the default, then every output and its volume, then
// whether the dashboard's own sound is still connected to one
void AudioSettings::refresh()
{
    run({ "-f", "json", "info" }, [this](const QByteArray &info) {
        const QString current = QJsonDocument::fromJson(info).object().value("default_sink_name").toString();
        run({ "-f", "json", "list", "sinks" }, [this, current](const QByteArray &sinks) {
            readOutputs(sinks, current);
            run({ "-f", "json", "list", "sink-inputs" }, [this](const QByteArray &streams) {
                readStreams(streams);
            });
        });
    });
}

void AudioSettings::readOutputs(const QByteArray &json, const QString &current)
{
    const QJsonArray sinks = QJsonDocument::fromJson(json).array();
    QVariantList outputs;
    for (const QJsonValue &value : sinks) {
        const QJsonObject sink = value.toObject();
        const QString name = sink.value("name").toString();

        // Unplugged: it has sockets, and nothing is in any of them
        const QJsonArray ports = sink.value("ports").toArray();
        bool unplugged = !ports.isEmpty();
        for (const QJsonValue &port : ports) {
            if (port.toObject().value("availability").toString() != "not available")
                unplugged = false;
        }

        outputs << QVariantMap {
            { "name", name },
            { "description", sink.value("description").toString() },
            { "unplugged", unplugged },
            { "current", name == current },
            };

        if (name == current) {
            // Each channel has its own volume ("55%"); show the average
            const QJsonObject channels = sink.value("volume").toObject();
            int total = 0;
            for (const QJsonValue &channel : channels)
                total += channel.toObject().value("value_percent").toString().chopped(1).toInt();
            m_volume = channels.isEmpty() ? 0 : qRound(double(total) / channels.size());
            m_muted = sink.value("mute").toBool();
        }
    }
    m_outputs = outputs;
    m_output = current;
    m_available = true;
    emit changed();
}

// Every sound playing: Qt names the dashboard's after it ("ReDash360"). One
// that's cut off has no output, and pactl shows its output as 4294967295
void AudioSettings::readStreams(const QByteArray &json)
{
    const QString ours = QCoreApplication::applicationName();
    bool cutOff = false;
    const QJsonArray streams = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &value : streams) {
        const QJsonObject stream = value.toObject();
        const QJsonObject properties = stream.value("properties").toObject();
        if (properties.value("media.name").toString() != ours)
            continue;
        const qint64 sink = stream.value("sink").toInteger(-1);
        if (sink < 0 || sink == 4294967295)
            cutOff = true;

        // Qt 6.12 plays the dashboard's sounds as notification sounds, so
        // the PC's Notification Sounds level and mute (Plasma's volume has a
        // slider for it) apply to them as well, and come back every time Qt
        // starts its sound. The dashboard has its own Sound Effects Volume,
        // so its sound goes back to full
        const QString index = QString::number(stream.value("index").toInteger());
        const bool muted = stream.value("mute").toBool();
        int lowest = 100;
        const QJsonObject channels = stream.value("volume").toObject();
        for (const QJsonValue &channel : channels)
            lowest = qMin(lowest, channel.toObject().value("value_percent").toString().chopped(1).toInt());
        if (muted || lowest < 100) {
            qInfo("Sounds: the PC had the dashboard's sound %s (Notification Sounds), turning it back up",
                  muted ? "muted" : qPrintable(QString::number(lowest) + "%"));
            if (muted)
                run({ "set-sink-input-mute", index, "0" });
            if (lowest < 100)
                run({ "set-sink-input-volume", index, "100%" });
        }
    }

    if (!cutOff) {
        m_cutOffLooks = 0;
        if (m_soundCutOff) {
            m_soundCutOff = false;
            emit changed();
        }
        return;
    }

    // A sound that's only just starting isn't connected yet either, so only
    // believe it after a second look, a second later
    if (++m_cutOffLooks == 1) {
        QTimer::singleShot(1000, this, &AudioSettings::refresh);
        return;
    }
    if (!m_soundCutOff) {
        qInfo("Sounds: PipeWire cut the dashboard's sound off from every output");
        m_soundCutOff = true;
        emit changed();
    }
}

void AudioSettings::setVolume(int percent)
{
    percent = qBound(0, percent, 100);
    if (m_muted && percent > m_volume)
        setMuted(false);                        // turning it up turns the sound back on
    m_volume = percent;
    emit changed();
    run({ "set-sink-volume", "@DEFAULT_SINK@", QString::number(percent) + "%" });
}

void AudioSettings::setMuted(bool muted)
{
    m_muted = muted;
    emit changed();
    run({ "set-sink-mute", "@DEFAULT_SINK@", muted ? "1" : "0" });
}

void AudioSettings::setOutput(const QString &name)
{
    run({ "set-default-sink", name }, [this](const QByteArray &) { refresh(); });
}

void AudioSettings::setWatching(bool watching)
{
    if (watching == m_watching)
        return;
    m_watching = watching;
    emit watchingChanged();
    if (watching)
        refresh();
}

// "pactl subscribe" prints a line for every change ("Event 'change' on sink #56").
// It runs all the time, so the dashboard's sound can follow the default
// output and notice being cut off. Away from Display & Sound it only looks
// again when the default output changes or an output comes or goes, not each
// time a sound plays
void AudioSettings::listen()
{
    if (m_pactl.isEmpty())
        return;
    if (!m_events) {
        m_events = new QProcess(this);
        connect(m_events, &QProcess::started, this, [this] {
            m_listening.start();
            m_refreshSoon.start();              // it may have changed while nobody listened
        });
        connect(m_events, &QProcess::readyReadStandardOutput, this, [this] {
            const QList<QByteArray> lines = m_events->readAllStandardOutput().split('\n');
            for (const QByteArray &line : lines) {
                const bool outputCameOrWent = line.contains(" on sink #")
                && (line.contains("'new'") || line.contains("'remove'"));
                if (line.contains(" on server") || outputCameOrWent
                    || (m_watching && line.contains("sink"))) {
                    m_refreshSoon.start();
                    break;
                }
            }
        });
        // The sound server restarted (or isn't up yet): listen again. If it
        // keeps stopping straight away, wait longer each time, up to 30 seconds
        connect(m_events, &QProcess::finished, this, [this] {
            if (m_listening.isValid() && m_listening.elapsed() > 10000)
                m_listenAgainMs = 2000;
            else
                m_listenAgainMs = qMin(m_listenAgainMs * 2, 30000);
            m_listening.invalidate();
            QTimer::singleShot(m_listenAgainMs, this, &AudioSettings::listen);
        });
        connect(m_events, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                QTimer::singleShot(30000, this, &AudioSettings::listen);
        });
    }
    if (m_events->state() == QProcess::NotRunning)
        m_events->start(m_pactl, { "subscribe" });
}