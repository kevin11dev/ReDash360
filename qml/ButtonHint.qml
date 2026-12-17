import QtQuick

Row{
    id: hint

    property string button
    property string label

    spacing: 12

    Rectangle{
        id: circle
        width: 34
        height: 34
        radius: width / 2
        anchors.verticalCenter: parent.verticalCenter
        color:{
            switch(hint.button){
            case "A": return "#60a828"
            case "B": return "#d8302c"
            case "X": return "#2a6dd2"
            case "Y": return "#e0b018"
            }
            return "gray"
        }

        // Centred on the letter itself, not on its line of text: the line
        // keeps room below for letters like g and y, so centring it puts a
        // capital letter a little off
        Text{
            id: letter
            x: circle.width / 2 - glyph.tightBoundingRect.x - glyph.tightBoundingRect.width / 2
            y: circle.height / 2 - letter.baselineOffset - glyph.tightBoundingRect.y - glyph.tightBoundingRect.height / 2
            text: hint.button
            color: "white"
            font.pixelSize: 22
            font.bold: true
        }

        TextMetrics{
            id: glyph
            font: letter.font
            text: hint.button
        }
    }

    Text{
        anchors.verticalCenter: parent.verticalCenter
        text: hint.label
        color: "white"
        font.pixelSize: 30
    }
}