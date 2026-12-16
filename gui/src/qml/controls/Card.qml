import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

// Rounded surface used to group related settings / info.
Pane {
    id: card
    property string title: ""
    property string subtitle: ""
    default property alias content: body.data
    padding: 24
    Material.elevation: 0
    background: Rectangle {
        radius: 18
        color: "#031a40"
        border.color: card.activeFocus || card.hovered ? "#1d5bb0" : "#123a73"
        border.width: 1
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: 14

        ColumnLayout {
            spacing: 2
            visible: card.title.length > 0
            Label {
                text: card.title
                font.pixelSize: 22
                font.weight: Font.DemiBold
                color: "#f2f5fa"
            }
            Label {
                text: card.subtitle
                visible: text.length > 0
                font.pixelSize: 15
                color: "#93a7c8"
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 12
        }
    }
}
