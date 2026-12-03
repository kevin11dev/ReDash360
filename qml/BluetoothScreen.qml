import QtQuick

// Settings > Bluetooth: your Bluetooth headphones, speakers and controllers.
// Turn Bluetooth on or off, connect or disconnect the ones you've paired (A),
// forget one (Y), or Add a Device: it looks for devices nearby, and A pairs
// and connects the one you pick, with nothing to type. Headphones and
// speakers get all the sound while they're connected (Bluetooth.qml's C++ side).
FocusScope {
    id: bluetoothScreen
    visible: false

    property Item returnFocusTo: null

    // "list": Bluetooth and your devices; "add": the ones nearby
    property string view: "list"

    // The one being paired from Add a Device: once it's in, back to your devices
    property string pairing: ""

    // The rows: Bluetooth on or off, your devices, Add a Device; or the ones nearby
    readonly property var rows: view === "add"
        ? Bluetooth.devices.filter(d => !d.paired)
        : [{ row: "power" }].concat(Bluetooth.powered ? Bluetooth.devices.filter(d => d.paired) : [])
                             .concat(Bluetooth.powered ? [{ row: "add" }] : [])
    readonly property var current: rows[list.currentIndex] || ({})

    // Stays on the same row while the list changes underneath it
    property string currentKey: ""
    function keyOf(row) { return row ? (row.row || row.address || "") : "" }
    onRowsChanged: {
        const index = rows.findIndex(row => keyOf(row) === currentKey)
        list.currentIndex = index >= 0 ? index : Math.min(list.currentIndex, rows.length - 1)
    }

    function open() {
        returnFocusTo = Window.activeFocusItem
        view = "list"
        pairing = ""
        currentKey = ""
        list.currentIndex = 0
        visible = true
        list.forceActiveFocus()
        panelAnimation.restart()
    }

    function close() {
        Bluetooth.stopScan()
        visible = false
        if (returnFocusTo)
            returnFocusTo.forceActiveFocus()
    }

    function back() {
        if (view === "add") {
            Bluetooth.stopScan()
            view = "list"
            pairing = ""
            list.currentIndex = Math.max(0, rows.findIndex(row => row.row === "add"))
            list.forceActiveFocus()
            panelAnimation.restart()
        } else {
            close()
        }
    }

    function activate(row) {
        if (!row || (!row.row && !row.address))
            return
        if (row.row === "power") {
            if (Bluetooth.available)
                Bluetooth.setPowered(!Bluetooth.powered)
        } else if (row.row === "add") {
            view = "add"
            currentKey = ""
            list.currentIndex = 0
            Bluetooth.startScan()
            panelAnimation.restart()
        } else if (Bluetooth.busy !== "") {
            return                              // one at a time
        } else if (!row.paired) {
            pairing = row.address
            Bluetooth.connectDevice(row.address)
        } else if (row.connected) {
            Bluetooth.disconnectDevice(row.address)
        } else {
            Bluetooth.connectDevice(row.address)
        }
    }

    // Y: forget one of yours, or look again for ones nearby
    function secondary(row) {
        if (view === "add")
            Bluetooth.startScan()
        else if (row && row.paired)
            forgetCard.ask(row)
    }

    // Paired from Add a Device: back to your devices, on it
    Connections {
        target: Bluetooth
        function onChanged() {
            if (bluetoothScreen.view !== "add" || bluetoothScreen.pairing === "")
                return
            const device = Bluetooth.devices.find(d => d.address === bluetoothScreen.pairing)
            if (device && device.paired) {
                bluetoothScreen.view = "list"
                bluetoothScreen.currentKey = device.address
                bluetoothScreen.pairing = ""
                list.forceActiveFocus()
                panelAnimation.restart()
            }
        }
        function onFailed(name, why) {
            bluetoothScreen.pairing = ""
            if (bluetoothScreen.visible)
                failCard.show(name, why)
        }
    }

    // Connected and disconnected, like the 360 said so: anywhere, over games too
    Connections {
        target: Bluetooth
        function onConnected(name, kind) {
            Notifications.show({ title: bluetoothScreen.kindWord(kind) + " connected", text: name,
                                 glyph: bluetoothScreen.iconOf(kind) })
        }
        function onDisconnected(name, kind) {
            Notifications.show({ title: bluetoothScreen.kindWord(kind) + " disconnected", text: name,
                                 glyph: bluetoothScreen.iconOf(kind) })
        }
    }

    function kindWord(kind) {
        return { headset: "Headset", speaker: "Speaker", controller: "Controller", keyboard: "Keyboard",
                 mouse: "Mouse", phone: "Phone", computer: "Computer" }[kind] || "Bluetooth device"
    }

    function iconOf(kind) {
        return { headset: "headset", speaker: "volume", controller: "controller" }[kind] || "bluetooth"
    }

    // The 360's battery bars from a percentage
    function batteryLevel(percent) {
        return percent < 0 ? "" : percent >= 60 ? "full" : percent >= 30 ? "medium" : percent >= 10 ? "low" : "empty"
    }

    // What a row says on the right
    function status(row) {
        if (row.row === "power")
            return !Bluetooth.available ? "Not Available" : Bluetooth.powered ? "On" : "Off"
        if (row.row === "add")
            return ""
        if (Bluetooth.busy === row.address)
            return row.paired ? "Connecting…" : "Pairing…"
        if (!row.paired)
            return ""
        return row.connected ? "Connected" : "Not Connected"
    }

    // What the panel on the right says
    function about(row) {
        if (row.row === "power")
            return Bluetooth.problem !== "" ? Bluetooth.problem
                 : "Your Bluetooth headphones, speakers and controllers connect while it's on. "
                   + "Headphones and speakers play all the sound while they're connected."
        if (row.row === "add" || view === "add")
            return "Put your headphones, speaker or controller in pairing mode, usually by holding its "
                   + "power or Bluetooth button until a light flashes. Then choose it here."
        if (row.kind === "headset" || row.kind === "speaker")
            return row.connected ? "All the sound plays through it. Disconnect it, or turn it off, "
                                   + "and sound goes back to where it was."
                                 : "Connect it, or just turn it on, and all the sound plays through it."
        if (row.kind === "controller")
            return row.connected ? "Connected. Settings > Controllers shows its player number and lets you test it."
                                 : "Turn it on and it connects by itself, or connect it here."
        return row.connected ? "Connected." : "Not connected. Turn it on, or connect it here."
    }

    Keys.onEscapePressed: back()

    // Stops the mouse reaching the dashboard underneath
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
    }

    Text {
        x: 142
        anchors.verticalCenter: parent.top
        anchors.verticalCenterOffset: 120
        text: bluetoothScreen.view === "add" ? "Add a Device" : "Bluetooth"
        color: "white"
        font.pixelSize: 50
    }

    Item {
        id: panel
        x: 300; y: 171
        width: 1320; height: 719

        Rectangle {
            width: 760; height: parent.height
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#F4FBFA" }
                GradientStop { position: 1.0; color: "#D5DFE0" }
            }

            ListView {
                id: list
                width: parent.width
                height: Math.min(count, Math.floor(parent.height / 70)) * 70   // whole rows; more scroll
                clip: true
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: bluetoothScreen.rows
                onCurrentIndexChanged: if (activeFocus) bluetoothScreen.currentKey = bluetoothScreen.keyOf(bluetoothScreen.rows[currentIndex])
                onActiveFocusChanged: if (activeFocus) bluetoothScreen.currentKey = bluetoothScreen.keyOf(bluetoothScreen.rows[currentIndex])

                delegate: DeviceRow {}

                Keys.onReturnPressed: bluetoothScreen.activate(bluetoothScreen.current)
                Keys.onEnterPressed: bluetoothScreen.activate(bluetoothScreen.current)
                Keys.onPressed: (event) => {
                    if (event.key === Qt.Key_Y) {
                        bluetoothScreen.secondary(bluetoothScreen.current)
                        event.accepted = true
                    }
                }
            }

            // Add a Device, before anything shows up
            Column {
                x: 45; y: 40
                width: parent.width - 90
                spacing: 14
                visible: bluetoothScreen.view === "add" && list.count === 0
                Text {
                    width: parent.width
                    text: Bluetooth.scanning ? "Looking for devices…" : "No devices found"
                    color: "#222222"
                    font.pixelSize: 36
                }
                Text {
                    width: parent.width
                    text: Bluetooth.scanning ? "Put yours in pairing mode, and it shows up here."
                                             : "Put yours in pairing mode, then press Y to look again."
                    color: "#5A6064"
                    font.pixelSize: 28
                    wrapMode: Text.Wrap
                }
            }

            // Still looking, under the ones found so far
            Text {
                x: 45
                y: list.height + 20
                visible: bluetoothScreen.view === "add" && list.count > 0 && Bluetooth.scanning
                text: "Looking for more…"
                color: "#5A6064"
                font.pixelSize: 26
            }
        }

        // ---- About the row you're on ----
        Rectangle {
            x: 760
            width: 560; height: parent.height
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#C3C9CD" }
                GradientStop { position: 1.0; color: "#9EA6AA" }
            }

            readonly property var row: bluetoothScreen.current

            TileIcon {
                x: 40; y: 40
                width: 96; height: 96
                name: parent.row.row === "add" ? "plus"
                    : parent.row.row === "power" || bluetoothScreen.view === "add" && !parent.row.address ? "bluetooth"
                    : bluetoothScreen.iconOf(parent.row.kind)
                color: "#2E3336"
            }
            Text {
                x: 40; y: 170
                width: parent.width - 80
                text: parent.row.row === "power" ? "Bluetooth"
                    : parent.row.row === "add" ? "Add a Device"
                    : parent.row.name || (bluetoothScreen.view === "add" ? "Add a Device" : "")
                color: "#2E3336"
                font.pixelSize: 36
                elide: Text.ElideRight
            }
            Text {
                x: 40; y: 226
                width: parent.width - 80
                text: bluetoothScreen.about(parent.row)
                color: "#3A4044"
                font.pixelSize: 28
                wrapMode: Text.Wrap
            }

            // Its battery, when it says
            Row {
                x: 40
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 40
                spacing: 14
                visible: (parent.row.battery || -1) >= 0 && parent.row.connected === true
                BatteryIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    level: bluetoothScreen.batteryLevel(parent.parent.row.battery || -1)
                    color: "#2E3336"
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: (parent.parent.row.battery || 0) + "%"
                    color: "#2E3336"
                    font.pixelSize: 28
                }
            }
        }

        // Like the 360's lists: the panel grows out of the middle
        ParallelAnimation {
            id: panelAnimation
            NumberAnimation { target: panel; property: "scale"; from: 0.45; to: 1; duration: 250; easing.type: Easing.OutCubic }
            NumberAnimation { target: panel; property: "opacity"; from: 0.35; to: 1; duration: 250 }
        }
    }

    Row {
        x: 138; y: 973
        spacing: 30
        readonly property var row: bluetoothScreen.current
        ButtonHint {
            button: "A"
            label: parent.row.row === "power" ? (Bluetooth.powered ? "Turn Off" : "Turn On")
                 : parent.row.row === "add" ? "Select"
                 : !parent.row.paired ? "Pair"
                 : parent.row.connected ? "Disconnect" : "Connect"
            visible: (parent.row.row !== undefined || parent.row.address !== undefined)
                     && (parent.row.row !== "power" || Bluetooth.available)
                     && (parent.row.row !== undefined || Bluetooth.busy === "")
        }
        ButtonHint { button: "B"; label: "Back" }
        ButtonHint {
            button: "Y"
            label: bluetoothScreen.view === "add" ? "Look Again" : "Forget"
            visible: bluetoothScreen.view === "add" ? !Bluetooth.scanning : parent.row.paired === true
        }
    }

    // Y on one of yours
    MessageCard {
        id: forgetCard
        anchors.fill: parent
        property var device: ({})
        function ask(row) {
            device = row
            open()
        }
        icon: "?"
        title: "Forget " + (device.name || "") + "?"
        message: "It's unpaired from this PC. To use it again, pair it again with Add a Device."
        defaultIndex: 1                         // Cancel first, to be safe
        options: [
            { label: "Forget", run: () => Bluetooth.forget(forgetCard.device.address) },
            { label: "Cancel", run: () => {} }
        ]
    }

    // Something didn't work
    MessageCard {
        id: failCard
        anchors.fill: parent
        function show(name, why) {
            title = "Couldn't Connect " + name
            message = why
            open()
        }
        icon: "!"
        defaultIndex: 0
        options: [{ label: "OK", run: () => {} }]
    }

    // ---- Pieces ----------------------------------------------------------------

    // A row: Bluetooth on or off, one of your devices, Add a Device, or one nearby
    component DeviceRow: Rectangle {
        id: row
        required property int index
        required property var modelData
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus
        readonly property color ink: selected ? "white" : "#222222"

        width: ListView.view.width
        height: 70
        color: selected ? "#008E00" : "transparent"

        TileIcon {
            x: 30
            anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36
            name: row.modelData.row === "power" ? "bluetooth"
                : row.modelData.row === "add" ? "plus"
                : bluetoothScreen.iconOf(row.modelData.kind)
            color: row.ink
        }
        Text {
            x: 90
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - value.width - 70
            text: row.modelData.row === "power" ? "Bluetooth"
                : row.modelData.row === "add" ? "Add a Device"
                : row.modelData.name
            color: row.ink
            font.pixelSize: 36
            elide: Text.ElideRight
        }
        Text {
            id: value
            anchors.right: parent.right
            anchors.rightMargin: 45
            anchors.verticalCenter: parent.verticalCenter
            text: bluetoothScreen.status(row.modelData)
            color: row.selected ? "white" : row.modelData.connected ? "#107C10" : "#5A6064"
            font.pixelSize: 30
        }

        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !row.selected && row.ListView.view.currentIndex !== row.index + 1
            Rectangle { width: parent.width; height: 1; color: "#8E979A" }
            Rectangle { width: parent.width; height: 1; color: "#C4CCCF" }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: if (Pointer.active) row.ListView.view.currentIndex = row.index
            onClicked: {
                row.ListView.view.currentIndex = row.index
                bluetoothScreen.activate(row.modelData)
            }
        }
    }
}