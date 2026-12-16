import QtQuick
import QtQuick.Layouts

// Pass / fail / warning marker for requirement checklists.
Image {
    // 0 = ok, 1 = problem, 2 = needs attention
    property int status: 0
    Layout.preferredWidth: 22
    Layout.preferredHeight: 22
    Layout.alignment: Qt.AlignVCenter
    width: 22
    height: 22
    sourceSize: Qt.size(44, 44)
    fillMode: Image.PreserveAspectFit
    source: status === 0 ? "qrc:/icons/status-ok.svg" : (status === 1 ? "qrc:/icons/status-bad.svg" : "qrc:/icons/status-warn.svg")
}
