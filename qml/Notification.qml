import QtQuick
import QtQuick.Effects
import QtQuick.Shapes

// One notification, the way the 360 showed them: a round orb pops up, a bar
// slides out of it to the right, and two lines of text fade in. A few
// seconds later it folds back up. It's empty until show() fills it, so any
// kind of notification can use it. As wide as its words need, so there's
// no empty space either side of them. Laid out for a 1920x1080 screen;
// scale it for others.
//
//   Notification { id: toast; onFinished: ... }
//   toast.show({ title: "Achievement unlocked", text: "First Steps", icon: "https://..." })
//
// What it can be filled with:
//   title    the top line
//   text     the line under it
//   points   a score before the text with the score's mark, like the 360's
//            "20G - First Steps"; 0 or left out = none
//   icon     a picture for the middle of the orb (a file or web address), cut round
//   glyph    without a picture, an icon from icons.js ("trophy" if neither)
//   player   which quarter of the orb's ring is lit, like your controller's (1-4)
Item {
    id: toast

    // As wide as the longer line needs, between these; a longer line is cut short
    readonly property int minWidth: 420
    readonly property int maxWidth: 740
    readonly property int wordsLeft: 116        // where the words start, just right of the orb
    readonly property int wordsRight: 34        // how far they stop short of the bar's end
    width: Math.ceil(Math.max(minWidth, Math.min(maxWidth, wordsLeft + words.natural + wordsRight)))
    height: 98

    // How long it stays up, in milliseconds
    property int hold: 4900

    property var note: ({})
    readonly property bool busy: phase !== ""
    readonly property int points: note.points || 0
    readonly property int player: note.player || 1

    signal finished()

    function show(filled) {
        note = filled || {}
        phase = "opening"
        startedAt = Date.now()
        pose(0, -1)
        frames.start()
    }

    // The bar, behind the orb: as wide as the orb to start with, then slides out
    Rectangle {
        id: bar
        width: toast.height
        height: toast.height
        radius: height / 2
        opacity: 0
        border.color: "#5B5F61"                 // a darker grey edge, like the 360's
        border.width: 3
        gradient: Gradient {
            GradientStop { position: 0; color: "#F2343535" }
            GradientStop { position: 0.5; color: "#F2272828" }
            GradientStop { position: 1; color: "#F21F2020" }
        }

        Rectangle {                             // a faint light just inside the edge
            anchors.fill: parent
            anchors.margins: 3
            radius: height / 2
            color: "transparent"
            border.color: "#14FFFFFF"
            border.width: 1
        }
    }

    // The two lines, centred in the bar right of the orb. Just a title: in the middle
    Item {
        id: words
        x: toast.wordsLeft
        width: toast.width - x - toast.wordsRight
        height: toast.height
        opacity: 0

        readonly property bool twoLines: (toast.note.text || "") !== "" || toast.points > 0

        // How wide the longer line is, before anything is cut short
        readonly property real natural: Math.max(heading.implicitWidth,
            twoLines ? (toast.points > 0 ? score.implicitWidth + markBox.width : 0) + rest.implicitWidth : 0)

        Text {
            id: heading
            width: parent.width
            height: 40
            y: (words.twoLines ? 28 : 47) - height / 2
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            text: toast.note.title || ""
            color: "white"
            font.pixelSize: 33
            elide: Text.ElideRight
        }

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 66 - height / 2
            height: 40
            visible: words.twoLines

            Text {
                id: score
                height: parent.height
                verticalAlignment: Text.AlignVCenter
                visible: toast.points > 0
                text: toast.points
                color: "white"
                font.pixelSize: 33
            }
            Item {                              // the score's mark, right after the number
                id: markBox
                width: mark.width + 3
                height: parent.height
                visible: toast.points > 0
                TileIcon {
                    id: mark
                    x: 3
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26; height: 26
                    name: "score"
                    color: "white"
                }
            }
            Text {
                id: rest
                height: parent.height
                width: Math.min(implicitWidth, words.width - (toast.points > 0 ? score.width + markBox.width : 0))
                verticalAlignment: Text.AlignVCenter
                text: (toast.points > 0 ? " - " : "") + (toast.note.text || "")
                color: "white"
                font.pixelSize: 33
                elide: Text.ElideRight
            }
        }
    }

    // The orb: a dark disc with the ring of light round it, and the picture
    // (or a silver ball with an icon) in the middle
    Item {
        id: orb
        width: toast.height
        height: toast.height
        opacity: 0

        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "#1B1C1C"
        }

        // Its edge and the ring of light come once the middle has settled
        Item {
            id: ring
            anchors.fill: parent
            opacity: 0

            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: "transparent"
                border.color: "#5B5F61"
                border.width: 3
            }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer

                Quarter { startAngle: 187; lit: toast.player === 1 }   // 0 degrees = 3 o'clock, going clockwise
                Quarter { startAngle: 277; lit: toast.player === 2 }
                Quarter { startAngle: 7; lit: toast.player === 4 }
                Quarter { startAngle: 97; lit: toast.player === 3 }
            }
        }

        Item {
            id: middle
            width: 62
            height: 62
            anchors.centerIn: parent
            opacity: 0

            // The silver ball, lit from the top left
            Shape {
                anchors.fill: parent
                visible: !picture.visible
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: "transparent"
                    fillGradient: RadialGradient {
                        centerX: 31; centerY: 31; centerRadius: 31
                        focalX: 22; focalY: 18; focalRadius: 0
                        GradientStop { position: 0; color: "#FFFFFF" }
                        GradientStop { position: 0.45; color: "#D9DDDF" }
                        GradientStop { position: 0.8; color: "#9FA5A9" }
                        GradientStop { position: 1; color: "#6F7478" }
                    }
                    PathAngleArc { centerX: 31; centerY: 31; radiusX: 31; radiusY: 31; startAngle: 0; sweepAngle: 360 }
                }
            }
            TileIcon {
                anchors.centerIn: parent
                width: 38; height: 38
                visible: !picture.visible
                name: toast.note.glyph || "trophy"
                color: "#474B4E"
            }

            Image {
                id: picture
                anchors.fill: parent
                source: toast.note.icon || ""
                sourceSize: Qt.size(64, 64)             // the same as NotificationWindow's, so it comes from memory
                fillMode: Image.PreserveAspectCrop
                visible: status === Image.Ready

                // Round: only the part inside the circle shows
                layer.enabled: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: roundMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
            }
            Item {
                id: roundMask
                anchors.fill: parent
                layer.enabled: true
                visible: false
                Rectangle { anchors.fill: parent; radius: width / 2 }
            }
            Rectangle {                         // a thin silver edge round the picture
                anchors.fill: parent
                radius: width / 2
                color: "transparent"
                border.color: "#C9CDCF"
                border.width: 2
                visible: picture.visible
            }

            Rectangle {                         // darkens it for a blink as it goes
                id: shade
                anchors.fill: parent
                radius: width / 2
                color: "black"
                opacity: 0
            }
        }
    }

    // ---- How it moves ------------------------------------------------------
    // Timed from a 360 recording: about half a second to pop up, five seconds
    // up, and about three quarters of a second to fold away. Timed by the
    // clock, not by counting frames, so it takes as long as it should however
    // often the screen is redrawn. While it's just up, nothing is redrawn.

    readonly property int openLength: 480
    readonly property int closeLength: 700
    property string phase: ""                   // "opening", "up", "closing", or "" when gone
    property real startedAt: 0                  // when this phase started (Date.now())

    FrameAnimation {
        id: frames
        onTriggered: toast.tick()
    }

    Timer {
        id: up
        interval: toast.hold
        onTriggered: {
            toast.phase = "closing"
            toast.startedAt = Date.now()
            frames.start()
        }
    }

    function tick() {
        const t = Date.now() - startedAt
        if (phase === "opening") {
            pose(t, -1)
            if (t >= openLength) {
                frames.stop()
                phase = "up"
                up.restart()
            }
        } else if (phase === "closing") {
            pose(openLength, t)
            if (t >= closeLength) {
                frames.stop()
                phase = ""
                finished()
            }
        }
    }

    // From "from" at t0 to "to" at t1 (milliseconds), eased
    function ramp(t, t0, t1, from, to, ease) {
        const p = Math.max(0, Math.min(1, (t - t0) / (t1 - t0)))
        const e = ease === "out" ? p * (2 - p)
                : ease === "in" ? p * p
                : ease === "inOut" ? (p < 0.5 ? 2 * p * p : 1 - Math.pow(-2 * p + 2, 2) / 2)
                : p
        return from + (to - from) * e
    }

    // Everything where it is "o" milliseconds into popping up and "c" into
    // folding away (-1: not folding yet)
    function pose(o, c) {
        // Pop up: the dark orb, then its middle fading in big, covering the
        // whole orb, while the bar slides out of it; then the middle settles
        // to its size and the ring and the words come
        orb.opacity = ramp(o, 0, 100, 0, 1)
        orb.scale = ramp(o, 0, 100, 0.9, 1, "out")
        middle.opacity = ramp(o, 50, 150, 0, 1)
        middle.scale = o < 400 ? ramp(o, 50, 170, 1.85, 1.6, "out") : ramp(o, 400, 480, 1.6, 1, "inOut")
        bar.opacity = ramp(o, 150, 210, 0, 1)
        bar.width = ramp(o, 150, 400, toast.height, toast.width)
        ring.opacity = ramp(o, 400, 480, 0, 1)
        words.opacity = ramp(o, 400, 480, 0, 1)
        shade.opacity = 0
        if (c < 0)
            return

        // Fold up: the orb blinks dark, the ring and the words fade, the orb
        // shrinks to nothing, then the bar slides back in as it fades
        shade.opacity = c < 100 ? ramp(c, 0, 70, 0, 0.9) : ramp(c, 100, 220, 0.9, 0)
        ring.opacity = c < 100 ? ramp(c, 0, 70, 1, 0.45)
                     : c < 300 ? ramp(c, 100, 220, 0.45, 1)
                     : ramp(c, 300, 380, 1, 0)
        words.opacity = ramp(c, 250, 400, 1, 0)
        middle.scale = ramp(c, 380, 520, 1, 0, "in")
        orb.scale = ramp(c, 380, 530, 1, 0, "in")
        orb.opacity = ramp(c, 380, 530, 1, 0)
        bar.width = ramp(c, 480, 700, toast.width, toast.height, "in")
        bar.opacity = ramp(c, 480, 700, 1, 0, "out")
    }

    // A quarter of the ring of light
    component Quarter: ShapePath {
        id: quarter
        property real startAngle
        property bool lit: false
        fillColor: "transparent"
        strokeColor: lit ? Preferences.tint("#7BD83A") : "#74797C"
        strokeWidth: 7
        capStyle: ShapePath.FlatCap
        PathAngleArc {
            centerX: 49; centerY: 49
            radiusX: 36.5; radiusY: 36.5
            startAngle: quarter.startAngle
            sweepAngle: 76
        }
    }
}