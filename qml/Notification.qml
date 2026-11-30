import QtQuick
import QtQuick.Effects
import QtQuick.Shapes

// One notification, the way the 360 showed them: a round orb pops up, a bar
// slides out of it to the right, and two lines of text fade in. A few
// seconds later it folds back up. It's empty until show() fills it, so any
// kind of notification can use it. Laid out for a 1920x1080 screen; scale
// it for others.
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

    width: 664
    height: 98

    // How long it stays up, in milliseconds
    property int hold: 4900

    property var note: ({})
    readonly property bool busy: life.running
    readonly property int points: note.points || 0
    readonly property int player: note.player || 1

    signal finished()

    function show(filled) {
        note = filled || {}
        life.restart()
    }

    // The bar, behind the orb: as wide as the orb to start with, then slides out
    Rectangle {
        id: bar
        width: toast.height
        height: toast.height
        radius: height / 2
        opacity: 0
        border.color: "#9A9EA1"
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
            border.color: "#26FFFFFF"
            border.width: 1
        }
    }

    // The two lines, centred in the bar right of the orb. Just a title: in the middle
    Item {
        id: words
        x: 100
        width: toast.width - x - 34
        height: toast.height
        opacity: 0

        readonly property bool twoLines: (toast.note.text || "") !== "" || toast.points > 0

        Text {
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
                height: parent.height
                width: Math.min(implicitWidth, words.width - (toast.points > 0 ? score.width + mark.width + 3 : 0))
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
                border.color: "#9A9EA1"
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

    // Timed from a 360 recording: about half a second to pop up, five seconds
    // up, and about three quarters of a second to fold away
    SequentialAnimation {
        id: life

        ScriptAction {
            script: {
                orb.opacity = 0; orb.scale = 0.9
                middle.opacity = 0; middle.scale = 1.85
                ring.opacity = 0; shade.opacity = 0
                bar.opacity = 0; bar.width = toast.height
                words.opacity = 0
            }
        }

        // Pop up: the dark orb, then its middle fading in big, covering the
        // whole orb, while the bar slides out of it; then the middle settles
        // to its size and the ring and the words come
        ParallelAnimation {
            NumberAnimation { target: orb; property: "opacity"; to: 1; duration: 100 }
            NumberAnimation { target: orb; property: "scale"; to: 1; duration: 100; easing.type: Easing.OutQuad }
            SequentialAnimation {
                PauseAnimation { duration: 50 }
                ParallelAnimation {
                    NumberAnimation { target: middle; property: "opacity"; to: 1; duration: 100 }
                    NumberAnimation { target: middle; property: "scale"; to: 1.6; duration: 120; easing.type: Easing.OutQuad }
                }
                PauseAnimation { duration: 230 }
                NumberAnimation { target: middle; property: "scale"; to: 1; duration: 80; easing.type: Easing.InOutQuad }
            }
            SequentialAnimation {
                PauseAnimation { duration: 150 }
                ParallelAnimation {
                    NumberAnimation { target: bar; property: "opacity"; to: 1; duration: 60 }
                    NumberAnimation { target: bar; property: "width"; to: toast.width; duration: 250 }
                }
                ParallelAnimation {
                    NumberAnimation { target: ring; property: "opacity"; to: 1; duration: 80 }
                    NumberAnimation { target: words; property: "opacity"; to: 1; duration: 80 }
                }
            }
        }

        PauseAnimation { duration: toast.hold }

        // Fold up: the orb blinks dark, the ring and the words fade, the orb
        // shrinks to nothing, then the bar slides back in as it fades
        ParallelAnimation {
            SequentialAnimation {
                NumberAnimation { target: shade; property: "opacity"; to: 0.9; duration: 70 }
                PauseAnimation { duration: 30 }
                NumberAnimation { target: shade; property: "opacity"; to: 0; duration: 120 }
            }
            SequentialAnimation {
                NumberAnimation { target: ring; property: "opacity"; to: 0.45; duration: 70 }
                PauseAnimation { duration: 30 }
                NumberAnimation { target: ring; property: "opacity"; to: 1; duration: 120 }
                PauseAnimation { duration: 80 }
                NumberAnimation { target: ring; property: "opacity"; to: 0; duration: 80 }
            }
            SequentialAnimation {
                PauseAnimation { duration: 250 }
                NumberAnimation { target: words; property: "opacity"; to: 0; duration: 150 }
            }
            SequentialAnimation {
                PauseAnimation { duration: 380 }
                ParallelAnimation {
                    NumberAnimation { target: middle; property: "scale"; to: 0; duration: 140; easing.type: Easing.InQuad }
                    NumberAnimation { target: orb; property: "scale"; to: 0; duration: 150; easing.type: Easing.InQuad }
                    NumberAnimation { target: orb; property: "opacity"; to: 0; duration: 150 }
                }
            }
            SequentialAnimation {
                PauseAnimation { duration: 480 }
                ParallelAnimation {
                    NumberAnimation { target: bar; property: "width"; to: toast.height; duration: 220; easing.type: Easing.InQuad }
                    NumberAnimation { target: bar; property: "opacity"; to: 0; duration: 220; easing.type: Easing.OutQuad }
                }
            }
        }

        ScriptAction { script: toast.finished() }
    }

    // A quarter of the ring of light
    component Quarter: ShapePath {
        id: quarter
        property real startAngle
        property bool lit: false
        fillColor: "transparent"
        strokeColor: lit ? "#7BD83A" : "#74797C"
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