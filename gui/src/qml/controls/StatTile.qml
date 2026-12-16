import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

// Big number + unit + caption, used for speed-test and latency results.
Rectangle {
    id: tile
    property string label: ""
    property string value: "–"
    property string unit: ""
    property color accent: "#5aa9ff"
    implicitWidth: 190
    implicitHeight: 104
    radius: 14
    color: "#021330"
    border.color: "#123a73"

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 2
        Label {
            text: tile.label
            font.pixelSize: 14
            color: "#8b97ab"
        }
        RowLayout {
            spacing: 6
            Label {
                text: tile.value
                font.pixelSize: 34
                font.weight: Font.Bold
                color: tile.accent
            }
            Label {
                text: tile.unit
                font.pixelSize: 15
                color: "#8b97ab"
                Layout.alignment: Qt.AlignBaseline
            }
        }
    }
}
