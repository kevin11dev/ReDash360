#include "ownaddons.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

namespace {

constexpr int GiveUpAfterMs = 15 * 60 * 1000;   // a download that's stuck

// The last thing it said: usually what went wrong
QString lastLine(const QString &output)
{
    const QStringList lines = output.split('\n', Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        const QString line = it->trimmed();
        if (!line.isEmpty())
            return line;
    }
    return {};
}

}

OwnAddOns::OwnAddOns(QObject *parent, const QString &file)
    : QObject(parent)
    , m_file(file.isEmpty()
                 ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/ReDash360/addons.json"
                 : file)
{
    reload();
}

void OwnAddOns::reload()
{
    QVariantList list;
    QString problem;
    QFile file(m_file);
    if (file.exists()) {
        QJsonParseError parseError;
        const QJsonDocument json = file.open(QIODevice::ReadOnly)
                                       ? QJsonDocument::fromJson(file.readAll(), &parseError)
                                       : QJsonDocument();
        if (!file.isOpen())
            problem = "addons.json can't be opened";
        else if (parseError.error != QJsonParseError::NoError)
            problem = QString("addons.json isn't quite right (%1, at character %2)")
                          .arg(parseError.errorString()).arg(parseError.offset);
        else if (!json.isArray())
            problem = "addons.json should be a list: [ ... ]";

        for (const QJsonValue &value : json.array()) {
            QVariantMap addOn = value.toObject().toVariantMap();
            if (addOn.value("name").toString().isEmpty())
                continue;                       // every add-on needs a name
            const QVariant install = addOn.value("install");
            if (install.typeId() == QMetaType::QVariantList)
                addOn.insert("install", install.toStringList().join('\n'));   // lines: one script
            list << addOn;
        }
    }
    if (!problem.isEmpty())
        qWarning("Add-ons: %s", qPrintable(problem));
    if (list != m_list || problem != m_problem) {
        m_list = list;
        m_problem = problem;
        emit listChanged();
    }
}

void OwnAddOns::install(const QString &name)
{
    if (m_state == "working")
        return;                                 // one at a time
    QString script;
    for (const QVariant &addOn : std::as_const(m_list)) {
        if (addOn.toMap().value("name").toString() == name)
            script = addOn.toMap().value("install").toString();
    }
    if (script.trimmed().isEmpty())
        return;

    m_name = name;
    m_error.clear();
    m_state = "working";
    emit changed();
    qInfo("Add-ons: getting %s", qPrintable(name));

    m_process = new QProcess(this);
    m_process->setWorkingDirectory(QDir::homePath());
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    QProcess *process = m_process;
    QTimer::singleShot(GiveUpAfterMs, process, [process] { process->kill(); });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        const QString output = QString::fromUtf8(process->readAll());
        process->deleteLater();
        m_process = nullptr;
        if (status == QProcess::NormalExit && code == 0) {
            finish(true);
            return;
        }
        qWarning("Add-ons: getting %s didn't work:\n%s", qPrintable(m_name), qPrintable(output.right(2000)));
        const QString said = lastLine(output);
        finish(false, status != QProcess::NormalExit ? "It stopped before it was done."
                      : said.isEmpty() ? QString("It stopped with code %1.").arg(code)
                                                     : said);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;                             // the rest end in finished() too
        process->deleteLater();
        m_process = nullptr;
        finish(false, shell + " couldn't be started.");
    });
    process->start(shell, { "-c", script });
}

void OwnAddOns::finish(bool installed, const QString &error)
{
    m_state = installed ? "done" : "failed";
    m_error = error;
    if (installed)
        qInfo("Add-ons: %s is installed", qPrintable(m_name));
    emit changed();
    emit finished(installed);
}