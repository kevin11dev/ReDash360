#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QProcess;

// Your own add-ons, next to the ones that come with ReDash360: ones only you
// should have, like a program of your own. They're listed in
// ~/.local/share/ReDash360/addons.json, which is yours alone: it isn't part
// of ReDash360, so nobody else gets them and updates leave it be.
//
// A list of add-ons written the way AddOnsScreen.qml's are, with "find" as
// text, plus how Get installs it: an "install" shell command, or a list of
// lines run as one script (sh, in your home folder). Without one, Get opens
// its "site". "from" says where Get gets it from ("GitHub").
//
//   [{ "group": "Tools", "name": "My Tool", "about": "One line", "text": "More",
//      "find": "mytool", "icon": "mytool", "from": "GitHub",
//      "install": ["first line", "second line"] }]
class OwnAddOns : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Yours, as listed in addons.json; [] without one
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)

    // Why addons.json couldn't be read ("" if it could, or there isn't one)
    Q_PROPERTY(QString problem READ problem NOTIFY listChanged)

    // Getting one: "" (nothing yet), "working", "done" or "failed"; which one;
    // and what went wrong if it didn't work
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit OwnAddOns(QObject *parent = nullptr, const QString &file = {});

    QVariantList list() const { return m_list; }
    QString problem() const { return m_problem; }
    QString state() const { return m_state; }
    QString name() const { return m_name; }
    QString error() const { return m_error; }

    // Read addons.json again (the Add-ons screen does each time it opens)
    Q_INVOKABLE void reload();

    // Get one: run its install command, in the background
    Q_INVOKABLE void install(const QString &name);

    // The shell that runs install commands (another one for testing)
    QString shell = "sh";

signals:
    void listChanged();
    void changed();
    void finished(bool installed);

private:
    void finish(bool installed, const QString &error = {});

    QString m_file;
    QVariantList m_list;
    QString m_problem;
    QString m_state;
    QString m_name;
    QString m_error;
    QProcess *m_process = nullptr;
};