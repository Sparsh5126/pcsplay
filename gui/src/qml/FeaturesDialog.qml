// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
// pcsplay: in-app guide to what pcsplay adds and how to reach a console in another house.
// Opened from the help button on the home screen, from Settings > Profiles & Logs, and once
// automatically on the first launch of a version with a newer guide (Chiaki.settings.featureGuideSeen).
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

DialogView {
    id: guide
    // Bump when the guide gains something worth showing again on start-up.
    readonly property int guideVersion: 1

    readonly property color textStrong: "#f2f5fa"
    readonly property color textBody: "#c9d6ea"
    readonly property color textMuted: "#93a7c8"
    readonly property color hairline: "#123a73"
    readonly property color good: "#5fe0a0"
    readonly property color catchTint: "#ffcf66"

    title: qsTr("What pcsplay Can Do")
    buttonVisible: false

    Component.onCompleted: Chiaki.settings.featureGuideSeen = guideVersion

    // ------------------------------------------------------------------ building blocks

    // One stop in a route diagram: icon tile with a caption.
    component Node: ColumnLayout {
        id: node
        property string icon: ""
        property string label: ""
        property bool accent: false
        spacing: 8
        Layout.alignment: Qt.AlignTop
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 56
            implicitHeight: 56
            radius: 16
            color: node.accent ? "#0b3a7a" : "#06244f"
            border.color: node.accent ? "#3d8bff" : "#1a4c8f"
            Image {
                anchors.centerIn: parent
                source: node.icon
                sourceSize: Qt.size(28, 28)
            }
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: node.label
            font.pixelSize: 14
            color: guide.textBody
        }
    }

    // Line between two stops, with an optional caption and an arrowhead.
    component Link: Item {
        id: link
        property string label: ""
        property color tint: "#2f6bc0"
        Layout.fillWidth: true
        Layout.minimumWidth: 28
        Layout.alignment: Qt.AlignTop
        implicitHeight: 56
        Rectangle {
            id: line
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 6
            anchors.rightMargin: 8
            height: 2
            radius: 1
            color: link.tint
        }
        // Chevron: two edges of a square turned 45 degrees.
        Item {
            width: 9; height: 9
            rotation: 45
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: parent.right
            anchors.rightMargin: 9
            Rectangle { anchors.top: parent.top; anchors.right: parent.right; width: parent.width; height: 2; color: link.tint }
            Rectangle { anchors.top: parent.top; anchors.right: parent.right; width: 2; height: parent.height; color: link.tint }
        }
        Label {
            anchors.horizontalCenter: line.horizontalCenter
            anchors.bottom: line.top
            anchors.bottomMargin: 6
            text: link.label
            visible: text.length > 0
            font.pixelSize: 13
            color: guide.textMuted
        }
    }

    // "Good" / "Catch" line under a route.
    component Verdict: RowLayout {
        id: verdict
        property bool positive: true
        property string note: ""
        spacing: 12
        Layout.fillWidth: true
        Rectangle {
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 7
            implicitWidth: 8
            implicitHeight: 8
            radius: 4
            color: verdict.positive ? guide.good : guide.catchTint
        }
        Label {
            Layout.fillWidth: true
            text: "<b>" + (verdict.positive ? qsTr("Good") : qsTr("Catch")) + "</b>&nbsp;&nbsp;" + verdict.note
            textFormat: Text.StyledText
            wrapMode: Text.Wrap
            font.pixelSize: 16
            lineHeight: 1.15
            color: guide.textBody
        }
    }

    // A route to the console: name, tag, diagram, verdicts, where to find it.
    component Route: Rectangle {
        id: route
        property string name: ""
        property string tag: ""
        property color tagTint: "#5aa9ff"
        property string intro: ""
        property string where: ""
        default property alias content: extra.data
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: routeColumn.implicitHeight + 56
        radius: 18
        color: "#031a40"
        border.color: guide.hairline

        ColumnLayout {
            id: routeColumn
            anchors.fill: parent
            anchors.margins: 28
            spacing: 18

            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                Label {
                    text: route.name
                    font.pixelSize: 26
                    font.weight: Font.DemiBold
                    color: guide.textStrong
                }
                C.Chip {
                    text: route.tag
                    tint: route.tagTint
                }
                Item { Layout.fillWidth: true }
            }
            Label {
                Layout.fillWidth: true
                // Same height in both columns so the two diagrams line up.
                Layout.minimumHeight: route.width > 560 ? 3 * 32 : 0
                text: route.intro
                textFormat: Text.StyledText
                wrapMode: Text.Wrap
                font.pixelSize: 16
                lineHeight: 1.15
                color: guide.textBody
            }
            ColumnLayout {
                id: extra
                Layout.fillWidth: true
                spacing: 12
            }
            Item { Layout.fillHeight: true }
            Label {
                Layout.fillWidth: true
                text: route.where
                wrapMode: Text.Wrap
                font.pixelSize: 14
                color: guide.textMuted
            }
        }
    }

    // Section heading with a one-line summary.
    component Heading: ColumnLayout {
        id: heading
        property string text: ""
        property string summary: ""
        Layout.fillWidth: true
        Layout.topMargin: 40
        Layout.bottomMargin: 10
        spacing: 6
        Label {
            text: heading.text
            font.pixelSize: 26
            font.weight: Font.DemiBold
            color: guide.textStrong
        }
        Label {
            Layout.fillWidth: true
            text: heading.summary
            visible: text.length > 0
            wrapMode: Text.Wrap
            font.pixelSize: 16
            color: guide.textMuted
        }
    }

    // One feature: icon, what it does, where to find it.
    component FeatureRow: ColumnLayout {
        id: row
        property string icon: ""
        property string title: ""
        property string body: ""
        property string where: ""
        property string actionText: ""
        signal action()
        Layout.fillWidth: true
        spacing: 0

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: guide.hairline }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 22
            Layout.bottomMargin: 22
            spacing: 22

            Rectangle {
                Layout.alignment: Qt.AlignTop
                implicitWidth: 48
                implicitHeight: 48
                radius: 14
                color: "#06244f"
                border.color: "#1a4c8f"
                Image {
                    anchors.centerIn: parent
                    source: row.icon
                    sourceSize: Qt.size(24, 24)
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 6
                Label {
                    text: row.title
                    font.pixelSize: 19
                    font.weight: Font.DemiBold
                    color: guide.textStrong
                }
                Label {
                    Layout.fillWidth: true
                    text: row.body
                    wrapMode: Text.Wrap
                    font.pixelSize: 16
                    lineHeight: 1.18
                    color: guide.textBody
                }
            }
            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 340
                Layout.maximumWidth: 340
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    text: row.where
                    horizontalAlignment: Text.AlignRight
                    wrapMode: Text.Wrap
                    font.pixelSize: 14
                    lineHeight: 1.15
                    color: guide.textMuted
                }
                C.Button {
                    Layout.alignment: Qt.AlignRight
                    visible: row.actionText.length > 0
                    text: row.actionText
                    flat: true
                    onClicked: row.action()
                    Material.roundedScale: Material.SmallScale
                }
            }
        }
    }

    // ------------------------------------------------------------------ page

    Item {
        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 24
            contentWidth: width
            contentHeight: column.implicitHeight + 24
            clip: true
            focus: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            function scrollBy(dy) {
                contentY = Math.max(0, Math.min(contentHeight - height, contentY + dy));
            }
            Keys.onUpPressed: scrollBy(-120)
            Keys.onDownPressed: scrollBy(120)
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_PageUp) { scrollBy(-height * 0.9); event.accepted = true; }
                else if (event.key === Qt.Key_PageDown) { scrollBy(height * 0.9); event.accepted = true; }
            }

            ColumnLayout {
                id: column
                width: Math.min(flick.width - 16, 1180)
                x: (flick.width - width) / 2
                spacing: 0

                // ---------------------------------------------------------- intro
                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: 12
                    text: qsTr("Play your own PlayStation from another house.")
                    wrapMode: Text.Wrap
                    font.pixelSize: 36
                    font.weight: Font.Bold
                    color: guide.textStrong
                }
                Label {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 820
                    Layout.topMargin: 12
                    text: qsTr("pcsplay streams a PS4 or PS5 to this PC, and it is built for the hard case: a console far away, reached over mobile data or networks where Remote Play usually fails. Here is how it gets through, and what else it adds.")
                    wrapMode: Text.Wrap
                    font.pixelSize: 18
                    lineHeight: 1.2
                    color: guide.textBody
                }

                // ---------------------------------------------------------- routes
                Heading {
                    text: qsTr("Two Ways to Reach Your Console")
                    summary: qsTr("Each console tile is marked with the route it uses. Try PSN first; use the tunnel when PSN can't get through.")
                }

                GridLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 12
                    columns: column.width > 940 ? 2 : 1
                    columnSpacing: 20
                    rowSpacing: 20

                    Route {
                        name: qsTr("Via PSN")
                        tag: qsTr("No extra software")
                        intro: qsTr("Sony's servers introduce your PC to the console. Then the two try to open a direct link through both routers.")
                        where: qsTr("Home screen: the tile marked Via PSN")

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 14
                            Layout.bottomMargin: 6
                            spacing: 0
                            Node { icon: "qrc:/icons/guide-pc.svg"; label: qsTr("Your PC") }
                            Link { label: qsTr("asks") }
                            Node { icon: "qrc:/icons/guide-cloud.svg"; label: qsTr("PSN"); accent: true }
                            Link { label: qsTr("then direct") }
                            Node { icon: "qrc:/icons/guide-console.svg"; label: qsTr("Console") }
                        }
                        Verdict { positive: true; note: qsTr("opens <b>your own</b> PSN profile on the console.") }
                        Verdict { positive: false; note: qsTr("often fails on mobile data and on ISPs that share one address between many customers (carrier-grade NAT, such as Jio).") }
                    }

                    Route {
                        name: qsTr("Via Tailscale")
                        tag: qsTr("Most reliable")
                        tagTint: guide.good
                        intro: qsTr("A free, encrypted private network that gets through where a direct link can't. The console can't run Tailscale, so a Windows PC next to it acts as a <b>bridge</b>.")
                        where: qsTr("Home screen: the Connect PS5 button and the status line under the top bar")

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 14
                            Layout.bottomMargin: 6
                            spacing: 0
                            Node { icon: "qrc:/icons/guide-pc.svg"; label: qsTr("Your PC") }
                            Link { label: qsTr("encrypted"); tint: "#2e9e6c" }
                            Node { icon: "qrc:/icons/guide-shield.svg"; label: qsTr("Tailscale"); accent: true }
                            Link { tint: "#2e9e6c" }
                            Node { icon: "qrc:/icons/guide-pc.svg"; label: qsTr("Bridge PC") }
                            Link { label: qsTr("home Wi-Fi") }
                            Node { icon: "qrc:/icons/guide-console.svg"; label: qsTr("Console") }
                        }
                        Verdict { positive: true; note: qsTr("works on mobile data and carrier-grade NAT. To pcsplay, the console looks like it's on your own network.") }
                        Verdict { positive: false; note: qsTr("needs a Windows PC at the console's house, switched on and running the bridge.") }
                    }
                }

                // Why Tailscale: the question every new user asks.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 20
                    implicitHeight: whyColumn.implicitHeight + 48
                    radius: 18
                    color: "#021433"
                    border.color: guide.hairline
                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 20
                        anchors.topMargin: 24
                        anchors.bottomMargin: 24
                        width: 3
                        radius: 2
                        color: "#3d8bff"
                    }
                    ColumnLayout {
                        id: whyColumn
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 42
                        anchors.rightMargin: 28
                        spacing: 8
                        Label {
                            text: qsTr("Why Tailscale?")
                            font.pixelSize: 19
                            font.weight: Font.DemiBold
                            color: guide.textStrong
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Remote Play needs your PC and the console to reach each other directly. When neither side can open router ports, as on mobile data, there is no direct path and PSN can only give up. Tailscale builds an encrypted path through those networks, and the bridge shares only the console's address over it, nothing else on that home network.")
                            wrapMode: Text.Wrap
                            font.pixelSize: 16
                            lineHeight: 1.18
                            color: guide.textBody
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: qsTr("Either way, the console must be on, or in rest mode with Stay Connected to the Internet and Enable Turning On PS5 from Network turned on.")
                            wrapMode: Text.Wrap
                            font.pixelSize: 14
                            color: guide.textMuted
                        }
                    }
                }

                // ---------------------------------------------------------- connection
                Heading {
                    text: qsTr("Staying Connected")
                    summary: qsTr("Know what is wrong before you start guessing.")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-pulse.svg"
                    title: qsTr("Tunnel Status at a Glance")
                    body: qsTr("The line under the top bar shows whether Tailscale is on, whether the bridge PC is online, whether the console was found, and whether the link is direct (fast) or relayed (slower).")
                    where: qsTr("Home screen, under the top bar, once Tailscale is set up")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-message.svg"
                    title: qsTr("Clear Messages, Automatic Retry")
                    body: qsTr("When a connection fails, pcsplay says why in plain words: the console is asleep, your network blocked the link, or the tunnel is down. PSN connections are retried on their own when another try can help.")
                    where: qsTr("Connection screens")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-wifi.svg"
                    title: qsTr("Network Check")
                    body: qsTr("Measures your internet speed, the delay to your console, Wi-Fi signal and packet loss, then tells you what to change for a smoother stream.")
                    where: qsTr("Settings → Frame Gen & Network")
                    actionText: qsTr("Open")
                    onAction: root.showSettingsDialog(9)
                }

                // ---------------------------------------------------------- picture
                Heading {
                    text: qsTr("Picture and Smoothness")
                    summary: qsTr("A stream that adapts to the connection you actually have.")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-gauge.svg"
                    title: qsTr("Automatic Bitrate")
                    body: qsTr("After each session of a minute or more, pcsplay checks how much of the stream was lost and picks a safer, or higher, starting bitrate for next time. It never goes above the bitrate you set.")
                    where: qsTr("Settings → Audio & Wi-Fi → Automatic Bitrate")
                    actionText: qsTr("Open")
                    onAction: root.showSettingsDialog(3)
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-bars.svg"
                    title: qsTr("Connection Quality Overlay")
                    body: qsTr("While streaming, the stats overlay rates the connection as good, fair or poor, and shows the starting bitrate and whether Automatic Bitrate lowered it.")
                    where: qsTr("Settings → Audio & Wi-Fi → Show Stream Stats During Gameplay")
                    actionText: qsTr("Open")
                    onAction: root.showSettingsDialog(3)
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-layers.svg"
                    title: qsTr("Frame Generation")
                    body: qsTr("Makes a 60 fps stream look like 120 fps or more on a high refresh rate screen by creating in-between frames: built-in or AMD FSR 3.1 on any GPU, NVIDIA Video Frame Generation on RTX 40/50, or the driver features NVIDIA Smooth Motion and AMD Fluid Motion Frames. Great for story games; turn it off for competitive play, because it adds input delay.")
                    where: qsTr("Settings → Frame Gen & Network, or the in-stream menu")
                    actionText: qsTr("Open")
                    onAction: root.showSettingsDialog(9)
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-chip.svg"
                    title: qsTr("Dedicated GPU on Laptops")
                    body: qsTr("On laptops with two graphics chips, pcsplay can ask Windows to run it on the faster dedicated GPU, which decodes and smooths the stream better.")
                    where: qsTr("Settings → Frame Gen & Network → GPU")
                    actionText: qsTr("Open")
                    onAction: root.showSettingsDialog(9)
                }

                // ---------------------------------------------------------- tools
                Heading {
                    text: qsTr("Tools")
                    summary: qsTr("Extras for playing, and for keeping what you played.")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-replay.svg"
                    title: qsTr("Instant Replay")
                    body: qsTr("Keeps the last 5, 10 or 15 minutes of your stream and saves them as a video file when you ask, without slowing the game down.")
                    where: qsTr("In-stream menu → Save Replay")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-mouse.svg"
                    title: qsTr("Keyboard and Mouse")
                    body: qsTr("Mouse capture holds the cursor inside the stream window and reads raw mouse movement, without Windows pointer acceleration.")
                    where: qsTr("Stream window")
                }
                FeatureRow {
                    icon: "qrc:/icons/guide-capture.svg"
                    title: qsTr("Capture Card Viewer")
                    body: qsTr("Watch and hear a console connected to an HDMI capture card, with low delay.")
                    where: qsTr("Home screen → Capture")
                    actionText: qsTr("Open")
                    onAction: root.showCaptureView()
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: guide.hairline }

                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: 24
                    Layout.bottomMargin: 12
                    text: qsTr("Open this guide again any time with the help button on the home screen, or from Settings → Profiles & Logs.")
                    wrapMode: Text.Wrap
                    font.pixelSize: 14
                    color: guide.textMuted
                }
            }
        }
    }
}
