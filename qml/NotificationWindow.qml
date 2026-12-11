import QtQuick
import QtQuick.Window

// Where notifications show (Notifications.show()): a see-through strip at the
// bottom of the screen, over everything, games included. It never takes the
// controller, the keyboard or the mouse, and it's only there while one is
// showing, so games run as normal the rest of the time. A window of its own,
// next to the dashboard's (main.cpp opens it).
Window {
    id: strip
    objectName: "notificationWindow"
    transientParent: null
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visible: false

    // Laid out for a 1080p screen, then scaled to this one: 760 x 220, with
    // the notification 95 up from the bottom, where the 360 put it
    readonly property real zoom: Screen.height > 0 ? Screen.height / 1080 : 1
    width: Math.ceil(760 * zoom)
    height: Math.ceil(220 * zoom)

    // Without the Wayland overlay layer (main.cpp), placed by hand: bottom centre
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + Screen.height - height

    property var waiting: []                    // notifications waiting their turn
    property var pending: null                  // the one whose picture is downloading
    property bool busy: false
    property real shownAt: 0                    // for the log: how long it was up

    Connections {
        target: Notifications
        function onPosted(note) {
            strip.waiting.push(note)
            if (!strip.busy)
                strip.showNext()
        }
    }

    // A Steam achievement you've just unlocked
    Connections {
        target: Achievements
        function onUnlocked(achievement) {
            if (Preferences.achievementNotifications)
                Notifications.show({ title: "Achievement unlocked", text: achievement.name || achievement.game,
                                     icon: achievement.icon, glyph: "trophy", sound: "achievement" })
        }
    }

    // Bluetooth headphones, a controller and the rest coming and going, like
    // the 360 said so: anywhere, over games too (BluetoothScreen.qml's icons)
    Connections {
        target: Bluetooth
        function onConnected(name, kind) { strip.bluetoothNote(name, kind, " connected") }
        function onDisconnected(name, kind) { strip.bluetoothNote(name, kind, " disconnected") }
    }

    function bluetoothNote(name, kind, what) {
        const word = { headset: "Headset", speaker: "Speaker", controller: "Controller", keyboard: "Keyboard",
                       mouse: "Mouse", phone: "Phone", computer: "Computer" }[kind] || "Bluetooth device"
        const glyph = { headset: "headset", speaker: "volume", controller: "controller" }[kind] || "bluetooth"
        Notifications.show({ title: word + what, text: name, glyph: glyph })
    }

    // A phone's controller connected or went (Settings > Controllers). This is
    // also what starts phone controllers when ReDash360 starts, if they're on
    Connections {
        target: PhoneControllers
        function onPhoneConnected(name) {
            Notifications.show({ title: "Phone controller connected", text: name, glyph: "phonepad" })
        }
        function onPhoneDisconnected(name) {
            Notifications.show({ title: "Phone controller disconnected", text: name, glyph: "phonepad" })
        }
    }

    // A Steam game's graphics card or MangoHud is going into Steam, which
    // restarts for it first (Launcher.restartSteam()): that takes a moment
    Connections {
        target: Launcher
        function onSteamRestarting() {
            Notifications.show({ title: "Restarting Steam", text: "For the game's new settings", glyph: "gear" })
        }
    }

    function showNext() {
        if (waiting.length === 0) {
            busy = false
            visible = false
            return
        }
        busy = true
        visible = true
        pending = waiting.shift()
        // Its picture first (from the web, often), so it pops up with it, not
        // a moment later; at most a second and a half
        preload.source = pending.icon || ""
        if (preload.status !== Image.Loading)
            begin()
        else
            pictureWait.restart()
    }

    function begin() {
        if (!pending)
            return
        const note = pending
        pending = null
        pictureWait.stop()
        console.info("Notification:", note.title || "", "-", note.text || "")
        shownAt = Date.now()
        toast.show(note)
        const sound = note.sound || "notification"
        Sounds.play(Sounds.has(sound) ? sound : "notification")
    }

    Image {
        id: preload
        visible: false
        asynchronous: true
        sourceSize: Qt.size(64, 64)
        onStatusChanged: if (status !== Image.Loading) strip.begin()
    }

    Timer {
        id: pictureWait
        interval: 1500
        onTriggered: strip.begin()
    }

    Timer {                                     // a moment between one and the next
        id: gap
        interval: 250
        onTriggered: strip.showNext()
    }

    Notification {
        id: toast
        transformOrigin: Item.TopLeft
        scale: strip.zoom
        x: (760 - width) / 2 * strip.zoom
        y: (220 - 95 - height) * strip.zoom
        onFinished: {
            console.info("Notification: gone after", Date.now() - strip.shownAt, "ms")
            gap.restart()
        }
    }
}