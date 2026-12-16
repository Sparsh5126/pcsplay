import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material

import org.streetpea.chiaking

import "controls" as C

// Home screen, laid out like a console home menu:
// a row of large console tiles, a hero area for the selected console and a button-hint bar.
Pane {
    padding: 0
    id: consolePane

    readonly property color textHi: "#ffffff"
    readonly property color textLo: "#a8bbdb"
    readonly property color good: "#5fe0a0"
    readonly property color warn: "#ffcf66"
    readonly property color psn: "#7ab8ff"
    readonly property var current: hostsView.currentItem ? hostsView.currentItem.host : null
    readonly property int visibleCount: {
        let n = 0;
        for (let i = 0; i < Chiaki.hosts.length; i++)
            if (Chiaki.hosts[i].display) n++;
        return n;
    }

    function statusText(h) {
        if (!h) return "";
        // pcsplay: say which route a tile uses, since PSN opens the signed-in PSN account's profile
        // while a direct (LAN/VPN) connection opens the profile the console was paired from
        if (h.duid && !h.discovered) return qsTr("Via PSN · opens your PSN account's profile");
        if (h.duid && h.discovered) return qsTr("Ready to register automatically");
        if (h.state === "ready") return qsTr("On · direct (paired profile)");
        if (h.state === "standby") return qsTr("Rest mode · direct");
        if (h.manual) return qsTr("Not answering right now · direct route");
        return qsTr("Not found on your network");
    }
    // Short route label for a tile, so two tiles of the same console can be told apart
    function routeLabel(h) {
        if (!h) return "";
        if (h.duid && !h.discovered) return qsTr("Via PSN");
        if (h.discovered) return qsTr("This network");
        return qsTr("Direct");
    }
    function statusColor(h) {
        if (!h) return textLo;
        if (h.duid) return psn;
        if (h.state === "ready") return good;
        if (h.state === "standby") return warn;
        return textLo;
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#003791" }
                GradientStop { position: 0.5; color: "#001a4d" }
                GradientStop { position: 1.0; color: "#000a1f" }
            }
        }
        // Soft light behind the selected tile, tinted by its status
        Rectangle {
            width: parent.width * 0.9
            height: width
            radius: width / 2
            x: parent.width * 0.35
            y: -height * 0.55
            opacity: 0.32
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#0070D1" }
                GradientStop { position: 1.0; color: "transparent" }
            }
            Behavior on opacity { NumberAnimation { duration: 400 } }
        }
    }

    StackView.onActivated: {
        forceActiveFocus(Qt.TabFocusReason);
        if(!Chiaki.autoConnect && !root.initialAsk && !Chiaki.window.directStream)
        {
            root.initialAsk = true;
            if(Chiaki.settings.featureGuideSeen < 1)
                root.showFeaturesDialog();
            else if(Chiaki.settings.addSteamShortcutAsk && (typeof Chiaki.createSteamShortcut === "function"))
                root.showRemindDialog(qsTr("Official Steam artwork + controller layout"), qsTr("Would you like to either create a new non-Steam game for pcsplay\nor update an existing non-Steam game with the official artwork and controller layout?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, click the button or press R3 from the main menu.)"), false, () => root.showSteamShortcutDialog(true));
            else if(Chiaki.settings.remotePlayAsk)
            {
                if(!Chiaki.settings.psnRefreshToken || !Chiaki.settings.psnAuthToken || !Chiaki.settings.psnAuthTokenExpiry || !Chiaki.settings.psnAccountId)
                    root.showRemindDialog(qsTr("Remote Play via PSN"), qsTr("Would you like to connect to PSN?\nThis enables:\n- Automatic registration\n- Playing outside of your home network without port forwarding?") + "\n\n" + qsTr("(Note: If you select no now and want to do this later, go to the Config section of the settings.)"), true, () => root.showPSNTokenDialog(false));
                else
                    Chiaki.settings.remotePlayAsk = false;
            }
        }
    }

    function stepSelection(forward) {
        if (!hostsView.currentItem || !hostsView.currentItem.visible)
            return;
        for (let i = 0; i < hostsView.count; i++) {
            if (forward) hostsView.incrementCurrentIndex(); else hostsView.decrementCurrentIndex();
            if (hostsView.currentItem.visible)
                break;
        }
    }
    Keys.onLeftPressed: stepSelection(false)
    Keys.onRightPressed: stepSelection(true)
    Keys.onUpPressed: stepSelection(false)
    Keys.onDownPressed: stepSelection(true)
    Keys.onMenuPressed: root.showSettingsDialog()
    Keys.onReturnPressed: if (hostsView.currentItem) hostsView.currentItem.connectToHost()
    Keys.onYesPressed: if (hostsView.currentItem) hostsView.currentItem.wakeUpHost()
    Keys.onNoPressed: if (hostsView.currentItem) hostsView.currentItem.deleteHost()
    Keys.onEscapePressed: root.showConfirmDialog(qsTr("Quit"), qsTr("Are you sure you want to quit?"), () => Qt.quit())
    Keys.onPressed: (event) => {
        if (event.modifiers)
            return;
        switch (event.key) {
        case Qt.Key_PageUp:
            if (hostsView.currentItem) hostsView.currentItem.setConsolePin();
            event.accepted = true;
            break;
        case Qt.Key_PageDown:
            if (Chiaki.settings.psnAuthToken) Chiaki.refreshPsnToken();
            event.accepted = true;
            break;
        case Qt.Key_F1:
            if (typeof Chiaki.createSteamShortcut === "function") root.showSteamShortcutDialog(false);
            event.accepted = true;
            break;
        case Qt.Key_F2:
            root.showManualHostDialog();
            event.accepted = true;
            break;
        }
    }

    // Round icon-or-text button for the top bar
    component TopIcon: RoundButton {
        property string tip: ""
        flat: true
        focusPolicy: Qt.NoFocus
        padding: 12
        icon.width: 30
        icon.height: 30
        font.pixelSize: 18
        Material.foreground: "#ffffff"
        ToolTip.visible: hovered && tip.length > 0
        ToolTip.text: tip
        ToolTip.delay: 250
    }

    // White pill (primary) / translucent pill (secondary) like console menus
    component PillButton: Button {
        id: pill
        property bool primary: false
        property string glyph: ""
        property string tip: ""
        ToolTip.visible: hovered && tip.length > 0
        ToolTip.text: tip
        ToolTip.delay: 250
        focusPolicy: Qt.NoFocus
        font.pixelSize: primary ? 22 : 18
        font.weight: primary ? Font.Bold : Font.DemiBold
        leftPadding: glyph ? 54 : 30
        rightPadding: 30
        topPadding: primary ? 16 : 12
        bottomPadding: primary ? 16 : 12
        contentItem: Label {
            text: pill.text
            font: pill.font
            color: pill.primary ? "#0a0f1a" : "#ffffff"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: height / 2
            color: pill.primary ? (pill.hovered ? "#e8eefc" : "#ffffff") : (pill.hovered ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.12))
            border.color: pill.primary ? "transparent" : Qt.rgba(1, 1, 1, 0.18)
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        Image {
            visible: pill.glyph.length > 0
            anchors {
                left: parent.left
                verticalCenter: parent.verticalCenter
                leftMargin: 18
            }
            width: 26
            height: 26
            sourceSize: Qt.size(width, height)
            source: pill.glyph
        }
    }

    // ------------------------------------------------------------------ Top bar
    RowLayout {
        id: topBar
        anchors {
            top: parent.top
            left: parent.left
            right: parent.right
            topMargin: 22
            leftMargin: 48
            rightMargin: 36
        }
        spacing: 10

        Label {
            text: "pcsplay"
            font.pixelSize: 28
            font.weight: Font.Bold
            font.letterSpacing: 0.5
            color: consolePane.textHi
        }
        Label {
            text: qsTr("Remote Play")
            font.pixelSize: 18
            color: consolePane.textLo
            Layout.leftMargin: 8
            Layout.alignment: Qt.AlignBaseline
        }
        Label {
            text: "v" + Qt.application.version
            font.pixelSize: 14
            color: consolePane.textLo
            Layout.leftMargin: 6
            Layout.alignment: Qt.AlignBaseline
        }

        Item { Layout.fillWidth: true }

        TopIcon {
            text: qsTr("Steam")
            tip: qsTr("Add pcsplay to Steam with artwork and a controller layout (L3)")
            visible: typeof Chiaki.createSteamShortcut === "function"
            onClicked: root.showSteamShortcutDialog(false)
        }
        TopIcon {
            icon.source: "qrc:/icons/discover-" + (Chiaki.discoveryEnabled ? "" : "off-") + "24px.svg"
            tip: Chiaki.discoveryEnabled ? qsTr("Looking for consoles on this Wi-Fi/network. Click to stop looking") : qsTr("Not looking for consoles on this network. Click to start")
            onClicked: Chiaki.discoveryEnabled = !Chiaki.discoveryEnabled
            opacity: Chiaki.discoveryEnabled ? 1.0 : 0.5
        }
        TopIcon {
            text: qsTr("PSN")
            icon.source: "qrc:/icons/refresh-24.svg"
            icon.width: 22
            icon.height: 22
            display: AbstractButton.TextBesideIcon
            tip: qsTr("Ask PSN again for the consoles on your account, for playing from anywhere (R1)")
            visible: Chiaki.settings.psnAuthToken
            onClicked: Chiaki.refreshPsnToken()
        }
        TopIcon {
            icon.source: "qrc:/icons/add-24px.svg"
            tip: qsTr("Add a console by its IP address, e.g. one reached through Tailscale (F2)")
            onClicked: root.showManualHostDialog()
        }
        TopIcon {
            text: qsTr("PS Remote Play")
            tip: qsTr("Open Sony's PS Remote Play app")
            visible: Chiaki.sonyRemotePlayPath.length > 0
            onClicked: Chiaki.openSonyRemotePlay()
        }
        TopIcon {
            text: qsTr("Capture")
            tip: qsTr("Watch and play a console plugged into an HDMI capture card")
            onClicked: root.showCaptureView()
        }
        TopIcon {
            text: qsTr("Network")
            tip: qsTr("Test your internet, check delay to the console, and set frame generation, GPU and instant replay")
            onClicked: root.showSettingsDialog(9)
        }
        TopIcon {
            icon.source: "qrc:/icons/help-24.svg"
            icon.width: 26
            icon.height: 26
            tip: qsTr("Guide: what pcsplay can do and how to play a console in another house")
            onClicked: root.showFeaturesDialog()
        }
        TopIcon {
            id: settingsButton
            icon.source: "qrc:/icons/settings-20px.svg"
            tip: qsTr("All settings: video quality, controls, audio, PSN account (Options)")
            onClicked: root.showSettingsDialog()
        }
        Label {
            id: clock
            font.pixelSize: 22
            font.weight: Font.DemiBold
            color: consolePane.textHi
            Layout.leftMargin: 14
            Layout.rightMargin: 6
            text: Qt.formatTime(new Date(), Qt.locale().timeFormat(Locale.ShortFormat))
            Timer {
                interval: 10000
                running: true
                repeat: true
                onTriggered: clock.text = Qt.formatTime(new Date(), Qt.locale().timeFormat(Locale.ShortFormat))
            }
        }
        TopIcon {
            icon.source: "qrc:/icons/power-24.svg"
            icon.width: 26
            icon.height: 26
            tip: qsTr("Close pcsplay")
            onClicked: root.showConfirmDialog(qsTr("Quit"), qsTr("Are you sure you want to quit?"), () => Qt.quit())
        }
    }

    // ------------------------------------------------------------------ Remote PS5 row (pcsplay)
    // Its own line under the top bar, so the top bar's buttons (Settings, Quit) always fit.
    RowLayout {
        id: tunnelBar
        visible: Chiaki.playPs5Available || Chiaki.tunnelLevel > 0
        anchors {
            top: topBar.bottom
            left: parent.left
            right: parent.right
            topMargin: 10
            leftMargin: 48
            rightMargin: 36
        }
        spacing: 14

        // Start the Tailscale tunnel to the remote PS5 (runs ps5-bridge\Play-PS5.cmd)
        PillButton {
            text: qsTr("Connect PS5")
            glyph: "qrc:/icons/tunnel-24.svg"
            font.pixelSize: 16
            topPadding: 8
            bottomPadding: 8
            leftPadding: 50
            rightPadding: 22
            tip: qsTr("Turn on Tailscale and find the PS5 through the bridge PC at its house. Use this when PSN can't connect")
            visible: Chiaki.playPs5Available
            onClicked: Chiaki.runPlayPs5()
        }

        // Tailscale route at a glance (tunnel, bridge laptop, console)
        C.StatusMark {
            visible: Chiaki.tunnelLevel > 0
            status: Chiaki.tunnelLevel >= 3 ? 0 : (Chiaki.tunnelLevel === 2 ? 2 : 1)
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20
        }
        Label {
            visible: Chiaki.tunnelLevel > 0
            text: Chiaki.tunnelStatus
            HoverHandler { id: tunnelHover }
            ToolTip.visible: tunnelHover.hovered
            ToolTip.delay: 400
            ToolTip.text: qsTr("Tailscale tunnel to the console's house. Green: ready. Yellow: partly ready (e.g. relayed, slower). Red: not connected")
            color: Chiaki.tunnelLevel >= 3 ? consolePane.good : (Chiaki.tunnelLevel === 2 ? consolePane.warn : "#ef9a9a")
            font.pixelSize: 14
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
        }
    }

    // ------------------------------------------------------------------ Tile row
    ListView {
        id: hostsView
        orientation: ListView.Horizontal
        keyNavigationWraps: true
        anchors {
            top: tunnelBar.visible ? tunnelBar.bottom : topBar.bottom
            left: parent.left
            right: parent.right
            topMargin: tunnelBar.visible ? 26 : 48
        }
        height: 290
        leftMargin: 48
        rightMargin: 48
        spacing: 22
        clip: false
        model: Chiaki.hosts
        highlightMoveDuration: 180
        preferredHighlightBegin: 48
        preferredHighlightEnd: width * 0.6
        highlightRangeMode: ListView.ApplyRange
        onCountChanged: {
            if(!hostsView.currentItem)
                hostsView.incrementCurrentIndex();
            if(!hostsView.currentItem)
                return;
            if(!hostsView.currentItem.visible)
            {
                for(var i = 0; i < hostsView.count; i++)
                {
                    hostsView.incrementCurrentIndex()
                    if(hostsView.currentItem.visible)
                        break;
                }
            }
        }

        delegate: Item {
            id: delegate
            readonly property var host: modelData
            readonly property bool isCurrent: ListView.isCurrentItem
            visible: modelData.display
            width: modelData.display ? (isCurrent ? 260 : 200) : 0
            height: hostsView.height
            Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

            function connectToHost() {
                if(modelData.discovered)
                    Chiaki.connectToHost(index, modelData.name);
                else
                    Chiaki.connectToHost(index);
            }
            function wakeUpHost() {
                if(!modelData.discovered && !modelData.duid)
                    Chiaki.wakeUpHost(index);
            }
            function deleteHost() {
                if (modelData.manual)
                    root.showConfirmDialog(qsTr("Delete Console"), qsTr("Are you sure you want to delete this console?"), () => {Chiaki.deleteHost(index)});
                else if (modelData.discovered && !modelData.registered)
                    root.showConfirmDialog(qsTr("Hide Console"), qsTr("Are you sure you want to hide this console?") + "\n\n" + qsTr("Note: You can unhide from the Consoles section of the Settings under Hidden Consoles"), () => Chiaki.hideHost(modelData.mac, modelData.name));
            }
            function setConsolePin() {
                root.showConsolePinDialog(index);
            }

            Rectangle {
                id: tile
                width: parent.width
                height: width
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -12
                radius: 26
                gradient: Gradient {
                    GradientStop { position: 0.0; color: modelData.ps5 ? "#1662c4" : "#11478f" }
                    GradientStop { position: 1.0; color: modelData.ps5 ? "#062a66" : "#051f4d" }
                }
                border.width: delegate.isCurrent ? 4 : 1
                border.color: delegate.isCurrent ? "#ffffff" : Qt.rgba(1, 1, 1, 0.12)
                opacity: delegate.isCurrent ? 1.0 : 0.75
                Behavior on opacity { NumberAnimation { duration: 160 } }

                Image {
                    anchors.centerIn: parent
                    width: parent.width * 0.62
                    height: width
                    fillMode: Image.PreserveAspectFit
                    source: "image://svg/console-ps" + (modelData.ps5 ? "5" : "4") + (modelData.state == "standby" ? "#light_standby" : "#light_on")
                    sourceSize: Qt.size(width, height)
                }
                // route badge (Via PSN / Direct / This network)
                Rectangle {
                    anchors { left: parent.left; top: parent.top; margins: 14 }
                    height: 26
                    width: routeText.implicitWidth + 20
                    radius: 13
                    color: modelData.duid && !modelData.discovered ? Qt.rgba(0.42, 0.66, 1, 0.22) : Qt.rgba(1, 1, 1, 0.14)
                    border.width: 1
                    border.color: modelData.duid && !modelData.discovered ? Qt.rgba(0.55, 0.75, 1, 0.55) : Qt.rgba(1, 1, 1, 0.28)
                    Label {
                        id: routeText
                        anchors.centerIn: parent
                        text: consolePane.routeLabel(modelData)
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        font.letterSpacing: 0.3
                        color: "#f2f5fa"
                    }
                }
                // status dot
                Rectangle {
                    anchors { right: parent.right; top: parent.top; margins: 20 }
                    width: 14; height: 14; radius: 7
                    color: consolePane.statusColor(modelData)
                }
                Label {
                    anchors { left: parent.left; bottom: parent.bottom; margins: 16 }
                    text: modelData.ps5 ? "PS5" : "PS4"
                    font.pixelSize: 15
                    font.weight: Font.Bold
                    color: Qt.rgba(1, 1, 1, 0.7)
                }
                MouseArea {
                    id: tileMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (delegate.isCurrent)
                            delegate.connectToHost();
                        else
                            hostsView.currentIndex = index;
                    }
                    cursorShape: Qt.PointingHandCursor
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 400
                    ToolTip.text: (modelData.duid
                            ? qsTr("PSN route: connects through Sony's servers from anywhere and opens your own profile. Can fail on mobile data or Jio-style networks.")
                            : modelData.manual
                                ? qsTr("Direct route to a saved address (for example through Tailscale). Opens the profile that linked this PC to the console.")
                                : qsTr("Found on this network. Direct and fastest."))
                        + "\n" + (delegate.isCurrent ? qsTr("Click to play.") : qsTr("Click to select, click again to play."))
                }
            }
            Label {
                anchors {
                    top: tile.bottom
                    topMargin: 12
                    horizontalCenter: tile.horizontalCenter
                }
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                visible: !delegate.isCurrent
                text: modelData.name ? modelData.name : (modelData.ps5 ? "PS5" : "PS4")
                font.pixelSize: 16
                color: consolePane.textLo
            }
        }

        footer: Item {
            width: (200 + 22) * 2
            height: hostsView.height
            Rectangle {
                x: 222 + 22
                width: 200
                height: 200
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -12
                radius: 26
                color: captureArea.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.06)
                border.color: Qt.rgba(1, 1, 1, 0.18)
                Column {
                    anchors.centerIn: parent
                    spacing: 8
                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 52
                        height: 52
                        sourceSize: Qt.size(104, 104)
                        source: "qrc:/icons/play-48.svg"
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Capture card")
                        font.pixelSize: 16
                        color: consolePane.textLo
                    }
                }
                MouseArea {
                    id: captureArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.showCaptureView()
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 400
                    ToolTip.text: qsTr("Watch and play a console plugged into an HDMI capture card")
                }
            }
            Rectangle {
                x: 22
                width: 200
                height: 200
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: -12
                radius: 26
                color: addArea.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.06)
                border.color: Qt.rgba(1, 1, 1, 0.18)
                Column {
                    anchors.centerIn: parent
                    spacing: 8
                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 52
                        height: 52
                        sourceSize: Qt.size(104, 104)
                        source: "qrc:/icons/plus-48.svg"
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("Add console")
                        font.pixelSize: 16
                        color: consolePane.textLo
                    }
                }
                MouseArea {
                    id: addArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.showManualHostDialog()
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 400
                    ToolTip.text: qsTr("Add a console by its IP address, e.g. one in another house reached through Tailscale")
                }
            }
        }
    }

    // ------------------------------------------------------------------ Hero / details
    ColumnLayout {
        id: hero
        visible: !!consolePane.current
        anchors {
            top: hostsView.bottom
            left: parent.left
            right: parent.right
            topMargin: 4
            leftMargin: 56
            rightMargin: 56
        }
        spacing: 12

        Label {
            text: consolePane.current ? (consolePane.current.name ? consolePane.current.name : (consolePane.current.ps5 ? "PS5" : "PS4")) : ""
            font.pixelSize: 46
            font.weight: Font.Bold
            color: consolePane.textHi
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
        RowLayout {
            spacing: 10
            Rectangle {
                width: 10; height: 10; radius: 5
                color: consolePane.statusColor(consolePane.current)
            }
            Label {
                text: consolePane.statusText(consolePane.current)
                font.pixelSize: 19
                color: consolePane.statusColor(consolePane.current)
            }
            Label {
                visible: !!consolePane.current && !!consolePane.current.mac
                text: "·  " + (consolePane.current && consolePane.current.registered ? qsTr("Registered") : qsTr("Not registered"))
                font.pixelSize: 19
                color: consolePane.textLo
            }
            Label {
                visible: !!consolePane.current && !!consolePane.current.address
                text: "·  " + (Chiaki.settings.streamerMode ? qsTr("address hidden") : (consolePane.current ? consolePane.current.address : ""))
                font.pixelSize: 19
                color: consolePane.textLo
            }
            Label {
                visible: !!consolePane.current && !consolePane.current.duid && !!consolePane.current.discovered && !!consolePane.current.app
                text: "·  " + qsTr("Playing %1").arg(consolePane.current ? consolePane.current.app : "")
                font.pixelSize: 19
                color: consolePane.textLo
            }
        }
        // Explain the PSN-only case, which is what most "my console isn't showing" reports are.
        Label {
            visible: !!consolePane.current && !!consolePane.current.duid && !consolePane.current.discovered
            Layout.fillWidth: true
            Layout.maximumWidth: 900
            wrapMode: Text.WordWrap
            font.pixelSize: 16
            color: consolePane.textLo
            text: qsTr("Connects over the internet through PSN, so it works wherever the console is. Starting a stream takes up to a minute. The console needs to be on, or in rest mode with \"Stay connected to the internet\" turned on.")
        }

        RowLayout {
            Layout.topMargin: 14
            spacing: 14
            PillButton {
                primary: true
                text: consolePane.current && (consolePane.current.registered || consolePane.current.duid) ? qsTr("Play") : qsTr("Register")
                Layout.preferredWidth: 220
                tip: text === qsTr("Play") ? qsTr("Start streaming this console (Enter / Cross)")
                                           : qsTr("Link this PC to the console with the code from the console's Remote Play settings")
                onClicked: if (hostsView.currentItem) hostsView.currentItem.connectToHost()
            }
            PillButton {
                text: qsTr("Wake up")
                glyph: root.controllerButton("pyramid")
                tip: qsTr("Turn the console on from rest mode")
                visible: !!consolePane.current && consolePane.current.registered && !consolePane.current.duid && !consolePane.current.discovered
                onClicked: if (hostsView.currentItem) hostsView.currentItem.wakeUpHost()
            }
            PillButton {
                text: qsTr("Console PIN")
                glyph: "qrc:/icons/l1.svg"
                tip: qsTr("Set the PIN asked for by the console's login (only if your profile has a passcode)")
                visible: !!consolePane.current && consolePane.current.registered
                onClicked: if (hostsView.currentItem) hostsView.currentItem.setConsolePin()
            }
            PillButton {
                text: consolePane.current && consolePane.current.manual ? qsTr("Delete") : qsTr("Hide")
                glyph: root.controllerButton("box")
                tip: consolePane.current && consolePane.current.manual ? qsTr("Remove this saved address from pcsplay. The console itself isn't changed")
                                                                       : qsTr("Hide this console from the home screen")
                visible: !!consolePane.current && (consolePane.current.manual || (consolePane.current.discovered && !consolePane.current.registered))
                onClicked: if (hostsView.currentItem) hostsView.currentItem.deleteHost()
            }
        }
    }

    // Empty state
    ColumnLayout {
        anchors {
            top: hostsView.bottom
            left: parent.left
            leftMargin: 56
        }
        width: Math.min(parent.width - 112, 820)
        visible: consolePane.visibleCount === 0
        spacing: 14
        Label {
            text: qsTr("No consoles yet")
            font.pixelSize: 40
            font.weight: Font.Bold
            color: consolePane.textHi
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: consolePane.textLo
            font.pixelSize: 18
            text: Chiaki.discoveryEnabled
                ? qsTr("Turn your PlayStation on (or put it in rest mode with Remote Play enabled) on the same network as this PC. You can also add it by IP address, or sign in to PSN to play from anywhere.")
                : qsTr("Discovery is off. Turn it on at the top, add a console by IP address, or sign in to PSN to play from anywhere.")
        }
        RowLayout {
            spacing: 14
            Layout.topMargin: 8
            PillButton {
                primary: true
                text: qsTr("Add console")
                tip: qsTr("Add a console by its IP address")
                onClicked: root.showManualHostDialog()
            }
            PillButton {
                text: qsTr("Sign in to PSN")
                tip: qsTr("Sign in with your PlayStation account to play your console from anywhere")
                visible: !Chiaki.settings.psnAuthToken
                onClicked: root.showPSNTokenDialog(false)
            }
        }
    }

    // ------------------------------------------------------------------ Button hints
    Rectangle {
        id: hintBar
        anchors {
            left: parent.left
            right: parent.right
            bottom: parent.bottom
        }
        height: 64
        color: Qt.rgba(0, 0.03, 0.12, 0.55)

        RowLayout {
            anchors {
                fill: parent
                leftMargin: 48
                rightMargin: 36
            }
            spacing: 26

            Repeater {
                model: [
                    { icon: root.controllerButton("cross"), label: qsTr("Play") },
                    { icon: root.controllerButton("pyramid"), label: qsTr("Wake") },
                    { icon: root.controllerButton("box"), label: qsTr("Delete / Hide") },
                    { icon: "qrc:/icons/l1.svg", label: qsTr("PIN") },
                    { icon: "qrc:/icons/r3.svg", label: qsTr("Add console") },
                    { icon: "qrc:/icons/options.svg", label: qsTr("Settings") }
                ]
                RowLayout {
                    required property var modelData
                    spacing: 8
                    Image {
                        Layout.preferredWidth: 24
                        Layout.preferredHeight: 24
                        sourceSize: Qt.size(24, 24)
                        source: modelData.icon
                    }
                    Label {
                        text: modelData.label
                        font.pixelSize: 15
                        color: consolePane.textLo
                    }
                }
            }

            Item { Layout.fillWidth: true }

            C.Chip {
                readonly property var net: Chiaki.network
                text: net.linkType === "Wi-Fi" && net.wifiSignal >= 0
                    ? qsTr("Wi-Fi %1%  ·  %2 Mbps").arg(net.wifiSignal).arg(net.wifiLinkMbps.toFixed(0))
                    : net.linkType
                tint: net.linkType === "Wi-Fi" ? (net.wifiSignal >= 70 ? consolePane.good : consolePane.warn) : consolePane.good
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.showSettingsDialog(9)
                    hoverEnabled: true
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 400
                    ToolTip.text: qsTr("This PC's connection. Click for a speed test and tips")
                }
            }
        }
    }
}
