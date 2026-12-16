import QtQuick
import QtQuick.Controls

// Small rounded status pill.
Rectangle {
    id: chip
    property string text: ""
    property color tint: "#5aa9ff"
    implicitWidth: chipLabel.implicitWidth + 24
    implicitHeight: chipLabel.implicitHeight + 10
    radius: height / 2
    color: Qt.rgba(tint.r, tint.g, tint.b, 0.16)
    border.color: Qt.rgba(tint.r, tint.g, tint.b, 0.45)
    Label {
        id: chipLabel
        anchors.centerIn: parent
        text: chip.text
        font.pixelSize: 14
        font.weight: Font.DemiBold
        color: chip.tint
    }
}
