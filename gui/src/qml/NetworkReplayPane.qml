import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Window

import org.streetpea.chiaking

import "controls" as C

// Settings > Network & Replay
// Connection diagnostics, quality prediction, performance overlay, instant replay
// and frame-generation guidance.
Item {
    id: pane
    property alias flick: flick
    property Item firstItem: fgToggle

    readonly property var net: Chiaki.network
    readonly property color muted: "#93a7c8"
    readonly property color good: "#66d19e"
    readonly property color warn: "#ffcf66"
    readonly property color bad: "#ff7a7a"

    // Consoles we can ping (need an IP/hostname; PSN-only entries have none).
    readonly property var pingableHosts: {
        let list = [];
        const hosts = Chiaki.hosts;
        for (let i = 0; i < hosts.length; i++) {
            const h = hosts[i];
            if (h.address && h.display !== false)
                list.push({ name: h.name ? h.name : h.address, address: h.address, ps5: !!h.ps5 });
        }
        return list;
    }

    // ---- Quality prediction -------------------------------------------------
    // Rough, documented heuristic, not a guarantee:
    //   usable bandwidth = measured bandwidth * 0.7 (headroom for spikes + other traffic)
    //   tiers follow chiaki's default bitrates (1080p 15, 720p 10, 540p 6, 360p 2 Mbps)
    //   high latency/jitter knocks the rating down a level (input lag / stutter, not image quality).
    property int predictMode: 0 // 0 = home network, 1 = remote over internet
    property bool predictPs5: true

    function prediction() {
        let bw = 0, rtt = -1, jitter = 0, source = "";
        let notes = [];
        if (predictMode === 0) {
            if (net.linkType === "Wi-Fi" && net.wifiLinkMbps > 0) {
                // Real Wi-Fi throughput is typically about half the negotiated link rate.
                bw = net.wifiLinkMbps * 0.5;
                source = qsTr("Wi-Fi link %1 Mbps").arg(net.wifiLinkMbps.toFixed(0));
                if (net.wifiSignal >= 0 && net.wifiSignal < 60)
                    notes.push(qsTr("Wi-Fi signal is %1%. Move closer to the router or use 5 GHz.").arg(net.wifiSignal));
            } else if (net.linkType.indexOf("Ethernet") === 0) {
                bw = 500;
                source = qsTr("Wired Connection");
            }
            if (net.consoleLatencyMs >= 0) {
                rtt = net.consoleLatencyMs;
                jitter = net.consoleJitterMs;
            } else {
                notes.push(qsTr("Measure console latency above for a better estimate."));
            }
        } else {
            if (!net.hasResult)
                return null;
            bw = net.downloadMbps;
            rtt = net.latencyMs;
            jitter = net.jitterMs;
            source = qsTr("Internet download %1 Mbps").arg(net.downloadMbps.toFixed(0));
            notes.push(qsTr("Remote Play also depends on your console's home upload speed, which this test can't see."));
        }
        if (bw <= 0)
            return null;

        const usable = bw * 0.7;
        let tier, res, resIndex, fps = 60, bitrate;
        // Wi-Fi throughput swings a lot, so keep the bitrate conservative there.
        const maxBitrate = (predictMode === 0 && net.linkType === "Wi-Fi") ? 30 : 40;
        if (usable >= 22)      { tier = 3; res = "1080p"; resIndex = 4; bitrate = Math.round(Math.min(maxBitrate, Math.max(15, usable * 0.6))); }
        else if (usable >= 13) { tier = 2; res = "720p";  resIndex = 3; bitrate = 10; }
        else if (usable >= 8)  { tier = 1; res = "540p";  resIndex = 2; bitrate = 6; }
        else if (usable >= 3)  { tier = 0; res = "360p";  resIndex = 1; bitrate = 2; }
        else                   { tier = 0; res = "360p";  resIndex = 1; bitrate = 2; fps = 30; }

        let rating = tier;
        if (rtt < 0)
            rating = Math.min(rating, 2); // unknown latency: don't claim "Excellent"
        if (rtt > 80 || jitter > 15) {
            rating = Math.max(0, rating - 1);
            notes.push(qsTr("Latency %1 ms / jitter %2 ms: expect noticeable input lag.").arg(rtt.toFixed(0)).arg(jitter.toFixed(0)));
        } else if (rtt > 40 || jitter > 8) {
            notes.push(qsTr("Latency is OK but not ideal for fast competitive games."));
        }
        if (Chiaki.session && isFinite(Chiaki.session.averagePacketLoss) && Chiaki.session.averagePacketLoss > 0.02) {
            rating = Math.max(0, rating - 1);
            notes.push(qsTr("Current stream packet loss is %1%.").arg((Chiaki.session.averagePacketLoss * 100).toFixed(1)));
        }
        const labels = [qsTr("Poor"), qsTr("Fair"), qsTr("Good"), qsTr("Excellent")];
        const colors = [bad, warn, "#7cc4ff", good];
        return { rating: labels[rating], color: colors[rating], res: res, resIndex: resIndex, fps: fps,
                 bitrate: bitrate, source: source, notes: notes };
    }

    function applyPrediction(p) {
        if (!p)
            return;
        const s = Chiaki.settings;
        if (predictPs5) {
            if (predictMode === 0) { s.resolutionLocalPS5 = p.resIndex; s.fpsLocalPS5 = p.fps; s.bitrateLocalPS5 = p.bitrate * 1000; }
            else                  { s.resolutionRemotePS5 = p.resIndex; s.fpsRemotePS5 = p.fps; s.bitrateRemotePS5 = p.bitrate * 1000; }
        } else {
            if (predictMode === 0) { s.resolutionLocalPS4 = p.resIndex; s.fpsLocalPS4 = p.fps; s.bitrateLocalPS4 = p.bitrate * 1000; }
            else                  { s.resolutionRemotePS4 = p.resIndex; s.fpsRemotePS4 = p.fps; s.bitrateRemotePS4 = p.bitrate * 1000; }
        }
        appliedLabel.visible = true;
        appliedTimer.restart();
    }

    function fmt(v, digits) {
        return (v === undefined || v === null || v < 0 || !isFinite(v)) ? "–" : v.toFixed(digits);
    }

    Flickable {
        id: flick
        anchors {
            fill: parent
            topMargin: 20
            bottomMargin: 20
        }
        clip: true
        contentWidth: width
        contentHeight: column.implicitHeight + 40
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: column
            width: Math.min(flick.width - 60, 1180)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 20

            // ---------------------------------------------------------- Frame generation
            C.Card {
                id: fgCard
                Layout.fillWidth: true
                title: qsTr("Frame Generation")
                subtitle: qsTr("Shows extra in-between frames so motion looks smoother, e.g. 60 → 120 fps on a 120 Hz+ display. Every option adds some delay, because it has to wait for the next real frame.")

                readonly property int mode: Chiaki.window.frameGenMode
                readonly property var gpu: Chiaki.gpu
                readonly property bool vulkanOk: Chiaki.settings.rendererBackend === 0
                readonly property bool directOk: Chiaki.settings.directFrameMapping
                readonly property real refresh: Chiaki.window.displayRefreshRate
                readonly property int streamFps: Math.max(Chiaki.settings.fpsLocalPS5, 30)
                readonly property bool refreshOk: refresh >= streamFps * 1.3
                readonly property bool needsRestart: Chiaki.window.runtimeRendererBackend !== Chiaki.settings.rendererBackend
                property string renderGpu: Chiaki.window.renderGpuName()
                property string fsrStatus: Chiaki.window.fsrRuntimeStatus()
                // ---- Expected added delay, shown before turning an option on.
                // Interpolation can only show the in-between frame once the NEXT real frame has arrived,
                // and keeps pacing even by holding each real frame back half a frame (at 2x).
                // So the floor is half a stream frame: 8.3 ms at 60 fps, 16.7 ms at 30 fps.
                readonly property int planFps: Chiaki.session && Chiaki.window.streamFps > 0
                    ? (Chiaki.window.streamFps > 45 ? 60 : 30)
                    : (Chiaki.settings.fpsRemotePS5 >= 60 || Chiaki.settings.fpsLocalPS5 >= 60 ? 60 : 30)
                readonly property real halfFrameMs: 500 / planFps
                readonly property real frameMs: 1000 / planFps
                property string vfgStatus: Chiaki.window.nvidiaVfgStatus()
                readonly property int chosenMult: Chiaki.window.frameGenMultiplier
                // Highest multiplier the display can show for this stream (e.g. 144 Hz / 60 fps -> 2x).
                readonly property int displayMaxMult: Math.max(2, Math.min(4, Math.floor(refresh / planFps + 0.05)))
                function maxMultFor(m) { return m === 4 ? 2 : (m === 1 || m === 5 ? 4 : 2); }
                function effMult(m) { return Math.max(2, Math.min(chosenMult, displayMaxMult, maxMultFor(m))); }
                // Estimated generation work in ms for one batch: built-in ~1 ms (+0.5 per extra frame),
                // FSR ~2 ms, NVIDIA's AI model ~5 ms per generated frame (estimate; live value once running).
                function workMs(m, k) { return m === 1 ? 1 + 0.5 * (k - 2) : (m === 4 ? 2 : (m === 5 ? 5 * (k - 1) : 0)); }
                // Each real frame is held back (k-1)/k of a stream frame, plus the work.
                function delayFor(m, k) { return frameMs * (k - 1) / k + workMs(m, k); }
                function delayText(m) {
                    if (m === 0)
                        return qsTr("no added delay");
                    if (m === 2 || m === 3)   // driver features: same floor at 2x; vendors don't publish their processing time
                        return qsTr("at least +%1 ms").arg(Math.round(halfFrameMs));
                    const k = effMult(m);
                    const live = Chiaki.window.frameGenActive && mode === m;
                    const ms = live ? Chiaki.window.frameGenDelayMs : delayFor(m, k);
                    return qsTr("%1x · +%2 ms").arg(live ? Chiaki.window.frameGenEffectiveMultiplier : k).arg(Math.round(ms));
                }
                property string actionNote: ""
                function gpuNames(vendor) {
                    let out = [];
                    for (let i = 0; i < gpu.adapters.length; i++)
                        if (gpu.adapters[i].vendor === vendor)
                            out.push(gpu.adapters[i].name);
                    return out.join(", ");
                }
                function prefLabel(p) {
                    return p === 2 ? qsTr("High Performance") : (p === 1 ? qsTr("Power Saving") : qsTr("Let Windows Decide"));
                }

                GridLayout {
                    columns: 2
                    columnSpacing: 24
                    rowSpacing: 2
                    C.RadioButton {
                        id: fgToggle
                        text: qsTr("Off  ·  %1").arg(fgCard.delayText(0))
                        checked: fgCard.mode === 0
                        onToggled: if (checked) Chiaki.window.frameGenMode = 0
                    }
                    C.RadioButton {
                        text: qsTr("Built-in (any GPU, Vulkan)  ·  %1").arg(fgCard.delayText(1))
                        checked: fgCard.mode === 1
                        onToggled: if (checked) Chiaki.window.frameGenMode = 1
                    }
                    C.RadioButton {
                        text: qsTr("NVIDIA Smooth Motion (driver)  ·  %1").arg(fgCard.delayText(2))
                        checked: fgCard.mode === 2
                        onToggled: if (checked) Chiaki.window.frameGenMode = 2
                    }
                    C.RadioButton {
                        text: qsTr("AMD Fluid Motion Frames (driver)  ·  %1").arg(fgCard.delayText(3))
                        checked: fgCard.mode === 3
                        onToggled: if (checked) Chiaki.window.frameGenMode = 3
                    }
                    C.RadioButton {
                        text: qsTr("AMD FSR 3.1 (in app, any GPU, Vulkan)  ·  %1").arg(fgCard.delayText(4))
                        checked: fgCard.mode === 4
                        onToggled: if (checked) Chiaki.window.frameGenMode = 4
                    }
                    C.RadioButton {
                        text: qsTr("NVIDIA AI (Video Frame Generation, RTX 40/50)  ·  %1").arg(fgCard.delayText(5))
                        checked: fgCard.mode === 5
                        onToggled: if (checked) Chiaki.window.frameGenMode = 5
                    }
                }

                // ---- How many frames per real frame
                RowLayout {
                    visible: fgCard.mode === 1 || fgCard.mode === 4 || fgCard.mode === 5
                    spacing: 14
                    Label {
                        text: qsTr("Frames per Real Frame")
                        color: "#e6ecf7"
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: [2, 3, 4]
                        C.RadioButton {
                            required property int modelData
                            readonly property bool fits: modelData <= fgCard.displayMaxMult
                            readonly property bool methodOk: modelData <= fgCard.maxMultFor(fgCard.mode)
                            enabled: methodOk
                            checked: fgCard.chosenMult === modelData
                            onToggled: if (checked) Chiaki.window.frameGenMultiplier = modelData
                            text: qsTr("%1x  ·  +%2 ms%3").arg(modelData)
                                .arg(Math.round(fgCard.delayFor(fgCard.mode, modelData)))
                                .arg(!methodOk ? qsTr(" (not with FSR)")
                                     : (!fits ? qsTr(" (needs %1 Hz)").arg(modelData * fgCard.planFps) : ""))
                        }
                    }
                }
                Label {
                    visible: fgCard.mode === 1 || fgCard.mode === 4 || fgCard.mode === 5
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: pane.muted
                    font.pixelSize: 15
                    lineHeight: 1.3
                    Layout.maximumWidth: 920
                    text: qsTr("%1x means %2 fps on screen from a %3 fps stream. Your display (%4 Hz) can show up to %5x, so higher settings run at %5x. Each real frame waits (k-1)/k of a stream frame, so more frames means a bit more delay.%6")
                        .arg(fgCard.effMult(fgCard.mode)).arg(fgCard.effMult(fgCard.mode) * fgCard.planFps).arg(fgCard.planFps)
                        .arg(fgCard.refresh.toFixed(0)).arg(fgCard.displayMaxMult)
                        .arg(fgCard.mode === 5 && fgCard.effMult(5) >= 3 ? qsTr(" NVIDIA's model has to make all frames within one stream frame (%1 ms); 3x/4x may not keep up on smaller GPUs.").arg(fgCard.frameMs.toFixed(1)) : "")
                }
                Item {
                    visible: false
                    width: 0
                    height: 0
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: pane.muted
                    font.pixelSize: 15
                    lineHeight: 1.3
                    Layout.maximumWidth: 920
                    text: qsTr("Delay figures are for a %1 fps stream%2 and come on top of the stream's own delay. The minimum for any frame generation is half a stream frame (%3 ms here), because the in-between frame can only be made once the next real frame has arrived. Built-in shows the live value while running.")
                        .arg(fgCard.planFps)
                        .arg(Chiaki.session ? qsTr(" (current stream)") : qsTr(" (your PS5 frame-rate setting)"))
                        .arg(fgCard.halfFrameMs.toFixed(1))
                }

                RowLayout {
                    visible: fgCard.mode === 1 || fgCard.mode === 4 || fgCard.mode === 5
                    spacing: 18
                    C.Chip {
                        text: Chiaki.session
                            ? (Chiaki.window.frameGenActive ? qsTr("Active  ·  %1 fps on screen  ·  +%2 ms").arg(Chiaki.window.displayFps).arg(Math.round(Chiaki.window.frameGenDelayMs)) : (Chiaki.window.frameGenStatus || qsTr("Waiting for video")))
                            : qsTr("Starts with the next stream")
                        tint: Chiaki.window.frameGenActive ? pane.good : pane.warn
                    }
                }

                // ---- Built-in / AMD FSR 3.1 / NVIDIA AI (all run inside pcsplay, same base requirements)
                ColumnLayout {
                    visible: fgCard.mode === 1 || fgCard.mode === 4 || fgCard.mode === 5
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        text: qsTr("Requirements")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: "#e6ecf7"
                        Layout.topMargin: 4
                    }
                    GridLayout {
                        columns: 3
                        columnSpacing: 16
                        rowSpacing: 8

                        C.StatusMark { status: fgCard.vulkanOk ? 0 : 1 }
                        Label {
                            text: fgCard.vulkanOk
                                ? (fgCard.needsRestart ? qsTr("Vulkan renderer selected. Restart pcsplay to apply") : qsTr("Vulkan Renderer"))
                                : qsTr("Vulkan Renderer (Currently OpenGL)")
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        C.Button {
                            visible: !fgCard.vulkanOk
                            text: qsTr("Switch to Vulkan")
                            flat: true
                            onClicked: Chiaki.settings.rendererBackend = 0
                            Material.roundedScale: Material.SmallScale
                        }
                        Item { visible: fgCard.vulkanOk; width: 1; height: 1 }

                        C.StatusMark { status: fgCard.directOk ? 0 : 1 }
                        Label {
                            text: qsTr("Frame Delivery: Direct Mapping")
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        C.Button {
                            visible: !fgCard.directOk
                            text: qsTr("Turn On")
                            flat: true
                            onClicked: Chiaki.settings.directFrameMapping = true
                            Material.roundedScale: Material.SmallScale
                        }
                        Item { visible: fgCard.directOk; width: 1; height: 1 }

                        C.StatusMark {
                            visible: fgCard.mode === 4
                            status: fgCard.fsrStatus.length === 0 ? 0 : 1
                        }
                        Label {
                            visible: fgCard.mode === 4
                            text: fgCard.fsrStatus.length === 0 ? qsTr("AMD FSR Runtime Found") : fgCard.fsrStatus
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        Item { visible: fgCard.mode === 4; width: 1; height: 1 }

                        C.StatusMark {
                            visible: fgCard.mode === 5
                            status: fgCard.vfgStatus.length === 0 ? 0 : 1
                        }
                        Label {
                            visible: fgCard.mode === 5
                            text: fgCard.vfgStatus.length === 0 ? qsTr("NVIDIA Video Frame Generation Runtime Found") : fgCard.vfgStatus
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        Item { visible: fgCard.mode === 5; width: 1; height: 1 }

                        C.StatusMark {
                            visible: fgCard.mode === 5
                            status: /RTX\s*[45]0/i.test(fgCard.gpuNames("NVIDIA")) ? 0 : 2
                        }
                        Label {
                            visible: fgCard.mode === 5
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("GeForce RTX 40/50 (found: %1), rendering on: %2").arg(fgCard.gpuNames("NVIDIA") || qsTr("none")).arg(fgCard.renderGpu)
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        Item { visible: fgCard.mode === 5; width: 1; height: 1 }

                        C.StatusMark { status: fgCard.refreshOk ? 0 : 1 }
                        Label {
                            text: qsTr("Display %1 Hz, stream %2 fps (display needs at least %3 Hz)")
                                .arg(fgCard.refresh.toFixed(0)).arg(fgCard.streamFps).arg(Math.ceil(fgCard.streamFps * 1.3))
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        Item { width: 1; height: 1 }
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: pane.muted
                        font.pixelSize: 15
                        lineHeight: 1.3
                        Layout.maximumWidth: 920
                        text: fgCard.mode === 5
                            ? qsTr("NVIDIA's AI frame interpolation for video (Video Effects SDK, the same model Veyra uses for its NVIDIA option). It gets the previous and current frame and draws the frames in between, so it needs no game data. Officially for GeForce RTX 40/50. It uses more GPU power than Built-in or FSR; the delay is measured on the GPU and shown live. Uses NVIDIA's runtime files (pcsplay\\nvidia-vfx, NVIDIA licence).")
                            : fgCard.mode === 4
                            ? qsTr("AMD's FSR 3.1 frame generation, running inside pcsplay. A game would also give FSR depth and motion data; a video stream has none, so FSR finds the motion with its own optical flow, like AMD Fluid Motion Frames. Works on NVIDIA, AMD and Intel GPUs. Expect some artifacts around fast motion and screen edges, so compare it with Built-in. The delay is shown live in the overlay. Uses AMD's runtime files (amd_fidelityfx_*.dll, AMD licence) next to pcsplay.exe.")
                            : qsTr("Motion interpolation from the PS-WRAP project, running in pcsplay itself. About half a stream frame of delay (~8 ms at 60 fps), shown live in the overlay. Fast motion can smear a little. Also in the stream menu (Ctrl+O).")
                    }
                }

                // ---- NVIDIA / AMD (driver features)
                ColumnLayout {
                    visible: fgCard.mode === 2 || fgCard.mode === 3
                    Layout.fillWidth: true
                    spacing: 8
                    readonly property bool nv: fgCard.mode === 2
                    readonly property bool present: nv ? fgCard.gpu.hasNvidia : fgCard.gpu.hasAmd
                    // Hybrid laptops: NVIDIA is the "high performance" GPU, an AMD iGPU is the "power saving" one.
                    readonly property int wantPref: nv ? 2 : (fgCard.gpu.amdIsIntegrated && fgCard.gpu.hasNvidia ? 1 : 2)
                    id: drvBox

                    Label {
                        text: qsTr("Checklist")
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                        color: "#e6ecf7"
                        Layout.topMargin: 4
                    }
                    GridLayout {
                        columns: 3
                        columnSpacing: 16
                        rowSpacing: 8

                        C.StatusMark { status: drvBox.present ? 0 : 1 }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: drvBox.present
                                ? qsTr("%1 GPU found: %2").arg(drvBox.nv ? "NVIDIA" : "AMD").arg(fgCard.gpuNames(drvBox.nv ? "NVIDIA" : "AMD"))
                                : qsTr("No %1 GPU found in this PC").arg(drvBox.nv ? "NVIDIA" : "AMD")
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        Item { width: 1; height: 1 }

                        C.StatusMark {
                            status: Chiaki.gpu.appGpuPreference === drvBox.wantPref ? 0 : 2
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: qsTr("Windows graphics setting for pcsplay: %1 (needs: %2). The app is rendering on: %3")
                                .arg(fgCard.prefLabel(Chiaki.gpu.appGpuPreference)).arg(fgCard.prefLabel(drvBox.wantPref)).arg(fgCard.renderGpu)
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        C.Button {
                            visible: Chiaki.gpu.appGpuPreference !== drvBox.wantPref && drvBox.present
                            text: drvBox.nv ? qsTr("Use NVIDIA GPU") : qsTr("Use AMD GPU")
                            flat: true
                            Material.roundedScale: Material.SmallScale
                            onClicked: fgCard.actionNote = Chiaki.gpu.setAppGpuPreference(drvBox.wantPref)
                                ? qsTr("Saved. Restart pcsplay so it starts on that GPU.")
                                : qsTr("Couldn't save the setting. Use Windows Graphics settings instead.")
                        }

                        // pcsplay: an info note, not a warning; pcsplay can't read the driver setting,
                        // so it can't tell whether this has been done
                        Label {
                            Layout.preferredWidth: 22
                            horizontalAlignment: Text.AlignHCenter
                            text: "ⓘ"
                            color: "#c9d2e0"
                            font.pixelSize: 18
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: drvBox.nv
                                ? qsTr("Smooth Motion is switched on in the NVIDIA App (Graphics → Program settings → pcsplay → Smooth Motion → On), not here. pcsplay can't read that setting, so this note stays even once it's on. To check it's working, press Alt+R during a stream: NVIDIA's overlay shows the doubled frame rate.")
                                : qsTr("Fluid Motion Frames is switched on in AMD Software (Gaming → Graphics → AMD Fluid Motion Frames), not here. pcsplay can't read that setting, so this note stays even once it's on.")
                            color: "#c9d2e0"
                            font.pixelSize: 16
                        }
                        C.Button {
                            visible: drvBox.nv ? Chiaki.gpu.nvidiaAppInstalled : Chiaki.gpu.amdSoftwareInstalled
                            text: drvBox.nv ? qsTr("Open NVIDIA App") : qsTr("Open AMD Software")
                            flat: true
                            Material.roundedScale: Material.SmallScale
                            onClicked: drvBox.nv ? Chiaki.gpu.openNvidiaApp() : Chiaki.gpu.openAmdSoftware()
                        }
                    }
                    Label {
                        visible: fgCard.actionNote.length > 0
                        text: fgCard.actionNote
                        color: pane.good
                        font.pixelSize: 15
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: pane.muted
                        font.pixelSize: 15
                        lineHeight: 1.3
                        Layout.maximumWidth: 920
                        text: drvBox.nv
                            ? qsTr("Smooth Motion is NVIDIA's driver-level frame generation for GeForce RTX 40 and 50 series. It works on the finished picture like the built-in option, and also adds delay; NVIDIA doesn't publish a number, and pcsplay can't measure it. The overlay keeps showing the stream fps, not the generated frames. Use fullscreen, and if it doesn't kick in, try the other renderer (Settings → Video), since driver support differs between Vulkan and OpenGL. This isn't DLSS Frame Generation: that needs data from inside the game and can't work on a video stream.")
                            : qsTr("Fluid Motion Frames is AMD's driver-level frame generation for supported Radeon GPUs (check AMD's list for yours). It needs pcsplay to run on the AMD GPU and works best in fullscreen. It adds delay too; AMD doesn't publish a number for this case and pcsplay can't measure it. The overlay keeps showing the stream fps, not the generated frames. FSR 3 Frame Generation is different: it needs data from inside the game and can't work on a video stream.")
                    }
                }
            }
            // ---------------------------------------------------------- Overlay + replay
            RowLayout {
                Layout.fillWidth: true
                spacing: 20

                C.Card {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    title: qsTr("Performance Overlay")
                    subtitle: qsTr("Shows live stats on top of the stream")

                    C.CheckBox {
                        text: qsTr("Show Overlay While Streaming")
                        checked: Chiaki.settings.showStreamStats
                        onToggled: Chiaki.settings.showStreamStats = checked
                    }
                    Label {
                        text: qsTr("Stream FPS (frames from the console) and screen FPS (including generated frames), bitrate, packet loss %, dropped and lost frames, and frame queue timing.")
                        color: pane.muted
                        font.pixelSize: 15
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    Label {
                        text: qsTr("Tip: Ctrl+O opens the stream menu at any time.")
                        color: pane.muted
                        font.pixelSize: 15
                    }
                }

                C.Card {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    title: qsTr("Instant Replay")
                    subtitle: qsTr("Keeps the last few minutes of gameplay so you can save a clip after something happens")

                    C.CheckBox {
                        id: replayToggle
                        text: qsTr("Record Replay Buffer While Streaming")
                        checked: Chiaki.settings.replayEnabled
                        onToggled: Chiaki.settings.replayEnabled = checked
                    }
                    RowLayout {
                        enabled: Chiaki.settings.replayEnabled
                        spacing: 4
                        Label {
                            text: qsTr("Keep Last")
                            color: pane.muted
                            Layout.rightMargin: 8
                        }
                        Repeater {
                            model: [5, 10, 15]
                            C.RadioButton {
                                required property int modelData
                                text: qsTr("%1 min").arg(modelData)
                                checked: Chiaki.settings.replayMinutes === modelData
                                onToggled: if (checked) Chiaki.settings.replayMinutes = modelData
                            }
                        }
                    }
                    Label {
                        text: Chiaki.settings.streamerMode ? qsTr("Save Folder: Hidden") : qsTr("Save folder: %1").arg(Chiaki.settings.replayFolder)
                        color: "#c9d2e0"
                        font.pixelSize: 15
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        spacing: 8
                        C.Button {
                            text: qsTr("Change Folder")
                            flat: true
                            onClicked: Chiaki.settings.chooseReplayFolder()
                            Material.roundedScale: Material.SmallScale
                        }
                        C.Button {
                            text: qsTr("Open Folder")
                            flat: true
                            onClicked: Chiaki.settings.openReplayFolder()
                            Material.roundedScale: Material.SmallScale
                        }
                    }
                    Label {
                        // Disk estimate at the configured PS5 local bitrate (or the 1080p default of 15 Mbps).
                        readonly property real mbps: Chiaki.settings.bitrateLocalPS5 > 0 ? Chiaki.settings.bitrateLocalPS5 / 1000 : 15
                        text: qsTr("Uses about %1 GB of temporary disk space at %2 Mbps. Save with the Save Replay button in the stream menu or Ctrl+R. Clips are .mkv files with the original video (no re-encoding). Takes effect from the next stream.")
                            .arg(((mbps + 1.6) * Chiaki.settings.replayMinutes * 60 / 8 / 1000).toFixed(1)).arg(mbps.toFixed(0))
                        color: pane.muted
                        font.pixelSize: 14
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            // ---------------------------------------------------------- Connection
            RowLayout {
                Layout.fillWidth: true
                spacing: 20

                C.Card {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    title: qsTr("Your Connection")
                    subtitle: qsTr("How this PC is connected to your network")

                    RowLayout {
                        spacing: 10
                        C.Chip {
                            text: net.linkType
                            tint: net.linkType === "Wi-Fi" ? "#7cc4ff" : pane.good
                        }
                        C.Chip {
                            visible: net.wifiSignal >= 0
                            text: qsTr("Signal %1%").arg(net.wifiSignal)
                            tint: net.wifiSignal >= 70 ? pane.good : (net.wifiSignal >= 50 ? pane.warn : pane.bad)
                        }
                    }
                    Label {
                        visible: net.linkType === "Wi-Fi"
                        text: qsTr("Link rate %1 Mbps").arg(net.wifiLinkMbps.toFixed(0)) + (net.wifiDetails ? "  ·  " + net.wifiDetails : "")
                        color: pane.muted
                        font.pixelSize: 16
                    }
                    Label {
                        visible: net.linkType !== "Wi-Fi"
                        text: qsTr("Wired is the best option for streaming.")
                        color: pane.muted
                        font.pixelSize: 16
                    }
                    C.Button {
                        id: refreshLinkButton
                        text: qsTr("Refresh")
                        flat: true
                        onClicked: net.refreshLinkInfo()
                        Material.roundedScale: Material.SmallScale
                    }
                }

                C.Card {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.fillHeight: true
                    title: qsTr("Console Latency")
                    subtitle: qsTr("Round-trip time from this PC to your PlayStation")

                    RowLayout {
                        spacing: 12
                        Layout.fillWidth: true
                        C.ComboBox {
                            id: consolePicker
                            Layout.fillWidth: true
                            Layout.minimumWidth: 220
                            model: pane.pingableHosts.map(h => Chiaki.settings.streamerMode ? h.name : h.name + "  (" + h.address + ")")
                            enabled: pane.pingableHosts.length > 0
                            displayText: pane.pingableHosts.length > 0 ? currentText : qsTr("No Consoles Found")
                        }
                        C.Button {
                            text: net.consolePinging ? qsTr("Measuring…") : qsTr("Measure")
                            enabled: !net.consolePinging && pane.pingableHosts.length > 0
                            onClicked: {
                                const h = pane.pingableHosts[Math.max(0, consolePicker.currentIndex)];
                                if (h) {
                                    pane.predictPs5 = h.ps5;
                                    net.pingConsole(h.address);
                                }
                            }
                            Material.roundedScale: Material.SmallScale
                        }
                    }
                    RowLayout {
                        spacing: 12
                        Layout.fillWidth: true
                        visible: pane.pingableHosts.length === 0
                        C.TextField {
                            id: manualIp
                            Layout.fillWidth: true
                            placeholderText: qsTr("Console IP, e.g. 192.168.1.50")
                        }
                        C.Button {
                            text: qsTr("Measure")
                            enabled: !net.consolePinging && manualIp.text.trim().length > 0
                            onClicked: net.pingConsole(manualIp.text.trim())
                            Material.roundedScale: Material.SmallScale
                        }
                    }
                    Label {
                        visible: pane.pingableHosts.length === 0
                        text: qsTr("Your consoles are only known through PSN right now (no local address). Turn the console on, wait for it to show as a local console, or type its IP. You can find it on the PS5 under Settings > Network > Connection Status.")
                        color: pane.muted
                        font.pixelSize: 14
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        spacing: 12
                        C.StatTile {
                            label: qsTr("Round Trip")
                            value: pane.fmt(net.consoleLatencyMs, 1)
                            unit: "ms"
                            accent: net.consoleLatencyMs < 0 ? pane.muted : (net.consoleLatencyMs <= 10 ? pane.good : (net.consoleLatencyMs <= 30 ? pane.warn : pane.bad))
                        }
                        C.StatTile {
                            label: qsTr("Jitter")
                            value: net.consoleLatencyMs < 0 ? "–" : pane.fmt(net.consoleJitterMs, 1)
                            unit: "ms"
                            accent: net.consoleJitterMs <= 3 ? pane.good : (net.consoleJitterMs <= 10 ? pane.warn : pane.bad)
                        }
                    }
                    Label {
                        text: net.consoleStatus
                        visible: text.length > 0
                        color: pane.muted
                        font.pixelSize: 14
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

            // ---------------------------------------------------------- Speed test
            C.Card {
                Layout.fillWidth: true
                title: qsTr("Internet Speed Test")
                subtitle: qsTr("Matters for Remote Play away from home. Uses Cloudflare's public speed-test servers and transfers about 150-250 MB.")

                RowLayout {
                    spacing: 16
                    C.Button {
                        text: net.running ? qsTr("Cancel") : (net.hasResult ? qsTr("Run Again") : qsTr("Start Test"))
                        highlighted: !net.running
                        onClicked: net.running ? net.cancel() : net.runSpeedTest()
                        Material.roundedScale: Material.SmallScale
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: net.running
                        spacing: 4
                        Label {
                            text: net.phase === "latency" ? qsTr("Measuring latency…")
                                : net.phase === "download" ? qsTr("Testing download…")
                                : qsTr("Testing upload…")
                            color: pane.muted
                            font.pixelSize: 15
                        }
                        ProgressBar {
                            Layout.fillWidth: true
                            value: net.progress
                        }
                    }
                    Label {
                        visible: net.phase === "error"
                        text: net.error
                        color: pane.bad
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 12
                    C.StatTile {
                        label: qsTr("Ping")
                        value: net.latencyMs > 0 ? pane.fmt(net.latencyMs, 0) : "–"
                        unit: "ms"
                    }
                    C.StatTile {
                        label: qsTr("Jitter")
                        value: net.latencyMs > 0 ? pane.fmt(net.jitterMs, 1) : "–"
                        unit: "ms"
                    }
                    C.StatTile {
                        label: qsTr("Download")
                        value: net.downloadMbps > 0 ? pane.fmt(net.downloadMbps, 1) : "–"
                        unit: "Mbps"
                        accent: pane.good
                    }
                    C.StatTile {
                        label: qsTr("Upload")
                        value: net.uploadMbps > 0 ? pane.fmt(net.uploadMbps, 1) : "–"
                        unit: "Mbps"
                        accent: "#c49bff"
                    }
                }
            }

            // ---------------------------------------------------------- Prediction
            C.Card {
                id: predictCard
                Layout.fillWidth: true
                title: qsTr("Predicted Stream Quality")
                subtitle: qsTr("A rule-of-thumb estimate from the measurements above, not a guarantee. Test a session to confirm.")
                property var result: pane.prediction()

                RowLayout {
                    spacing: 24
                    RowLayout {
                        spacing: 4
                        C.RadioButton {
                            text: qsTr("At Home")
                            checked: pane.predictMode === 0
                            onToggled: if (checked) pane.predictMode = 0
                        }
                        C.RadioButton {
                            text: qsTr("Remote (Internet)")
                            checked: pane.predictMode === 1
                            onToggled: if (checked) pane.predictMode = 1
                        }
                    }
                    RowLayout {
                        spacing: 4
                        C.RadioButton {
                            text: "PS5"
                            checked: pane.predictPs5
                            onToggled: if (checked) pane.predictPs5 = true
                        }
                        C.RadioButton {
                            text: "PS4"
                            checked: !pane.predictPs5
                            onToggled: if (checked) pane.predictPs5 = false
                        }
                    }
                }

                Label {
                    visible: !predictCard.result
                    text: pane.predictMode === 0
                        ? qsTr("Measure your console latency (and make sure your connection type is detected) to get a prediction.")
                        : qsTr("Run the internet speed test to get a prediction.")
                    color: pane.muted
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                RowLayout {
                    visible: !!predictCard.result
                    spacing: 20
                    C.Chip {
                        text: predictCard.result ? predictCard.result.rating : ""
                        tint: predictCard.result ? predictCard.result.color : pane.muted
                        scale: 1.25
                        Layout.leftMargin: 8
                    }
                    Label {
                        text: predictCard.result ? "%1  ·  %2 fps  ·  %3 Mbps".arg(predictCard.result.res).arg(predictCard.result.fps).arg(predictCard.result.bitrate) : ""
                        font.pixelSize: 28
                        font.weight: Font.DemiBold
                        color: "#f2f5fa"
                    }
                    Item { Layout.fillWidth: true }
                    C.Button {
                        text: qsTr("Apply to %1 %2 settings").arg(pane.predictPs5 ? "PS5" : "PS4").arg(pane.predictMode === 0 ? qsTr("local") : qsTr("remote"))
                        highlighted: true
                        onClicked: pane.applyPrediction(predictCard.result)
                        Material.roundedScale: Material.SmallScale
                    }
                }
                Label {
                    id: appliedLabel
                    visible: false
                    text: qsTr("Applied. You can fine-tune it in the Stream tab.")
                    color: pane.good
                    Timer {
                        id: appliedTimer
                        interval: 4000
                        onTriggered: appliedLabel.visible = false
                    }
                }
                Label {
                    visible: !!predictCard.result
                    text: predictCard.result ? qsTr("Based on: %1").arg(predictCard.result.source) : ""
                    color: pane.muted
                    font.pixelSize: 15
                }
                Repeater {
                    model: predictCard.result ? predictCard.result.notes : []
                    Label {
                        required property string modelData
                        text: "•  " + modelData
                        color: pane.warn
                        font.pixelSize: 15
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }
                }
            }

        }
    }
}
