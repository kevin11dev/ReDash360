import QtQuick

// Settings > Controllers: every connected controller with its player number
// and battery. Pick one to test it (a live picture of the controller that
// lights up every button and moves with the sticks and triggers, to spot
// stick drift), make it vibrate, or turn it off. At the bottom, Phone as
// Controller: a controller your phone sits in (like a GameSir X5 Lite) plays
// here over Wi-Fi (PhoneControllers, phonecontrollers.cpp).
FocusScope {
    id: controllersScreen
    visible: false

    property Item returnFocusTo: null

    // "list", "pad" (one controller), "test" or "phone" (Phone as Controller)
    property string view: "list"
    property int padId: -1
    readonly property var pad: Gamepad.controllers.find(c => c.id === padId) || null

    // "xbox", "playstation" or "nintendo": how its buttons are labelled
    readonly property string family: pad && pad.type ? pad.type : "xbox"

    // What the controller is doing right now (pad and test views)
    property var input: ({})

    // Test Controller: how long B has been held (to leave), and each
    // stick's resting place, to tell drift from a thumb on the stick
    property real holdB: 0
    property var steady: ({ left: { x: 0, y: 0, since: 0 }, right: { x: 0, y: 0, since: 0 } })
    property real now: 0                        // the time, so "Drift" shows up while nothing moves

    function open() {
        returnFocusTo = Window.activeFocusItem
        card.visible = false
        view = "list"
        list.currentIndex = 0
        visible = true
        list.forceActiveFocus()
        panelAnimation.restart()
    }

    function close() {
        Gamepad.captured = false
        visible = false
        if (returnFocusTo)
            returnFocusTo.forceActiveFocus()
    }

    function back() {
        if (view === "phone") {
            view = "list"
            list.currentIndex = list.count - 1      // back on Phone as Controller
            list.forceActiveFocus()
            panelAnimation.restart()
        } else if (view === "test") {
            Gamepad.captured = false
            view = "pad"
            padList.forceActiveFocus()
        } else if (view === "pad") {
            view = "list"
            list.forceActiveFocus()
        } else {
            close()
        }
    }

    function showPad(id) {
        padId = id
        view = "pad"
        padList.currentIndex = 0
        padList.forceActiveFocus()
        panelAnimation.restart()
    }

    function showPhone() {
        padId = -1
        PhoneControllers.refresh()              // this PC's address may have changed
        view = "phone"
        phoneList.currentIndex = 0
        phoneList.forceActiveFocus()
        panelAnimation.restart()
    }

    // A row in the list: Phone as Controller, or a controller
    function choose(row) {
        if (!row)
            return
        if (row.phoneRow)
            showPhone()
        else
            showPad(row.id)
    }

    // Phone as Controller's rows: "power" (turn on or off) and "code" (a new code)
    function phoneUsable(row) {
        return row === "power" || (PhoneControllers.enabled && PhoneControllers.problem === "")
    }

    function activatePhone(row) {
        if (!phoneUsable(row))
            return
        if (row === "power") {
            PhoneControllers.enabled = !PhoneControllers.enabled
        } else if (PhoneControllers.phones.length === 0) {
            PhoneControllers.newCode()
        } else {
            card.title = "New Code?"
            card.message = "Every phone connected now is disconnected, and has to type the new code to play again."
            card.options = [{ label: "New Code", run: () => PhoneControllers.newCode() },
                            { label: "Cancel", run: () => {} }]
            card.defaultIndex = 1                // Cancel first, to be safe
            card.open()
        }
    }

    // "Connected", or "Reconnecting…" for a minute after a phone drops out
    function phoneWords(phone) {
        return phone.connected ? "Connected" : "Reconnecting…"
    }

    // Under Phone as Controller in the list
    function phoneSummary() {
        if (!PhoneControllers.enabled)
            return "Off  ·  Play with the controller your phone sits in"
        if (PhoneControllers.problem !== "")
            return "Can't start"
        const playing = PhoneControllers.phones.filter(p => p.connected).length
        return playing === 0 ? "On  ·  " + PhoneControllers.address
             : "On  ·  " + playing + (playing === 1 ? " phone playing" : " phones playing")
    }

    function showTest() {
        holdB = 0
        steady = { left: { x: 0, y: 0, since: Date.now() }, right: { x: 0, y: 0, since: Date.now() } }
        view = "test"
        Gamepad.captured = true                 // every button is for testing now; hold B to leave
        tester.forceActiveFocus()
    }

    function activate(row) {
        if (row === "test") {
            showTest()
        } else if (row === "vibrate") {
            Gamepad.vibrate(padId)
        } else if (row === "off" && !Gamepad.turnOff(padId)) {
            card.title = "Turn Off Controller"
            card.message = "Only Bluetooth controllers can be turned off from here. To turn this one off, "
                         + "unplug it or hold its Guide button."
            card.options = [{ label: "OK", run: () => {} }]
            card.defaultIndex = 0
            card.open()
        }
    }

    // "Phone", "Bluetooth", "Wired", "Wireless" or ""
    function connection(c) {
        return c.phone ? "Phone" : c.bluetooth ? "Bluetooth" : c.wired ? "Wired" : c.battery !== "" ? "Wireless" : ""
    }

    // "Medium (55%)", "Full", "" when it can't be read
    function batteryWords(c) {
        if (c.battery === "")
            return ""
        return c.battery.charAt(0).toUpperCase() + c.battery.slice(1) + (c.percent >= 0 ? " (" + c.percent + "%)" : "")
    }

    // A stick at rest should sit in the middle: "Centered", "Moving", or
    // "Drift" when it stays a little off-center without being touched
    function stickWords(which, x, y) {
        const rest = steady[which]
        const distance = Math.sqrt(x * x + y * y)
        if (distance < 0.1)
            return "Centered"
        if (distance < 0.4 && now - rest.since > 800)
            return "Drift " + distance.toFixed(2)
        return "Moving"
    }

    function track(which, x, y) {
        const rest = steady[which]
        if (Math.abs(x - rest.x) > 0.02 || Math.abs(y - rest.y) > 0.02) {
            const moved = Object.assign({}, steady)
            moved[which] = { x: x, y: y, since: Date.now() }
            steady = moved
        }
    }

    // The controller you were looking at was unplugged or turned off
    onPadChanged: {
        if (pad === null && (view === "pad" || view === "test")) {
            Gamepad.captured = false
            view = "list"
            list.forceActiveFocus()
        }
    }

    Timer {
        interval: 16
        repeat: true
        running: controllersScreen.visible && (controllersScreen.view === "pad" || controllersScreen.view === "test")
        onTriggered: {
            const current = Gamepad.state(controllersScreen.padId)
            controllersScreen.input = current
            if (controllersScreen.view !== "test")
                return
            controllersScreen.now = Date.now()
            controllersScreen.track("left", current.leftX || 0, current.leftY || 0)
            controllersScreen.track("right", current.rightX || 0, current.rightY || 0)
            controllersScreen.holdB = current.buttons && current.buttons.b ? controllersScreen.holdB + interval : 0
            if (controllersScreen.holdB >= 1000)
                controllersScreen.back()
        }
    }

    // ---- What's on screen ----------------------------------------------------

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
        text: controllersScreen.view === "list" ? "Controllers"
            : controllersScreen.view === "test" ? "Test Controller"
            : controllersScreen.view === "phone" ? "Phone as Controller" : "Controller"
        color: "white"
        font.pixelSize: 50
    }

    Text {                                      // which controller, top right
        anchors.right: parent.left
        anchors.rightMargin: -1775
        anchors.verticalCenter: parent.top
        anchors.verticalCenterOffset: 124
        width: 900
        horizontalAlignment: Text.AlignRight
        visible: (controllersScreen.view === "pad" || controllersScreen.view === "test") && controllersScreen.pad !== null
        text: controllersScreen.pad ? controllersScreen.pad.name : ""
        color: "white"
        font.pixelSize: 36
        elide: Text.ElideLeft
    }

    // ---- The list, and one controller ----
    Item {
        id: panel
        x: 300; y: 171
        width: 1320; height: 719
        visible: controllersScreen.view !== "test"

        Rectangle {
            width: controllersScreen.view === "list" ? parent.width : 660
            height: parent.height
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#F4FBFA" }
                GradientStop { position: 1.0; color: "#D5DFE0" }
            }

            // Every controller, then Phone as Controller
            ListView {
                id: list
                readonly property bool none: Gamepad.controllers.length === 0
                y: none ? 156 : 0                   // under "No controllers are connected"
                width: parent.width
                height: Math.floor((parent.height - y) / 156) * 156
                visible: controllersScreen.view === "list"
                clip: true
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: Gamepad.controllers.concat([{ phoneRow: true }])
                onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

                delegate: PadRow {}

                Keys.onReturnPressed: controllersScreen.choose(model[currentIndex])
                Keys.onEnterPressed: controllersScreen.choose(model[currentIndex])
            }

            Text {
                x: 45; y: 40
                width: parent.width - 90
                visible: controllersScreen.view === "list" && list.none
                text: "No controllers are connected. Plug one in, or turn on a wireless one."
                color: "#333333"
                font.pixelSize: 36
                wrapMode: Text.WordWrap
            }

            // What you can do with one
            ListView {
                id: padList
                width: parent.width
                height: count * 70
                visible: controllersScreen.view === "pad"
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: ["test", "vibrate", "off"]

                delegate: MenuRow {
                    label: modelData === "test" ? "Test Controller" : modelData === "vibrate" ? "Vibrate" : "Turn Off Controller"
                    usable: modelData !== "off" || (controllersScreen.pad !== null && controllersScreen.pad.bluetooth)
                    onChosen: controllersScreen.activate(modelData)
                }

                Keys.onReturnPressed: controllersScreen.activate(model[currentIndex])
                Keys.onEnterPressed: controllersScreen.activate(model[currentIndex])
            }

            // Phone as Controller: on or off, and a new code
            ListView {
                id: phoneList
                width: parent.width
                height: count * 70
                visible: controllersScreen.view === "phone"
                interactive: false
                keyNavigationEnabled: true
                highlightMoveDuration: 0
                model: ["power", "code"]

                delegate: MenuRow {
                    label: modelData === "power"
                           ? (PhoneControllers.enabled ? "Turn Off Phone Controllers" : "Turn On Phone Controllers")
                           : "New Code"
                    usable: controllersScreen.phoneUsable(modelData)
                    onChosen: controllersScreen.activatePhone(modelData)
                }

                Keys.onReturnPressed: controllersScreen.activatePhone(model[currentIndex])
                Keys.onEnterPressed: controllersScreen.activatePhone(model[currentIndex])
            }

            // The phones playing (or just dropped out), under the rows
            Column {
                x: 45; y: phoneList.height + 44
                width: parent.width - 90
                spacing: 18
                visible: controllersScreen.view === "phone" && PhoneControllers.enabled
                         && PhoneControllers.problem === ""

                Text {
                    text: "Phones"
                    color: "#5A6064"
                    font.pixelSize: 28
                }
                Text {
                    visible: PhoneControllers.phones.length === 0
                    width: parent.width
                    text: "None yet. Up to four can play at once."
                    color: "#333333"
                    font.pixelSize: 30
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: PhoneControllers.phones
                    Item {
                        required property var modelData
                        width: parent.width
                        height: 60
                        TileIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 52; height: 52
                            name: "phonepad"
                            color: "#333333"
                            opacity: parent.modelData.connected ? 1 : 0.5
                        }
                        Text {
                            x: 72
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - 220
                            text: parent.modelData.name
                            color: "#222222"
                            font.pixelSize: 32
                            elide: Text.ElideRight
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: controllersScreen.phoneWords(parent.modelData)
                            color: parent.modelData.connected ? "#1E8E10" : "#5A6064"
                            font.pixelSize: 28
                        }
                    }
                }
            }
        }

        // Right of one controller's list: the controller itself (it lights
        // up as you press things), its player number, battery and connection
        Rectangle {
            x: 660
            width: 660; height: parent.height
            visible: controllersScreen.view === "pad"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#C3C9CD" }
                GradientStop { position: 1.0; color: "#9EA6AA" }
            }

            ControllerPicture {
                x: (parent.width - width * scale) / 2
                y: 6
                scale: 0.6
                transformOrigin: Item.TopLeft
                input: controllersScreen.input
                player: controllersScreen.pad ? controllersScreen.pad.player : 0
            }

            Column {
                x: 40; y: 430
                spacing: 10
                Text {
                    text: controllersScreen.pad && controllersScreen.pad.player > 0
                          ? "Player " + controllersScreen.pad.player : "No player number"
                    color: "#2E3336"
                    font.pixelSize: 36
                }
                Row {
                    spacing: 16
                    visible: controllersScreen.pad !== null && controllersScreen.pad.battery !== ""
                    BatteryIcon {
                        anchors.verticalCenter: parent.verticalCenter
                        level: controllersScreen.pad ? controllersScreen.pad.battery : ""
                        color: "#2E3336"
                    }
                    Text {
                        text: controllersScreen.pad ? "Battery: " + controllersScreen.batteryWords(controllersScreen.pad) : ""
                        color: "#2E3336"
                        font.pixelSize: 32
                    }
                }
                Text {
                    visible: text !== ""
                    text: controllersScreen.pad && controllersScreen.connection(controllersScreen.pad) !== ""
                          ? "Connection: " + controllersScreen.connection(controllersScreen.pad) : ""
                    color: "#2E3336"
                    font.pixelSize: 32
                }
            }
        }

        // Right of Phone as Controller: what it is, or how to connect a phone
        Rectangle {
            id: phoneHelp
            x: 660
            width: 660; height: parent.height
            visible: controllersScreen.view === "phone"
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#C3C9CD" }
                GradientStop { position: 1.0; color: "#9EA6AA" }
            }

            // "off", "problem", "offline" (no network) or "ready"
            readonly property string stage: !PhoneControllers.enabled ? "off"
                : PhoneControllers.problem !== "" ? "problem"
                : PhoneControllers.address === "" ? "offline" : "ready"

            // Off, something in the way, or no network: an icon, a title and why
            Column {
                x: 40; y: 40
                width: parent.width - 80
                spacing: 24
                visible: phoneHelp.stage !== "ready"

                TileIcon {
                    width: 96; height: 96
                    name: "phonepad"
                    color: "#2E3336"
                }
                Text {
                    width: parent.width
                    text: phoneHelp.stage === "off" ? "Play with Your Phone"
                        : phoneHelp.stage === "offline" ? "Not on a Network" : "Phone Controllers Can't Start"
                    color: "#2E3336"
                    font.pixelSize: 36
                    wrapMode: Text.WordWrap
                }
                Text {
                    width: parent.width
                    text: phoneHelp.stage === "off"
                          ? "Got a controller your phone sits in, like a GameSir X5 Lite or a Backbone? "
                            + "Play with it here: your phone sends what you press to ReDash360 over Wi-Fi, "
                            + "and games see an Xbox 360 controller.\n\nTurn on Phone Controllers to get "
                            + "the address and code to open on your phone."
                        : phoneHelp.stage === "offline"
                          ? "Connect this PC to the same Wi-Fi as your phone, and the address to open shows up here."
                        : PhoneControllers.problem
                    color: "#3A4044"
                    font.pixelSize: 28
                    lineHeight: 1.1
                    wrapMode: Text.WordWrap
                }
            }

            // Ready: where to go on the phone, and the code
            Column {
                x: 40; y: 34
                width: parent.width - 80
                spacing: 10
                visible: phoneHelp.stage === "ready"

                Step {
                    number: 1
                    text: "On the same Wi-Fi, open Chrome (Android) or Safari (iPhone) on your phone and go to"
                }
                Text {
                    x: 48
                    width: parent.width - 48
                    height: 74
                    text: PhoneControllers.address
                    color: "#111111"
                    font.pixelSize: 56
                    font.bold: true
                    fontSizeMode: Text.HorizontalFit     // a long address shrinks to fit
                    minimumPixelSize: 30
                    verticalAlignment: Text.AlignVCenter
                }
                Item { width: 1; height: 8 }
                Step {
                    number: 2
                    text: "It warns the connection isn't private. That's expected: ReDash360 made its own "
                          + "certificate. Chrome: Advanced, then Proceed. Safari: Show Details, then visit this website."
                }
                Item { width: 1; height: 8 }
                Step {
                    number: 3
                    text: "Type this code"
                }
                Text {
                    x: 48
                    text: PhoneControllers.code
                    color: "#111111"
                    font.pixelSize: 72
                    font.bold: true
                    font.letterSpacing: 14
                }
                Item { width: 1; height: 8 }
                Text {
                    x: 48
                    width: parent.width - 48
                    visible: PhoneControllers.firewall
                    text: "Phone can't connect? This PC's firewall is on. Let phones in once, in a terminal:"
                    color: "#3A4044"
                    font.pixelSize: 24
                    wrapMode: Text.WordWrap
                }
                Text {
                    x: 48
                    visible: PhoneControllers.firewall
                    text: "sudo ufw allow " + PhoneControllers.port + "/tcp"
                    color: "#111111"
                    font.pixelSize: 26
                    font.family: "monospace"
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
        visible: controllersScreen.view !== "test"
        ButtonHint {
            button: "A"
            label: "Select"
            visible: controllersScreen.view === "pad"
                     ? padList.currentIndex !== 2 || (controllersScreen.pad !== null && controllersScreen.pad.bluetooth)
                     : controllersScreen.view === "phone"
                     ? controllersScreen.phoneUsable(phoneList.model[phoneList.currentIndex])
                     : list.count > 0
        }
        ButtonHint { button: "B"; label: "Back" }
    }

    // ---- Test Controller ----
    FocusScope {
        id: tester
        anchors.fill: parent
        visible: controllersScreen.view === "test"

        ControllerPicture {
            x: 105; y: 185
            input: controllersScreen.input
            player: controllersScreen.pad ? controllersScreen.pad.player : 0
        }

        // The numbers: where each stick is, and how far the triggers are pulled
        Rectangle {
            x: 960; y: 171
            width: 815; height: 760
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#F4FBFA" }
                GradientStop { position: 1.0; color: "#D5DFE0" }
            }

            StickReadout {
                y: 24
                title: "Left Stick"
                which: "left"
                stickX: controllersScreen.input.leftX || 0
                stickY: controllersScreen.input.leftY || 0
            }
            StickReadout {
                y: 300
                title: "Right Stick"
                which: "right"
                stickX: controllersScreen.input.rightX || 0
                stickY: controllersScreen.input.rightY || 0
            }

            Column {
                x: 36; y: 580
                spacing: 14
                Text {
                    text: "Triggers"
                    color: "#2E3336"
                    font.pixelSize: 34
                }
                TriggerReadout {
                    label: controllersScreen.family === "playstation" ? "L2" : controllersScreen.family === "nintendo" ? "ZL" : "LT"
                    amount: controllersScreen.input.lt || 0
                }
                TriggerReadout {
                    label: controllersScreen.family === "playstation" ? "R2" : controllersScreen.family === "nintendo" ? "ZR" : "RT"
                    amount: controllersScreen.input.rt || 0
                }
            }
        }

        // Hold B to leave: the bar fills while it's held
        Row {
            x: 138; y: 973
            spacing: 14
            ButtonHint { button: "B"; label: "Hold to Go Back" }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 160; height: 10
                radius: 5
                color: "#55FFFFFF"
                Rectangle {
                    width: parent.width * Math.min(1, controllersScreen.holdB / 1000)
                    height: parent.height
                    radius: 5
                    color: "#E8402A"
                }
            }
        }
        Text {
            anchors.right: parent.left
            anchors.rightMargin: -1775
            y: 978
            text: "Press anything on the controller to see it light up"
            color: "white"
            opacity: 0.8
            font.pixelSize: 28
        }
    }

    MessageCard {
        id: card
        anchors.fill: parent
        icon: "!"
    }

    // A phone's controller connected or went, anywhere, over games too. This
    // is also what starts phone controllers when ReDash360 starts, if they're on
    Connections {
        target: PhoneControllers
        function onPhoneConnected(name) {
            Notifications.show({ title: "Phone controller connected", text: name, glyph: "phonepad" })
        }
        function onPhoneDisconnected(name) {
            Notifications.show({ title: "Phone controller disconnected", text: name, glyph: "phonepad" })
        }
    }

    // Switched Wi-Fi with Phone as Controller open: the new address
    Timer {
        interval: 5000
        repeat: true
        running: controllersScreen.visible && controllersScreen.view === "phone"
        onTriggered: PhoneControllers.refresh()
    }

    // ---- Pieces ----------------------------------------------------------------

    // A controller in the list: its name, then its player number and connection,
    // with its battery on the right. Or the last row, Phone as Controller: on
    // or off, and how many phones are playing
    component PadRow: Rectangle {
        id: row
        required property int index
        required property var modelData
        readonly property bool phoneRow: modelData.phoneRow === true
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus
        readonly property color ink: selected ? "white" : "#333333"

        width: ListView.view.width
        height: 156
        color: selected ? "#008E00" : "transparent"

        TileIcon {
            x: 26
            anchors.verticalCenter: parent.top
            anchors.verticalCenterOffset: 48
            width: 68; height: 68
            name: row.phoneRow ? "phonepad" : "controller"
            color: row.ink
        }
        Text {
            x: 128
            anchors.verticalCenter: parent.top
            anchors.verticalCenterOffset: 48
            width: parent.width - x - 340
            text: row.phoneRow ? "Phone as Controller" : row.modelData.name
            color: row.ink
            font.pixelSize: 36
            elide: Text.ElideRight
        }
        Text {
            x: 128
            anchors.verticalCenter: parent.top
            anchors.verticalCenterOffset: 119
            width: parent.width - x - 47
            text: row.phoneRow ? controllersScreen.phoneSummary()
                : [row.modelData.player > 0 ? "Player " + row.modelData.player : "",
                   controllersScreen.connection(row.modelData)].filter(t => t !== "").join("  ·  ")
            color: row.ink
            font.pixelSize: 32
            elide: Text.ElideRight
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 47
            anchors.verticalCenter: parent.top
            anchors.verticalCenterOffset: 48
            spacing: 16
            visible: !row.phoneRow
            BatteryIcon {
                anchors.verticalCenter: parent.verticalCenter
                level: row.phoneRow ? "" : row.modelData.battery
                color: row.ink
            }
            Text {
                text: row.phoneRow ? "" : controllersScreen.batteryWords(row.modelData)
                color: row.ink
                font.pixelSize: 32
            }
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
                controllersScreen.choose(row.modelData)
            }
        }
    }

    // A row in a list: green when you're on it, a grey line under the others
    component MenuRow: Rectangle {
        id: menuRow
        required property int index
        required property var modelData
        property string label
        property bool usable: true
        signal chosen()
        readonly property bool selected: ListView.isCurrentItem && ListView.view.activeFocus

        width: ListView.view.width
        height: 70
        color: selected ? "#008E00" : "transparent"

        Text {
            x: 45
            anchors.verticalCenter: parent.verticalCenter
            text: menuRow.label
            color: menuRow.selected ? "white" : menuRow.usable ? "#222222" : "#9AA3A6"
            opacity: menuRow.selected && !menuRow.usable ? 0.7 : 1
            font.pixelSize: 36
        }

        Column {
            anchors.bottom: parent.bottom
            width: parent.width
            visible: !menuRow.selected && menuRow.ListView.view.currentIndex !== menuRow.index + 1
            Rectangle { width: parent.width; height: 1; color: "#8E979A" }
            Rectangle { width: parent.width; height: 1; color: "#C4CCCF" }
        }

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            onEntered: if (Pointer.active) menuRow.ListView.view.currentIndex = menuRow.index
            onClicked: {
                menuRow.ListView.view.currentIndex = menuRow.index
                menuRow.chosen()
            }
        }
    }

    // "1  On your phone…": a number in a circle, then what to do
    component Step: Item {
        id: step
        property int number
        property string text
        width: parent ? parent.width : 0
        height: Math.max(36, words.implicitHeight)

        Rectangle {
            width: 36; height: 36
            radius: 18
            color: "#2E3336"
            Text {
                anchors.centerIn: parent
                text: step.number
                color: "white"
                font.pixelSize: 22
                font.bold: true
            }
        }
        Text {
            id: words
            x: 48
            y: 2
            width: parent.width - x
            text: step.text
            color: "#2E3336"
            font.pixelSize: 26
            wrapMode: Text.WordWrap
        }
    }

    // One stick: a square with a dot where the stick is (the small circle in
    // the middle is "close enough to centered"), its X and Y, and whether it
    // sits centered when you let go
    component StickReadout: Item {
        id: readout
        property string title
        property string which
        property real stickX
        property real stickY
        readonly property string words: controllersScreen.stickWords(which, stickX, stickY)

        x: 36
        width: 743; height: 250

        Text {
            text: readout.title
            color: "#2E3336"
            font.pixelSize: 34
        }

        Rectangle {
            id: plot
            y: 50
            width: 200; height: 200
            color: "#2B3033"
            Rectangle { x: parent.width / 2; width: 1; height: parent.height; color: "#59636A" }
            Rectangle { y: parent.height / 2; width: parent.width; height: 1; color: "#59636A" }
            Rectangle {                         // "centered" is anywhere in here
                anchors.centerIn: parent
                width: 20; height: 20
                radius: 10
                color: "transparent"
                border.color: "#6BD12B"
                border.width: 2
            }
            Rectangle {
                x: parent.width / 2 + readout.stickX * (parent.width / 2 - 8) - width / 2
                y: parent.height / 2 + readout.stickY * (parent.height / 2 - 8) - height / 2
                width: 16; height: 16
                radius: 8
                color: readout.words.startsWith("Drift") ? "#FFB020" : "white"
            }
        }

        Column {
            x: 240; y: 64
            spacing: 8
            Text {
                text: "X   " + (readout.stickX >= 0 ? " " : "") + readout.stickX.toFixed(2)
                color: "#2E3336"
                font.pixelSize: 34
                font.family: "monospace"
            }
            Text {
                text: "Y   " + (readout.stickY >= 0 ? " " : "") + readout.stickY.toFixed(2)
                color: "#2E3336"
                font.pixelSize: 34
                font.family: "monospace"
            }
            Text {
                text: readout.words
                color: readout.words === "Centered" ? "#1E8E10" : readout.words.startsWith("Drift") ? "#D9800A" : "#5A6064"
                font.pixelSize: 34
            }
            Text {
                visible: readout.words.startsWith("Drift")
                text: "Not touching it? Then it drifts."
                color: "#5A6064"
                font.pixelSize: 26
            }
        }
    }

    // LT 0% [=====     ]
    component TriggerReadout: Row {
        id: triggerRow
        property string label
        property real amount
        spacing: 18
        Text {
            width: 50
            text: triggerRow.label
            color: "#2E3336"
            font.pixelSize: 30
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 520; height: 22
            color: "#2B3033"
            Rectangle {
                width: parent.width * triggerRow.amount
                height: parent.height
                color: "#6BD12B"
            }
        }
        Text {
            text: Math.round(triggerRow.amount * 100) + "%"
            color: "#2E3336"
            font.pixelSize: 30
        }
    }
}