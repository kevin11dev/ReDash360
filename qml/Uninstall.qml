import QtQuick

// Uninstalling an app from the dashboard (My Apps, Add-ons): asks first,
// takes your password for a normal package, then says how it went. It goes
// from your pins too.
//
//   Uninstall { id: uninstall; anchors.fill: parent }
//   uninstall.start(app)          // {name, command, icon, file}
Item {
    id: flow

    property var app: ({})
    property var how: ({})              // Uninstaller.check(): {kind, id, password} or {kind: "", why}
    property bool mine: false           // started here (My Apps and Add-ons each have one)

    signal uninstalled(var app)

    function start(chosen) {
        app = chosen
        how = Uninstaller.check(chosen.file || "")
        if (how.kind === "")
            cantCard.open()
        else
            askCard.open()
    }

    function askPassword() {
        keyboard.open({ title: "Password", password: true, maxLength: 128, doneLabel: "Uninstall",
                        prompt: "Enter your password to uninstall " + app.name + ". It's only used for this, and isn't saved.",
                        done: password => { if (password !== "") flow.begin(password) } })
    }

    function begin(password) {
        mine = true
        Uninstaller.uninstall(app.file, app.name, password)
        progressCard.open()
    }

    Connections {
        target: Uninstaller
        function onFinished(done) {
            if (!flow.mine)
                return
            flow.mine = false
            if (done) {
                if (Pins.isPinned(flow.app.command))
                    Pins.toggle({ kind: "app", name: flow.app.name, command: flow.app.command, icon: flow.app.icon })
                AppLibrary.refresh()
                flow.uninstalled(flow.app)
            }
            if (!progressCard.visible)
                progressCard.open()             // hidden while it worked: how it went
        }
    }

    MessageCard {
        id: askCard
        anchors.fill: parent
        icon: "!"
        title: "Uninstall " + flow.app.name + "?"
        message: flow.how.kind === "flatpak"
                 ? flow.app.name + " is removed with its settings and saved data, and anything it brought with it that nothing else uses."
                 : flow.app.name + " is removed with anything it brought with it that nothing else uses. "
                   + "It needs your password. Its settings in your home folder are kept."
        defaultIndex: 1                         // Cancel first, to be safe
        options: [
            { label: "Uninstall", run: () => flow.how.password ? flow.askPassword() : flow.begin("") },
            { label: "Cancel", run: () => {} }
        ]
    }

    MessageCard {
        id: cantCard
        anchors.fill: parent
        icon: "!"
        title: "Can't Uninstall " + flow.app.name
        message: flow.how.why || ""
        defaultIndex: 0
        options: [{ label: "OK", run: () => {} }]
    }

    MessageCard {
        id: progressCard
        anchors.fill: parent
        readonly property string now: Uninstaller.state
        readonly property bool wrongPassword: now === "failed" && Uninstaller.error.startsWith("That password")
        icon: now === "done" ? "✓" : now === "failed" ? "!" : "…"
        title: now === "done" ? "Uninstalled" : now === "failed" ? "Couldn't Uninstall" : "Uninstalling"
        message: now === "done" ? flow.app.name + " has been uninstalled."
                 : now === "failed" ? Uninstaller.error
                 : "Uninstalling " + flow.app.name + ". This only takes a moment."
        defaultIndex: 0
        options: now === "working" ? [{ label: "Hide", run: () => {} }]
                 : wrongPassword ? [{ label: "Try Again", run: () => flow.askPassword() }, { label: "Back", run: () => {} }]
                 : [{ label: "OK", run: () => {} }]
    }

    Keyboard {
        id: keyboard
        anchors.fill: parent
    }
}