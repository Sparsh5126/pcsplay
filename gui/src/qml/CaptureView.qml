import QtCore
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// pcsplay: play a console through an HDMI capture card.
// The console is controlled with its own controller; pcsplay only shows the picture and plays the sound.
Rectangle {
    id: view
    color: "black"
    focus: true

    readonly property var cap: Chiaki.capture
    property bool panelOpen: !cap.running
    property bool overlayVisible: true
    property bool fullscreen: false

    Settings {
        id: saved
        category: "capture"
        property string video: ""
        property string audio: ""
        property string mode: "1920x1080@60"
        property bool showStats: true
    }

    readonly property var modes: [
        { value: "auto", label: qsTr("Device default") },
        { value: "1920x1080@60", label: "1080p · 60 fps" },
        { value: "1920x1080@30", label: "1080p · 30 fps" },
        { value: "1280x720@60", label: "720p · 60 fps" },
        { value: "2560x1440@60", label: "1440p · 60 fps" },
        { value: "3840x2160@30", label: "4K · 30 fps" },
        { value: "3840x2160@60", label: "4K · 60 fps" }
    ]

    function indexOfName(list, name) {
        for (let i = 0; i < list.length; i++)
            if (list[i].name === name)
                return i;
        return -1;
    }

    function startCapture() {
        const v = videoCombo.currentIndex >= 0 ? cap.videoDevices[videoCombo.currentIndex].name : "";
        const a = audioCombo.currentIndex > 0 ? cap.audioDevices[audioCombo.currentIndex - 1].name : "";
        const m = modes[modeCombo.currentIndex].value;
        saved.video = v;
        saved.audio = a;
        saved.mode = m;
        cap.start(v, a, m);
        panelOpen = false;
        view.forceActiveFocus();
    }

    function leave() {
        cap.stop();
        if (fullscreen)
            Chiaki.window.showNormal();
        root.showMainView();
    }

    function toggleFullscreen() {
        fullscreen = !fullscreen;
        if (fullscreen)
            Chiaki.window.showFullScreen();
        else
            Chiaki.window.showNormal();
    }

    Component.onCompleted: {
        cap.refreshDevices();
        videoCombo.currentIndex = Math.max(0, indexOfName(cap.videoDevices, saved.video));
        audioCombo.currentIndex = saved.audio ? indexOfName(cap.audioDevices, saved.audio) + 1 : 0;
        let mi = 0;
        for (let i = 0; i < modes.length; i++)
            if (modes[i].value === saved.mode) mi = i;
        modeCombo.currentIndex = mi;
        videoCombo.forceActiveFocus();
    }
    Component.onDestruction: cap.stop()

    Keys.onEscapePressed: {
        if (cap.running && !panelOpen)
            panelOpen = true;
        else
            leave();
    }
    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_F11 || (event.key === Qt.Key_Return && (event.modifiers & Qt.AltModifier))) {
            toggleFullscreen();
            event.accepted = true;
        } else if (event.key === Qt.Key_F && cap.running && !panelOpen) {
            saved.showStats = !saved.showStats;
            event.accepted = true;
        }
    }

    CaptureVideo {
        anchors.fill: parent
        source: view.cap
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        onPositionChanged: { view.overlayVisible = true; hideTimer.restart(); }
        onDoubleClicked: view.toggleFullscreen()
        cursorShape: view.overlayVisible || view.panelOpen ? Qt.ArrowCursor : Qt.BlankCursor
    }
    Timer {
        id: hideTimer
        interval: 2500
        running: view.cap.running
        onTriggered: view.overlayVisible = false
    }

    // ---- Stats (top-left)
    Rectangle {
        visible: view.cap.running && saved.showStats
        anchors { left: parent.left; top: parent.top; margins: 16 }
        radius: 10
        color: Qt.rgba(0, 0, 0, 0.55)
        width: statsCol.implicitWidth + 24
        height: statsCol.implicitHeight + 16
        Column {
            id: statsCol
            anchors.centerIn: parent
            spacing: 2
            Label {
                text: qsTr("%1 fps").arg(view.cap.fps)
                font.pixelSize: 18
                font.bold: true
                color: view.cap.fps >= 55 ? "#a5d6a7" : (view.cap.fps >= 28 ? "#ffe082" : "#ef9a9a")
            }
            Label { text: view.cap.format; font.pixelSize: 13; color: "#c9d2e0" }
        }
    }

    // ---- Hint bar while playing
    Rectangle {
        visible: view.cap.running && !view.panelOpen && view.overlayVisible
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 24 }
        radius: height / 2
        color: Qt.rgba(0, 0, 0, 0.6)
        width: hintRow.implicitWidth + 40
        height: 44
        RowLayout {
            id: hintRow
            anchors.centerIn: parent
            spacing: 22
            Label { text: qsTr("Esc  Settings"); color: "#e6ecf7"; font.pixelSize: 14 }
            Label { text: qsTr("F11 / double-click  Fullscreen"); color: "#e6ecf7"; font.pixelSize: 14 }
            Label { text: qsTr("F  Stats"); color: "#e6ecf7"; font.pixelSize: 14 }
            Label { text: qsTr("Volume"); color: "#e6ecf7"; font.pixelSize: 14 }
            Slider {
                from: 0; to: 100; stepSize: 5
                value: view.cap.volume
                onMoved: view.cap.volume = value
                Layout.preferredWidth: 140
                focusPolicy: Qt.NoFocus
            }
        }
    }

    // ---- Setup panel
    Rectangle {
        id: panel
        visible: view.panelOpen
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 760)
        height: panelCol.implicitHeight + 56
        radius: 22
        color: "#031a40"
        border.color: "#123a73"

        ColumnLayout {
            id: panelCol
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 28 }
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTr("Capture card")
                    font.pixelSize: 26
                    font.weight: Font.DemiBold
                    color: "#ffffff"
                    Layout.fillWidth: true
                }
                C.Button {
                    text: qsTr("Back")
                    flat: true
                    onClicked: view.leave()
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: "#93a7c8"
                font.pixelSize: 15
                text: qsTr("Connect the console's HDMI to the capture card's HDMI IN and the card to this PC. Play with the controller connected to the console. No PSN or network needed, and the picture doesn't go through Remote Play compression. Turn off HDCP on PS5 (Settings → System → HDMI) or the card gets a black picture.")
            }

            GridLayout {
                columns: 2
                columnSpacing: 16
                rowSpacing: 10
                Layout.fillWidth: true

                Label { text: qsTr("Video device"); color: "#c9d2e0"; font.pixelSize: 16 }
                RowLayout {
                    Layout.fillWidth: true
                    C.ComboBox {
                        id: videoCombo
                        Layout.fillWidth: true
                        model: view.cap.videoDevices
                        textRole: "label"
                        displayText: count === 0 ? qsTr("No capture devices found") : currentText
                    }
                    C.Button {
                        text: qsTr("Refresh")
                        flat: true
                        onClicked: view.cap.refreshDevices()
                    }
                }

                Label { text: qsTr("Audio"); color: "#c9d2e0"; font.pixelSize: 16 }
                C.ComboBox {
                    id: audioCombo
                    Layout.fillWidth: true
                    model: {
                        let m = [qsTr("No audio")];
                        for (let i = 0; i < view.cap.audioDevices.length; i++)
                            m.push(view.cap.audioDevices[i].label);
                        return m;
                    }
                }

                Label { text: qsTr("Resolution"); color: "#c9d2e0"; font.pixelSize: 16 }
                C.ComboBox {
                    id: modeCombo
                    Layout.fillWidth: true
                    model: view.modes
                    textRole: "label"
                }
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: "#93a7c8"
                font.pixelSize: 14
                text: qsTr("Pick the card's own audio entry (it usually has the card's name) to hear the console. If a resolution isn't supported, the device default is used instead.")
            }

            RowLayout {
                spacing: 14
                C.Button {
                    text: view.cap.running ? qsTr("Restart") : qsTr("Start")
                    enabled: videoCombo.count > 0
                    highlighted: true
                    onClicked: view.startCapture()
                }
                C.Button {
                    visible: view.cap.running
                    text: qsTr("Resume")
                    flat: true
                    onClicked: { view.panelOpen = false; view.forceActiveFocus(); }
                }
                C.Button {
                    visible: view.cap.running
                    text: qsTr("Stop")
                    flat: true
                    onClicked: view.cap.stop()
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: view.cap.error ? view.cap.status + ": " + view.cap.error : view.cap.status
                    color: view.cap.error ? "#ff7a7a" : "#c9d2e0"
                    font.pixelSize: 15
                }
            }
        }
    }
}
