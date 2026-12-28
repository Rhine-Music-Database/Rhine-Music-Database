pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Effects
import QtQuick.Dialogs
import QtQuick.Window

FocusScope {
    id: desk
    objectName: "rehearsal"
    signal nativeDragStarted()
    required property var session
    required property var host
    required property bool compact
    required property bool dark
    required property bool glass
    required property real textScale
    required property real chromeHeight
    required property real barHeight

    required property string fontName
    readonly property var audio: session.audio
    readonly property var engine: session.engine
    readonly property bool narrow: width < 850
    readonly property bool queueActive: session.queueMix !== "off"
    readonly property bool editing: queueActive || !session.ready || session.busy
    readonly property bool windows: Qt.platform.os === "windows"
    readonly property real inset: narrow ? 15 : 28
    readonly property int size: Math.round((narrow ? 13 : 14) * Math.max(0.9, Math.min(1.25, textScale)))
    // 与 ResponsiveHudCanvas 共用透明主题的深蓝色板。莱茵的深浅色都使用直角和实底。
    readonly property real controlRadius: glass ? 7 : 0
    readonly property color paper: glass ? "#0e1420" : dark ? "#202622" : "#f6f5ed"
    readonly property color bar: glass ? "#182132" : dark ? "#272f29" : "#e5e8da"
    readonly property color ink: glass ? "#ecf1f8" : dark ? "#edf0df" : "#222a25"
    readonly property color muted: glass ? "#9aa8be" : dark ? "#b2bbab" : "#626b60"
    readonly property color line: glass ? "#32425e" : dark ? "#455043" : "#cccec0"
    readonly property color controlLine: glass ? "#50d3e6ff" : line
    readonly property color highlight: glass ? "#6eb4ff" : "#d5a348"
    readonly property color accent: glass ? highlight : dark ? "#edbd70" : "#805600"
    readonly property real endMs: audio.startMs + audio.durationMs
    readonly property bool selected: session.bMs > session.aMs && (session.aMs > audio.startMs || session.bMs < endMs)
    readonly property bool zoomed: zoomEnd > zoomStart
    readonly property var tracks: session.tracks
    readonly property var vocals: tracks.filter(t => t.vocal)
    readonly property int leadIndex: vocals.findIndex(t => t.id === session.leadId)
    readonly property bool hasLyrics: session.lines.length > 0
    readonly property string playbackStatus: {
        if (deviceError)
            return deviceError;
        const state = audio.playing ? (session.looping ? "循环播放中" : "播放中")
                                   : (audio.positionMs >= endMs ? "播放结束" : "已暂停");
        const selection = selected ? "  " + clock(session.aMs, true) + " – " + clock(session.bMs, true) : "";
        return state + selection;
    }
    readonly property string deviceError: audio.error || ""
    // With render control, the ordinary player is drawn by NativeHud below Quick.
    // Drive it from the same clock as the opaque workspace and keep the session
    // alive until the last frame has slid out.
    property bool motionEnabled: false
    property rect sheetBounds: Qt.rect(width * 0.56 - height * 24 / 1080, height * 0.2,
                                       width * 0.44 - height * 11 / 1080, height * 740 / 1080)
    property bool closing: false
    readonly property bool shown: formReady && !closing && !compact
    property real sheetReveal: shown && editing ? 1 : 0
    property real workReveal: shown && !editing ? 1 : 0
    property real deviceReveal: shown && devices && !editing ? 1 : 0
    Behavior on sheetReveal {
        enabled: desk.motionEnabled
        NumberAnimation { duration: 310; easing.type: Easing.InOutCubic }
    }
    Behavior on workReveal {
        enabled: desk.motionEnabled
        NumberAnimation { duration: 410; easing.type: Easing.InOutCubic }
    }
    Behavior on deviceReveal {
        enabled: desk.motionEnabled
        NumberAnimation { duration: 290; easing.type: Easing.InOutCubic }
    }
    function dismiss() {
        if (closing)
            return;
        if (compact || !motionEnabled) {
            session.close();
            return;
        }
        closing = true;
        finishClose();
    }
    function finishClose() {
        if (closing && !sheetReveal && !workReveal && !deviceReveal)
            Qt.callLater(() => desk.session.close());
    }
    onSheetRevealChanged: finishClose()
    onWorkRevealChanged: finishClose()
    onDeviceRevealChanged: finishClose()
    property bool devices: false
    property bool pianoOpen: false
    property bool drumsOpen: false
    property real zoomStart: 0
    property real zoomEnd: 0
    property string exportId: ""
    property bool exportMidi: false
    function exportLane(id, midi) {
        exportId = id;
        exportMidi = midi;
        showDialog(exportDialog);
    }
    property bool advanced: false
    // Session.changed also reports progress. Ignore those notifications while
    // the user is editing, but reset even when two songs have the same title.
    readonly property string savedForm: JSON.stringify([session.songIdentity, session.analysisOptions])
    property bool formReady: false
    onSavedFormChanged: if (formReady) restoreAnalysisOptions()

    function analysisOptions() {
        return {
            path: "",
            mode: "mix",
            strings: bowedStrings.checked,
            start: 0,
            duration: 0,
            voices: voices.currentIndex + 1,
            sensitivity: sensitivity.value,
            bpm: bpm.numberOr(0),
            beat: beatAt.numberOr(-1),
            device: ["auto", "cpu", "dml"][device.currentIndex]
        };
    }
    function restoreAnalysisOptions() {
        const saved = session.analysisOptions || {};
        bowedStrings.checked = saved.mode === "mix" && saved.strings === true;
        voices.currentIndex = (saved.voices || 4) - 1;
        sensitivity.value = saved.sensitivity ?? 0.5;
        bpm.text = saved.bpm > 0 ? String(saved.bpm) : "";
        beatAt.text = saved.beat >= 0 ? String(saved.beat) : "";
        device.currentIndex = saved.device === "cpu" ? 1 : windows && saved.device === "dml" ? 2 : 0;
    }
    Component.onCompleted: {
        restoreAnalysisOptions();
        formReady = true;
    }

    function chooseModel(id, fromOptions) {
        if (session.busy || queueActive || session.modelId === id)
            return;
        if (fromOptions)
            session.selectModel(id, analysisOptions());
        else {
            session.selectModel(id);
            // Ignore tentative edits made before returning to the mix.
            restoreAnalysisOptions();
        }
    }

    function clock(ms, decimal = false) {
        const t = Math.max(0, Math.round((ms || 0) / 100));
        return String(Math.floor(t / 600)).padStart(2, "0") + ":" + String(Math.floor(t / 10) % 60).padStart(2, "0") + (decimal ? "." + (t % 10) : "");
    }
    function bytes(value) {
        if (value >= 1000000)
            return (value / 1000000).toFixed(1) + " MB";
        if (value >= 1000)
            return (value / 1000).toFixed(1) + " KB";
        return Math.round(value) + " B";
    }
    function beat(delta) {
        audio.seek(Math.max(audio.startMs, Math.min(endMs, audio.positionMs + delta * 60000 / (session.bpm || 120))));
    }
    function back() {
        if (!compact && devices)
            devices = false;
        else if (!compact && engine.approvalRequired)
            engine.decline();
        else
            dismiss();
    }
    function showDialog(dialog) {
        dialog.parentWindow = host;
        dialog.open();
        // On a Linux render-control host the platform file dialog can be
        // missing. The Quick fallback needs a real QQuickWindow.
        if (Qt.platform.os === "linux" && host && !dialog.visible) {
            fallback.activeDialog = dialog;
            fallback.show();
            dialog.parentWindow = fallback;
            dialog.open();
        }
    }
    function hideDialog() {
        fallback.activeDialog = null;
        fallback.hide();
        desk.forceActiveFocus();
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape && rows.pressedId)
            rows.cancelDrag();
        else if (event.key === Qt.Key_Escape)
            back();
        else if (!compact && queueActive && event.key === Qt.Key_Space)
            session.toggleQueuePlayback();
        else if (!compact && !editing && !devices && event.key === Qt.Key_Space)
            session.toggle();
        else if (!compact && !editing && !devices && (event.key === Qt.Key_Left || event.key === Qt.Key_Right))
            beat(event.key === Qt.Key_Left ? -1 : 1);
        else
            return;
        event.accepted = true;
    }
    onEditingChanged: {
        if (editing) {
            devices = false;
            zoomEnd = 0;
        }
    }
    onCompactChanged: {
        if (compact)
            devices = false;
    }

    Window {
        id: fallback
        property var activeDialog: null
        title: "音乐工作室"
        width: 720
        height: 520
        transientParent: desk.host
        modality: Qt.WindowModal
        flags: Qt.Dialog
        onClosing: if (activeDialog)
            activeDialog.close()
    }
    FolderDialog {
        id: exportDialog
        title: desk.exportMidi ? "导出此音轨的 MIDI" : "导出此音轨的 WAV"
        onAccepted: {
            desk.session.exportTrack(selectedFolder, desk.exportId, desk.exportMidi);
            desk.hideDialog();
        }
        onRejected: desk.hideDialog()
    }

    Menu {
        id: exportMenu
        objectName: "rehearsalExportMenu"
        property var lane: ({})
        MenuItem {
            objectName: "rehearsalExportAudio"
            text: "导出此轨 WAV…"
            enabled: desk.session.canExport && !!exportMenu.lane.audio
            onTriggered: desk.exportLane(exportMenu.lane.id, false)
        }
        MenuItem {
            objectName: "rehearsalExportMidi"
            text: "导出此轨 MIDI…"
            enabled: desk.session.canExport && !!exportMenu.lane.midi && !exportMenu.lane.group
            onTriggered: desk.exportLane(exportMenu.lane.id, true)
        }
    }

    component Copy: Text {
        color: desk.ink
        font.family: desk.fontName
        font.pixelSize: desk.size
        textFormat: Text.PlainText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    component Caption: Copy {
        color: desk.muted
        font.pixelSize: Math.max(11, desk.size - 2)
    }
    component Rule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: desk.line
    }
    component Key: Button {
        id: key
        property bool selected: false
        property bool tab: false
        property bool primary: false
        property string hint: ""
        implicitHeight: Math.max(31, desk.size + 16)
        implicitWidth: Math.max(30, contentItem.implicitWidth + (desk.narrow ? 14 : 22))
        padding: 0
        hoverEnabled: true
        Accessible.name: hint || text
        ToolTip.visible: hovered && hint.length > 0
        ToolTip.text: hint
        ToolTip.delay: 500
        opacity: enabled ? 1 : 0.5
        background: Rectangle {
            radius: desk.controlRadius
            color: key.down || key.primary || (key.selected && !key.tab) ? desk.ink : key.hovered ? desk.line : "transparent"
            border.width: key.visualFocus || !key.tab ? 1 : 0
            border.color: key.visualFocus ? desk.highlight : desk.controlLine
            Rectangle {
                visible: key.selected && key.tab
                height: 3
                width: parent.width
                anchors.bottom: parent.bottom
                color: desk.highlight
            }
        }
        contentItem: Copy {
            text: key.text
            color: key.down || key.primary || (key.selected && !key.tab) ? desk.paper : key.tab && !key.selected ? desk.muted : desk.ink
            horizontalAlignment: Text.AlignHCenter
            font.weight: key.selected || key.primary ? Font.DemiBold : Font.Normal
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    component ModelSwitch: Row {
        id: models
        required property string prefix
        readonly property bool stacked: prefix === "analysis" || desk.narrow || desk.size > 16
        readonly property string separator: stacked ? "\n" : " · "
        spacing: 4
        enabled: !desk.session.busy && !desk.queueActive
        Key {
            objectName: models.prefix + "Demucs"
            text: "HTDemucs" + models.separator + "速度优先"
            implicitHeight: Math.max(31, contentItem.implicitHeight + 8)
            selected: desk.session.modelId === "demucs"
            hint: "HTDemucs · 速度优先 · 六轨 · 约 55 MB"
            onClicked: desk.chooseModel("demucs", models.prefix === "analysis")
        }
        Key {
            objectName: models.prefix + "Roformer"
            text: "BS-RoFormer-SW" + models.separator + "质量优先"
            implicitHeight: Math.max(31, contentItem.implicitHeight + 8)
            selected: desk.session.modelId === "roformer"
            hint: "BS-RoFormer-SW · 质量优先 · 六轨 · 约 353 MB"
            onClicked: desk.chooseModel("roformer", models.prefix === "analysis")
        }
    }
    component SessionSelect: MenuSelect {
        // A replacement model resets the native ComboBox index. Keep the current
        // voice or device selected when stems arrive or a headset is plugged in.
        required property int selectedIndex
        onSelectedIndexChanged: currentIndex = selectedIndex
        onModelChanged: currentIndex = selectedIndex
        Component.onCompleted: currentIndex = selectedIndex
    }
    component MenuSelect: ComboBox {
        id: choice
        implicitHeight: 32
        implicitWidth: 138
        font.family: desk.fontName
        font.pixelSize: desk.size
        palette.window: desk.paper
        palette.button: desk.bar
        palette.buttonText: desk.ink
        palette.text: desk.ink
        palette.base: desk.paper
        palette.highlight: desk.line
        palette.highlightedText: desk.ink
        padding: 8
        rightPadding: 24
        enabled: count > 0
        opacity: enabled ? 1 : 0.6
        contentItem: Copy {
            text: choice.displayText
        }
        indicator: Item {
            width: 10
            height: 6
            x: choice.width - 18
            y: (choice.height - height) / 2
            rotation: choice.popup.visible ? 180 : 0
            Repeater {
                model: 2
                delegate: Rectangle {
                    required property int index
                    x: index * 4
                    y: 2
                    width: 7
                    height: 1.5
                    rotation: index ? -45 : 45
                    color: desk.muted
                }
            }
        }
        background: Rectangle {
            radius: desk.controlRadius
            color: choice.hovered ? desk.bar : "transparent"
            border.color: choice.visualFocus ? desk.highlight : desk.controlLine
        }
        delegate: ItemDelegate {
            id: option
            required property var modelData
            required property int index
            width: choice.width - 2
            height: 34
            highlighted: choice.highlightedIndex === index
            contentItem: Copy {
                text: option.modelData
            }
            background: Rectangle {
                color: option.highlighted ? desk.bar : desk.paper
            }
        }
    }
    component RangeControls: Row {
        spacing: 6
        Key {
            objectName: "toggleRange"
            text: "循环"
            selected: desk.session.looping
            onClicked: desk.session.selection(desk.session.aMs, desk.session.bMs, !desk.session.looping)
        }
        Key {
            objectName: "setA"
            text: "设 A"
            onClicked: desk.session.selection(desk.audio.positionMs, desk.session.bMs > desk.audio.positionMs ? desk.session.bMs : desk.endMs, desk.session.looping)
        }
        Key {
            objectName: "setB"
            text: "设 B"
            onClicked: desk.session.selection(desk.session.aMs < desk.audio.positionMs ? desk.session.aMs : desk.audio.startMs, desk.audio.positionMs, desk.session.looping)
        }
    }
    component Level: Slider {
        id: level
        implicitHeight: 28
        implicitWidth: 110
        leftPadding: 2
        rightPadding: 2
        background: Rectangle {
            x: level.leftPadding
            y: (level.height - height) / 2
            width: level.availableWidth
            height: 3
            color: desk.line
            Rectangle {
                width: level.visualPosition * parent.width
                height: parent.height
                color: desk.highlight
            }
        }
        handle: Rectangle {
            x: level.leftPadding + level.visualPosition * (level.availableWidth - width)
            y: (level.height - height) / 2
            width: desk.glass ? 16 : 7
            height: desk.glass ? width : level.pressed ? 21 : 16
            radius: desk.glass ? width / 2 : 0
            // 按下时只放大外观，拖动换算仍使用原来的宽度。
            scale: desk.glass && level.pressed ? 1.125 : 1
            color: desk.ink
            border.color: level.visualFocus ? desk.highlight : desk.ink
        }
    }
    component Seconds: TextField {
        id: field
        function numberOr(fallback) {
            const value = Number(text);
            return acceptableInput && text.trim() !== "" && Number.isFinite(value) ? value : fallback;
        }
        implicitWidth: 84
        implicitHeight: 32
        maximumLength: 9
        validator: DoubleValidator {
            bottom: 0
            decimals: 3
            locale: "C"
            notation: DoubleValidator.StandardNotation
        }
        font.family: desk.fontName
        font.pixelSize: desk.size
        color: desk.ink
        placeholderTextColor: desk.muted
        background: Rectangle {
            radius: desk.controlRadius
            color: desk.bar
            border.color: field.activeFocus ? desk.highlight : desk.controlLine
        }
    }

    component StudioSheet: Rectangle {
        required property real reveal
        x: desk.width - (desk.width - desk.sheetBounds.x) * reveal
        y: desk.sheetBounds.y
        transformOrigin: Item.TopLeft
        scale: Math.min(1, desk.sheetBounds.width / 430, desk.sheetBounds.height / 410)
        width: desk.sheetBounds.width / Math.max(0.01, scale)
        height: desk.sheetBounds.height / Math.max(0.01, scale)
        visible: reveal > 0
        enabled: reveal === 1 && !desk.closing
        color: desk.glass ? "transparent" : desk.paper
        Loader {
            anchors.fill: parent
            active: desk.glass
            sourceComponent: GlassFinish {}
        }
    }
    component GlassFinish: Item {
        readonly property real radius: 22
        RectangularShadow {
            anchors.fill: parent
            radius: parent.radius
            blur: 26
            offset.y: 7
            color: "#42000000"
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            border.width: 1
            border.color: "#66ffffff"
            gradient: Gradient {
                GradientStop { position: 0; color: "#ed26354c" }
                GradientStop { position: 0.32; color: "#dc182132" }
                GradientStop { position: 1; color: "#ee0e1420" }
            }
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            radius: parent.radius - 2
            color: "transparent"
            border.color: "#30000000"
        }
        Rectangle {
            width: parent.width * .58
            height: 1
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.leftMargin: parent.radius
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "#22ffffff" }
                GradientStop { position: 0.35; color: "#fcffffff" }
                GradientStop { position: 1; color: "transparent" }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        anchors.bottomMargin: desk.editing && !desk.workReveal && !desk.compact ? desk.barHeight : 0
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onPressed: desk.forceActiveFocus()
        onWheel: wheel => wheel.accepted = true
        onClicked: mouse => {
            if (desk.editing && !desk.compact && !analysisPanel.contains(analysisPanel.mapFromItem(this, mouse.x, mouse.y)))
                desk.back();
        }
    }
    StudioSheet {
        id: analysisPanel
        objectName: "rehearsalAnalysisPanel"
        reveal: desk.sheetReveal
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Math.min(desk.inset, 20)
            spacing: 10
            RowLayout {
                Caption {
                    Layout.fillWidth: true
                    objectName: "studioHeading"
                    text: "音乐工作室   /   MUSIC STUDIO"
                    font.letterSpacing: 1
                }
                Key {
                    objectName: "rehearsalClose"
                    text: "关闭"
                    onClicked: {
                        if (desk.engine.approvalRequired)
                            desk.engine.decline();
                        desk.dismiss();
                    }
                }
            }
            Rule {
                implicitHeight: 2
                color: desk.ink
            }
            Copy {
                Layout.fillWidth: true
                text: desk.session.title || "音乐工作室"
                font.pixelSize: Math.round(desk.size * 1.85)
                font.weight: Font.DemiBold
            }
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: width
                contentHeight: options.implicitHeight + 2
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                ColumnLayout {
                    id: options
                    width: parent.width - 14
                    spacing: 10
                    Caption {
                        objectName: "queueHint"
                        visible: desk.queueActive
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: "全部歌曲正在使用「" + (desk.session.queueMix === "vocals" ? "清唱" : "去鼓点")
                              + "」。如需单曲拆谱，请在「设置 → 音乐工作室」中切回原声。"
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: !desk.engine.installed && !desk.engine.approvalRequired && !desk.engine.installing
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: "首次拆谱需下载独立 Python 环境、分析组件与基础模型，约占 375 MiB。歌曲在本机处理。"
                        }
                        Key {
                            objectName: "installLocalAnalysis"
                            text: "安装分析组件"
                            onClicked: desk.engine.install()
                        }
                    }
                    RowLayout {
                        visible: !desk.queueActive
                        Layout.fillWidth: true
                        Copy {
                            Layout.fillWidth: true
                            text: "分轨模型"
                        }
                        ModelSwitch {
                            prefix: "analysis"
                        }
                    }
                    Caption {
                        objectName: "rehearsalModelHint"
                        visible: desk.session.modelId === "roformer" && !desk.session.busy
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: desk.queueActive
                              ? "队列使用 BS-RoFormer-SW，首次分析按需下载约 353 MB。"
                              : "首次分析按需下载并校验约 353 MB 的模型。"
                    }
                    ColumnLayout {
                        id: progressPanel
                        readonly property var transfer: desk.engine.download
                        readonly property bool downloading: transfer.received !== undefined
                        readonly property bool installing: desk.engine.installing
                        readonly property bool indeterminate: downloading ? !(transfer.total > 0) : installing
                        visible: downloading || installing || desk.queueActive || desk.session.busy
                        Layout.fillWidth: true
                        spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            Caption {
                                Layout.fillWidth: true
                                text: progressPanel.downloading ? "DOWNLOAD  /  下载进度"
                                      : progressPanel.installing ? "INSTALL  /  安装分析组件"
                                      : desk.queueActive ? "QUEUE  /  队列播放" : "ANALYSIS  /  正在拆谱"
                            }
                            Caption {
                                visible: !desk.queueActive && !progressPanel.downloading && !progressPanel.installing && text.length > 0
                                text: desk.session.backendLabel || ""
                            }
                            Copy {
                                objectName: "queuePercent"
                                visible: !progressPanel.indeterminate && (progressPanel.downloading || (desk.queueActive && desk.session.queueBusy))
                                text: (progressPanel.downloading ? Math.floor(progressBar.fraction * 100)
                                                               : Math.round(progressBar.fraction * 100)) + "%"
                            }
                        }
                        Rectangle {
                            id: progressBar
                            objectName: "rehearsalProgress"
                            readonly property real fraction: {
                                if (progressPanel.indeterminate)
                                    return 0;
                                const data = progressPanel.transfer;
                                const value = progressPanel.downloading ? data.received / data.total
                                              : desk.queueActive ? desk.session.queueProgress : desk.session.progress;
                                return Math.max(0, Math.min(1, value));
                            }
                            visible: progressPanel.downloading || progressPanel.installing || !desk.queueActive || desk.session.queueBusy
                            color: desk.line
                            implicitHeight: progressPanel.downloading ? 6 : 4
                            Layout.fillWidth: true
                            clip: true
                            Rectangle {
                                color: desk.highlight
                                height: parent.height
                                width: parent.width * progressBar.fraction
                            }
                            Rectangle {
                                visible: progressPanel.indeterminate
                                color: desk.highlight
                                height: parent.height
                                width: parent.width * 0.28
                                NumberAnimation on x {
                                    running: progressBar.visible && progressPanel.indeterminate
                                    from: -progressBar.width * 0.28
                                    to: progressBar.width
                                    duration: 1450
                                    loops: Animation.Infinite
                                }
                            }
                        }
                        GridLayout {
                            id: stats
                            visible: progressPanel.downloading
                            Layout.fillWidth: true
                            columns: options.width < desk.size * 32 ? 2 : 3
                            columnSpacing: 16
                            readonly property var dataModel: progressPanel.transfer
                            Caption {
                                objectName: "downloadBytes"
                                Layout.columnSpan: stats.columns === 2 ? 2 : 1
                                Layout.fillWidth: true
                                text: !stats.visible ? "" : desk.bytes(stats.dataModel.received)
                                      + (stats.dataModel.total > 0 ? " / " + desk.bytes(stats.dataModel.total) : " 已下载")
                            }
                            Caption {
                                objectName: "downloadSpeed"
                                Layout.fillWidth: stats.columns === 2
                                color: desk.ink
                                text: stats.dataModel.speed || ""
                            }
                            Caption {
                                objectName: "downloadEta"
                                color: desk.ink
                                text: stats.dataModel.eta || ""
                            }
                        }
                        Copy {
                            objectName: "queueStatus"
                            Layout.fillWidth: true
                            visible: desk.queueActive
                            text: desk.session.queueStatus
                            color: desk.session.queueFailed ? desk.accent : desk.ink
                            wrapMode: Text.Wrap
                        }
                        Key {
                            objectName: "queueRetry"
                            visible: desk.queueActive && desk.session.queueFailed
                            enabled: !desk.session.queueBusy
                            text: "重试"
                            onClicked: desk.session.retryQueue()
                        }
                        Caption {
                            visible: !desk.queueActive
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: desk.engine.installing && !desk.session.busy ? "可以关闭音乐工作室，安装会在后台继续。"
                                  : "可以关闭音乐工作室，歌曲播放和分析都会继续。"
                        }
                    }
                    ColumnLayout {
                        objectName: "singleSongOptions"
                        visible: !desk.queueActive && !desk.session.busy
                        Layout.fillWidth: true
                        spacing: analysisPanel.height < 540 ? 8 : 12
                        RowLayout {
                            Copy {
                                text: "人声轨数上限"
                                Layout.fillWidth: true
                            }
                            MenuSelect {
                                id: voices
                                model: ["1", "2", "3", "4", "5", "6"]
                                currentIndex: 3
                            }
                        }
                        RowLayout {
                            Copy {
                                text: "和声灵敏度"
                                Layout.fillWidth: true
                            }
                            Level {
                                id: sensitivity
                                objectName: "studioSensitivity"
                                value: 0.5
                                stepSize: 0.01
                                implicitWidth: 145
                                Accessible.name: "和声灵敏度"
                            }
                            Copy {
                                text: sensitivity.value.toFixed(2)
                            }
                        }
                        Rule {}
                        Key {
                            text: desk.advanced ? "−  高级选项" : bowedStrings.checked ? "+  高级选项 · 弓弦乐组已开启" : "+  高级选项"
                            tab: true
                            onClicked: desk.advanced = !desk.advanced
                        }
                        CheckBox {
                            id: bowedStrings
                            objectName: "rehearsalStrings"
                            Layout.fillWidth: true
                            visible: desk.advanced
                            text: "弓弦乐组（实验）"
                            padding: 2
                            leftPadding: 0
                            spacing: 10
                            font.family: desk.fontName
                            font.pixelSize: desk.size
                            palette.base: checked ? desk.ink : desk.paper
                            palette.windowText: desk.ink
                            palette.text: checked ? desk.paper : desk.ink
                            palette.mid: checked ? desk.ink : desk.line
                            palette.light: desk.bar
                            palette.highlight: desk.highlight
                        }
                        Caption {
                            objectName: "rehearsalStringsHint"
                            Layout.fillWidth: true
                            visible: bowedStrings.visible && bowedStrings.checked
                            text: "从「其他伴奏」中分出弓弦乐组，需额外约 84 MB 的本地模型。分析耗时会增加。"
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            visible: desk.advanced
                            Copy {
                                text: "计算设备"
                                Layout.fillWidth: true
                            }
                            MenuSelect {
                                id: device
                                objectName: "rehearsalDevice"
                                model: desk.windows ? ["自动", "CPU", "DirectML"] : ["自动", "CPU"]
                            }
                        }
                        RowLayout {
                            visible: desk.advanced
                            Copy {
                                text: "BPM"
                                Layout.fillWidth: true
                            }
                            Seconds {
                                id: bpm
                                objectName: "rehearsalBpm"
                                placeholderText: "自动"
                                Accessible.name: "速度 BPM"
                            }
                            Copy {
                                text: "拍点（秒）"
                            }
                            Seconds {
                                id: beatAt
                                objectName: "rehearsalBeatAt"
                                placeholderText: "自动"
                                Accessible.name: "拍点（秒）"
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: (desk.windows && device.currentIndex === 0
                                   ? "自动模式依次尝试独显、核显和 CPU。" : "播放器在本机分析。")
                                   + (desk.session.modelId === "demucs" ? "首次分析按需下载基础模型。" : "")
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            Key {
                                objectName: "rehearsalModels"
                                text: "模型文件夹"
                                onClicked: desk.engine.showModels()
                            }
                            Key {
                                objectName: "rehearsalSessions"
                                text: "分轨缓存"
                                onClicked: desk.engine.showCache()
                            }
                        }
                    }
                }
            }
            ColumnLayout {
                visible: desk.engine.approvalRequired
                Layout.fillWidth: true
                Rule {}
                Copy {
                    text: "安装本机分析组件？"
                    font.weight: Font.DemiBold
                }
                Caption {
                    Layout.fillWidth: true
                    text: "播放器将下载独立 Python 环境和分析组件。含基础模型约占 375 MiB，安装后自动继续拆谱。"
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    Key {
                        objectName: "declineLocalAnalysis"
                        text: "取消"
                        onClicked: desk.engine.decline()
                    }
                    Key {
                        objectName: "confirmLocalAnalysis"
                        primary: true
                        text: "安装并继续"
                        onClicked: desk.engine.install()
                    }
                }
            }
            Copy {
                visible: !desk.engine.approvalRequired && text.length > 0
                Layout.fillWidth: true
                text: desk.engine.installing || !desk.engine.installed && desk.engine.status
                      ? desk.engine.status : desk.queueActive ? "" : desk.session.status
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                color: desk.accent
            }
            RowLayout {
                visible: !desk.engine.approvalRequired
                Layout.fillWidth: true
                Caption {
                    objectName: "queueClock"
                    visible: desk.queueActive
                    Layout.fillWidth: true
                    text: {
                        const s = desk.session;
                        const state = s.queueWaiting ? (s.queuePlaying ? "等待分轨" : "就绪后保持暂停") : (s.queuePlaying ? "播放中" : "已暂停");
                        return state + "    " + desk.clock(s.queuePositionMs) + " / " + (s.queueDurationMs > 0 ? desk.clock(s.queueDurationMs) : "--:--");
                    }
                }
                CheckBox {
                    id: consent
                    objectName: "rehearsalTerms"
                    visible: !desk.queueActive && !desk.session.busy
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    padding: 0
                    spacing: 8
                    checked: desk.session.termsAccepted
                    onToggled: desk.session.termsAccepted = checked
                    Accessible.name: "我已阅读模型使用协议，并理解乐曲版权归属"
                    indicator: Rectangle {
                        width: Math.max(18, desk.size + 4)
                        height: width
                        y: (consent.height - height) / 2
                        radius: width / 2
                        color: consent.checked ? desk.ink : "transparent"
                        border.color: consent.visualFocus ? desk.highlight : consent.hovered || consent.checked ? desk.ink : desk.muted
                        border.width: consent.visualFocus ? 2 : 1
                        Item {
                            visible: consent.checked
                            anchors.centerIn: parent
                            anchors.verticalCenterOffset: -1
                            width: 6
                            height: 10
                            rotation: 45
                            Rectangle { width: 2; height: parent.height; anchors.right: parent.right; color: desk.paper }
                            Rectangle { height: 2; width: parent.width; anchors.bottom: parent.bottom; color: desk.paper }
                        }
                    }
                    contentItem: Copy {
                        objectName: "rehearsalModelTerms"
                        leftPadding: consent.indicator.width + consent.spacing
                        font.pixelSize: desk.size - 1
                        textFormat: Text.StyledText
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        linkColor: desk.accent
                        text: "我已阅读<a href='terms'><u>模型使用协议</u></a>，并理解乐曲版权归属。"
                        onLinkActivated: desk.engine.openModelTerms(desk.session.modelId)
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
                Item {
                    visible: !desk.queueActive && desk.session.busy
                    Layout.fillWidth: true
                }
                Key {
                    objectName: "queuePlay"
                    visible: desk.queueActive
                    implicitWidth: 100
                    implicitHeight: 40
                    primary: true
                    text: desk.session.queuePlaying ? "暂停" : "播放"
                    onClicked: desk.session.toggleQueuePlayback()
                }
                Key {
                    objectName: "queueNext"
                    visible: desk.queueActive
                    implicitWidth: 100
                    implicitHeight: 40
                    text: "下一首 →"
                    onClicked: desk.session.nextQueueTrack()
                }
                Key {
                    objectName: "startAnalysis"
                    visible: !desk.queueActive
                    implicitWidth: 158
                    implicitHeight: 40
                    primary: !desk.session.busy
                    text: desk.session.busy ? "取消分析" : "开始拆谱 ↗"
                    enabled: !desk.queueActive && (desk.session.busy || desk.session.termsAccepted)
                    onClicked: {
                        if (desk.session.busy) {
                            desk.session.cancel();
                            return;
                        }
                        desk.session.analyze(desk.analysisOptions());
                    }
                }
            }
        }
    }

    Rectangle {
        id: work
        objectName: "rehearsalWorkspace"
        width: parent.width
        height: parent.height
        y: height * (1 - Math.max(0, (desk.workReveal - .25) / .75))
        visible: desk.workReveal > 0
        color: desk.paper
        enabled: desk.workReveal === 1 && !desk.devices && !desk.closing
        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: desk.chromeHeight + 10
            spacing: 9
            RowLayout {
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                spacing: desk.narrow ? 6 : 12
                Key {
                    objectName: "rehearsalWorkClose"
                    text: "关闭"
                    onClicked: desk.dismiss()
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Caption {
                        objectName: "resultBackend"
                        Layout.fillWidth: true
                        text: desk.session.backendLabel || "MUSIC STUDIO  /  音乐工作室"
                        visible: desk.width > 750 || !!desk.session.backendLabel
                    }
                    Copy {
                        text: desk.session.title
                        Layout.fillWidth: true
                        font.weight: Font.DemiBold
                        font.pixelSize: desk.size + 3
                    }
                }
                Key {
                    text: desk.narrow ? "分轨" : "01   分轨试听"
                    tab: true
                    selected: !desk.session.karaoke
                    onClicked: desk.session.karaoke = false
                }
                Key {
                    objectName: "rehearsalKaraoke"
                    text: desk.narrow ? "K 歌" : "02   卡拉 OK"
                    tab: true
                    selected: desk.session.karaoke
                    onClicked: desk.session.karaoke = true
                }
                Key {
                    text: desk.narrow ? "乐队" : "桌面乐队"
                    selected: desk.session.band
                    hint: !desk.session.connected ? "请在明日方舟桌宠中开启桌面乐队" : "联动桌面乐队"
                    onClicked: desk.session.band = !desk.session.band
                }
                Key {
                    objectName: "rehearsalDevices"
                    text: "设备"
                    selected: desk.audio.mic
                    onClicked: desk.devices = true
                }
            }
            Rule {
                color: desk.ink
                implicitHeight: 2
            }
            ColumnLayout {
                visible: !desk.session.karaoke
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                spacing: 6
                Flow {
                    Layout.fillWidth: true
                    Layout.preferredHeight: implicitHeight
                    spacing: 6
                    ModelSwitch {
                        prefix: "result"
                    }
                    Key {
                        text: "原曲"
                        selected: desk.session.original
                        onClicked: desk.session.source("original")
                    }
                    Key {
                        text: "分离音"
                        onClicked: desk.session.source("stems")
                    }
                    Key {
                        text: "MIDI"
                        onClicked: desk.session.source("midi")
                    }
                    Key {
                        text: "恢复全轨"
                        onClicked: desk.session.source("reset")
                    }
                    RangeControls {}
                    Key {
                        objectName: "rehearsalZoom"
                        text: desk.zoomed ? "全曲视图" : "放大选区"
                        enabled: desk.selected || desk.zoomed
                        onClicked: {
                            if (desk.zoomed) {
                                desk.zoomEnd = 0;
                            } else {
                                desk.zoomStart = desk.session.aMs;
                                desk.zoomEnd = desk.session.bMs;
                            }
                        }
                    }
                    Key {
                        text: "清除选区"
                        enabled: desk.selected
                        onClicked: {
                            desk.zoomEnd = 0;
                            desk.session.selection(desk.audio.startMs, desk.endMs, false);
                        }
                    }
                }
                RowLayout {
                    spacing: 8
                    Caption {
                        Layout.preferredWidth: rows.rail
                        Layout.minimumWidth: rows.rail
                        text: "声部   /   S 独奏   M 静音   ·   音源   ·   音量"
                    }
                    RehearsalTimeline {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 26
                        objectName: "rehearsalRuler"
                        workspace: desk
                    }
                }
                RowLayout {
                    visible: chordLine.chords.length > 0
                    spacing: 8
                    RowLayout {
                        Layout.preferredWidth: rows.rail
                        Layout.minimumWidth: rows.rail
                        Layout.maximumWidth: rows.rail
                        spacing: 10
                        Caption {
                            text: "和弦（估计）"
                        }
                        Copy {
                            objectName: "rehearsalCurrentChord"
                            Layout.fillWidth: true
                            text: chordLine.currentLabel || "—"
                            color: chordLine.currentLabel ? desk.accent : desk.muted
                            font.weight: Font.DemiBold
                            font.pixelSize: desk.size + 3
                        }
                        Caption {
                            objectName: "rehearsalChordBar"
                            text: !chordLine.currentChord ? "" : chordLine.currentChord.bar === 0 ? "弱起" : "第 " + chordLine.currentChord.bar + " 小节"
                        }
                    }
                    RehearsalTimeline {
                        id: chordLine
                        objectName: "rehearsalChords"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.max(27, desk.size + 12)
                        workspace: desk
                        chordLane: true
                    }
                }
                RehearsalTrackList {
                    id: rows
                    workspace: desk
                    readonly property int rail: Math.round(Math.max(278, Math.min(410, width * 0.36)))
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Column {
                        id: rowColumn
                        width: rows.width
                        Repeater {
                            model: rows.lanes.length
                            delegate: Rectangle {
                                id: strip
                                required property int index
                                readonly property var lane: rows.lanes[index] || ({})
                                readonly property bool chosen: lane.id === desk.session.leadId
                                readonly property bool expanded: lane.id === "piano" ? desk.pianoOpen : desk.drumsOpen
                                readonly property bool moving: rows.dragging && rows.pressedId === lane.id
                                width: rowColumn.width
                                height: rows.rowHeight
                                color: moving ? Qt.alpha(desk.highlight, 0.16) : lane.solo ? desk.bar : "transparent"
                                Rectangle {
                                    width: parent.width
                                    height: 1
                                    color: desk.line
                                }
                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 8
                                    RowLayout {
                                        Layout.minimumWidth: rows.rail
                                        Layout.maximumWidth: rows.rail
                                        Layout.preferredWidth: rows.rail
                                        spacing: 4
                                        Key {
                                            id: laneName
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 32
                                            tab: true
                                            objectName: "rehearsalLane_" + strip.lane.id
                                            hint: (strip.lane.label || "") + " · 拖动排序"
                                                  + (desk.session.canExport && strip.lane.audio ? " · 拖出窗口保存 WAV" : "")
                                                  + (desk.session.canExport ? " · 右键导出此轨" : "")
                                            Grid {
                                                anchors.left: parent.left
                                                anchors.verticalCenter: parent.verticalCenter
                                                columns: 2
                                                spacing: 2
                                                Repeater {
                                                    model: 6
                                                    delegate: Rectangle {
                                                        width: 2
                                                        height: 2
                                                        radius: desk.glass ? 1 : 0
                                                        color: strip.moving ? desk.highlight : desk.muted
                                                    }
                                                }
                                            }
                                            MouseArea {
                                                anchors.fill: parent
                                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                                preventStealing: true
                                                cursorShape: strip.moving ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                                onPressed: mouse => {
                                                    if (mouse.button === Qt.LeftButton) {
                                                        desk.forceActiveFocus();
                                                        rows.beginDrag(strip.lane.id, mapToItem(rows, mouse.x, mouse.y));
                                                    }
                                                }
                                                onPositionChanged: mouse => {
                                                    if (mouse.buttons & Qt.LeftButton)
                                                        rows.moveDrag(mapToItem(rows, mouse.x, mouse.y));
                                                }
                                                onReleased: mouse => {
                                                    if (mouse.button === Qt.LeftButton) {
                                                        if (rows.releaseDrag() && containsMouse)
                                                            laneName.click();
                                                    } else if (mouse.button === Qt.RightButton && containsMouse) {
                                                        exportMenu.lane = strip.lane;
                                                        exportMenu.popup(laneName, mouse.x, mouse.y);
                                                    }
                                                }
                                                onCanceled: rows.cancelDrag()
                                            }
                                            text: (strip.lane.group ? (strip.expanded ? "− " : "+ ") : strip.lane.parentId ? "    " : "") + (strip.lane.label || "")
                                            contentItem: Copy {
                                                text: laneName.text
                                                leftPadding: 12
                                                color: strip.chosen ? desk.accent : desk.ink
                                                font.weight: strip.chosen ? Font.DemiBold : Font.Normal
                                                font.pixelSize: desk.size - (strip.lane.parentId ? 1 : 0)
                                            }
                                            onClicked: {
                                                if (strip.lane.vocal)
                                                    desk.session.track(strip.lane.id, "lead", 0);
                                                else if (strip.lane.id === "piano")
                                                    desk.pianoOpen = !desk.pianoOpen;
                                                else if (strip.lane.id === "drums")
                                                    desk.drumsOpen = !desk.drumsOpen;
                                            }
                                        }
                                        Key {
                                            visible: !!strip.lane.vocal
                                            text: "唱"
                                            hint: "我要唱这轨"
                                            onClicked: desk.session.track(strip.lane.id, "sing", 0)
                                        }
                                        Key {
                                            objectName: "rehearsalSolo_" + strip.lane.id
                                            text: "S"
                                            hint: (strip.lane.label || "") + " · 独奏（可多选）"
                                            selected: !!strip.lane.solo
                                            onClicked: desk.session.track(strip.lane.id, "solo", 0)
                                        }
                                        Key {
                                            text: "M"
                                            hint: (strip.lane.label || "") + " · 静音"
                                            selected: !!strip.lane.mute
                                            onClicked: desk.session.track(strip.lane.id, "mute", 0)
                                        }
                                        Key {
                                            Layout.preferredWidth: desk.narrow ? 50 : 68
                                            text: strip.lane.useMidi || !strip.lane.audio ? "MIDI" : "录音"
                                            hint: !strip.lane.audio ? "只有合成试听" : strip.lane.midi ? "切换录音和 MIDI" : "只有分离音"
                                            enabled: !!strip.lane.audio && !!strip.lane.midi
                                            onClicked: desk.session.track(strip.lane.id, "source", 0)
                                        }
                                        Level {
                                            Layout.preferredWidth: desk.narrow ? 54 : 80
                                            value: strip.lane.gain || 0
                                            Accessible.name: (strip.lane.label || "") + "音量"
                                            onMoved: desk.session.track(strip.lane.id, "gain", value)
                                        }
                                    }
                                    RehearsalTimeline {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        workspace: desk
                                        objectName: "rehearsalTimeline_" + strip.lane.id
                                        lane: strip.lane
                                        opacity: strip.lane.mute ? 0.4 : 1
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Flow {
                visible: desk.session.karaoke
                Layout.fillWidth: true
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                Layout.preferredHeight: implicitHeight
                spacing: 6
                ModelSwitch {
                    prefix: "karaoke"
                }
                Copy {
                    text: "我唱"
                    height: 32
                }
                SessionSelect {
                    objectName: "rehearsalVoice"
                    implicitWidth: desk.narrow ? 118 : 172
                    model: desk.vocals.map(t => t.label)
                    selectedIndex: desk.leadIndex
                    displayText: desk.vocals[desk.leadIndex]?.label ?? "自由哼唱"
                    onActivated: index => {
                        const voice = desk.vocals[index];
                        if (voice)
                            desk.session.track(voice.id, "lead", 0);
                    }
                }
                Key {
                    objectName: "rehearsalGuide"
                    text: "原唱"
                    enabled: desk.leadIndex >= 0
                    selected: enabled && desk.session.guide
                    onClicked: desk.session.guide = !desk.session.guide
                }
                Key {
                    text: "和声"
                    enabled: desk.leadIndex >= 0 && desk.vocals.length > 1
                    selected: enabled && desk.session.harmony
                    onClicked: desk.session.harmony = !desk.session.harmony
                }
                Key {
                    text: "纯伴奏"
                    enabled: desk.leadIndex >= 0
                    selected: enabled && !desk.session.guide && (desk.vocals.length < 2 || !desk.session.harmony)
                    onClicked: {
                        desk.session.guide = false;
                        desk.session.harmony = false;
                    }
                }
                Key {
                    text: desk.audio.mic ? "麦克风开" : "麦克风关"
                    selected: desk.audio.mic
                    onClicked: desk.audio.mic = !desk.audio.mic
                }
                Key {
                    text: "耳返"
                    selected: desk.audio.monitor
                    enabled: desk.audio.mic
                    hint: "建议戴上耳机后启用"
                    onClicked: desk.audio.monitor = !desk.audio.monitor
                }
                Key {
                    text: desk.session.stage ? "收起舞台" : "MV 舞台 ↗"
                    primary: true
                    onClicked: desk.session.stage = !desk.session.stage
                }
            }
            Loader {
                active: desk.session.karaoke && work.visible
                visible: active
                Layout.fillWidth: true
                Layout.fillHeight: true
                sourceComponent: RehearsalStage {
                    objectName: "rehearsalStage"
                    session: desk.session
                    fontName: desk.fontName
                    preview: desk.session.stage
                }
            }
            RowLayout {
                visible: desk.session.karaoke && !desk.hasLyrics
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                spacing: 6
                Caption {
                    Layout.fillWidth: true
                    text: "A   " + desk.clock(desk.session.aMs, true) + "      B   " + desk.clock(desk.session.bMs, true)
                }
                RangeControls {
                    objectName: "rehearsalFreeLoop"
                }
            }
            RowLayout {
                objectName: "rehearsalSentences"
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                enabled: desk.hasLyrics
                visible: desk.session.karaoke && enabled
                spacing: 6
                Item {
                    Layout.fillWidth: true
                }
                Key {
                    text: "上一句"
                    enabled: desk.session.lineIndex > 0
                    onClicked: desk.session.sentence(-1, false)
                }
                Key {
                    text: "重唱本句"
                    enabled: desk.session.lineIndex >= 0
                    onClicked: desk.session.sentence(0, false)
                }
                Key {
                    text: "循环本句"
                    enabled: desk.session.lineIndex >= 0
                    selected: desk.session.looping
                    onClicked: desk.session.sentence(0, !desk.session.looping)
                }
                Key {
                    text: "下一句"
                    enabled: desk.session.lineIndex + 1 < desk.session.lines.length
                    onClicked: desk.session.sentence(1, false)
                }
                Item {
                    Layout.fillWidth: true
                }
            }
            Rectangle {
                objectName: "rehearsalTransport"
                color: desk.bar
                Layout.fillWidth: true
                implicitHeight: 77
                Level {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.topMargin: -8
                    height: 20
                    from: desk.audio.startMs
                    to: desk.endMs
                    value: desk.audio.positionMs
                    Accessible.name: "音乐工作室播放进度"
                    onMoved: desk.audio.seek(value)
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: desk.inset
                    anchors.rightMargin: desk.inset
                    anchors.topMargin: 8
                    spacing: desk.narrow ? 6 : 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 58
                        spacing: 3
                        Copy {
                            objectName: "rehearsalPlayState"
                            Layout.fillWidth: true
                            color: desk.accent
                            font.weight: Font.DemiBold
                            text: desk.playbackStatus
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: {
                                const status = desk.session.status;
                                if (status && status !== "拆谱完成")
                                    return status;
                                const mode = desk.session.original ? "原曲" : desk.session.karaoke ? "卡拉 OK" : "分轨试听";
                                return mode + (desk.session.bpm > 0 ? "  /  " + Math.round(desk.session.bpm) + " BPM" : "");
                            }
                            ToolTip.visible: statusHover.hovered && truncated
                            ToolTip.text: text
                            HoverHandler { id: statusHover }
                        }
                    }
                    Key {
                        text: "−1 拍"
                        onClicked: desk.beat(-1)
                    }
                    Key {
                        objectName: "rehearsalPlay"
                        text: desk.audio.playing ? "暂停" : "播放"
                        implicitWidth: desk.narrow ? 56 : 84
                        primary: true
                        onClicked: desk.session.toggle()
                    }
                    Key {
                        text: "+1 拍"
                        onClicked: desk.beat(1)
                    }
                    Copy {
                        text: desk.clock(desk.audio.positionMs) + " / " + desk.clock(desk.endMs)
                    }
                    Item {
                        Layout.fillWidth: true
                        visible: !desk.narrow
                    }
                    MenuSelect {
                        Layout.preferredWidth: 83
                        model: ["0.50×", "0.75×", "1.00×", "1.25×", "1.50×", "2.00×"]
                        currentIndex: [0.5, 0.75, 1, 1.25, 1.5, 2].indexOf(desk.audio.rate)
                        Accessible.name: "播放速度（音高随速度改变）"
                        onActivated: index => desk.audio.rate = parseFloat(model[index])
                    }
                    Caption {
                        text: "音量"
                        visible: !desk.narrow
                    }
                    Level {
                        value: desk.audio.volume
                        Layout.preferredWidth: desk.narrow ? 68 : 104
                        Accessible.name: "总音量"
                        onMoved: desk.audio.volume = value
                    }
                }
            }
        }
    }

    Rectangle {
        id: devicesLayer
        visible: desk.deviceReveal > 0 && work.visible
        anchors.fill: parent
        color: desk.glass ? "transparent" : Qt.rgba(0, 0, 0, .32 * desk.deviceReveal)
        MultiEffect {
            visible: desk.glass
            anchors.fill: parent
            source: visible ? work : null
            autoPaddingEnabled: false
            blurEnabled: true
            blur: .5
            brightness: -.12
            opacity: desk.deviceReveal
        }
        MouseArea {
            anchors.fill: parent
            onClicked: mouse => {
                if (!devicePanel.contains(devicePanel.mapFromItem(this, mouse.x, mouse.y)))
                    desk.devices = false;
            }
            onWheel: wheel => wheel.accepted = true
        }
        StudioSheet {
            id: devicePanel
            objectName: "rehearsalDevicePanel"
            reveal: desk.deviceReveal
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Math.min(desk.inset, 20)
                RowLayout {
                    Copy {
                        Layout.fillWidth: true
                        text: "AUDIO  /  演唱设备"
                        font.weight: Font.DemiBold
                    }
                    Key {
                        text: "关闭"
                        onClicked: desk.devices = false
                    }
                }
                Rule {
                    color: desk.ink
                    implicitHeight: 2
                }
                Flickable {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    contentWidth: width
                    contentHeight: audioSettings.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true
                    ScrollBar.vertical: ScrollBar {}
                    ColumnLayout {
                        id: audioSettings
                        width: parent.width - 12
                        spacing: 14
                        Copy {
                            text: "输出设备"
                        }
                        SessionSelect {
                            objectName: "rehearsalOutput"
                            Layout.fillWidth: true
                            model: desk.audio.outputs
                            displayText: count > 0 ? currentText : "未找到输出设备"
                            selectedIndex: desk.audio.outputIndex
                            onActivated: index => desk.audio.outputIndex = index
                        }
                        RowLayout {
                            Copy {
                                Layout.fillWidth: true
                                text: "输入设备"
                            }
                            Key {
                                text: desk.audio.mic ? "关闭麦克风" : "开启麦克风"
                                selected: desk.audio.mic
                                onClicked: desk.audio.mic = !desk.audio.mic
                            }
                        }
                        SessionSelect {
                            objectName: "rehearsalInput"
                            Layout.fillWidth: true
                            model: desk.audio.inputs
                            displayText: count > 0 ? currentText : "未找到输入设备"
                            selectedIndex: desk.audio.inputIndex
                            onActivated: index => desk.audio.inputIndex = index
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 5
                            color: desk.line
                            Rectangle {
                                height: parent.height
                                width: desk.audio.mic ? parent.width * Math.min(1, Math.max(0, desk.audio.micLevel)) : 0
                                color: desk.highlight
                            }
                        }
                        RowLayout {
                            Key {
                                text: desk.audio.monitor ? "关闭耳返" : "开启耳返"
                                enabled: desk.audio.mic
                                selected: desk.audio.monitor
                                onClicked: desk.audio.monitor = !desk.audio.monitor
                            }
                            Level {
                                enabled: desk.audio.monitor
                                Layout.fillWidth: true
                                value: desk.audio.monitorVolume
                                Accessible.name: "耳返音量"
                                onMoved: desk.audio.monitorVolume = value
                            }
                            Copy {
                                text: Math.round(desk.audio.monitorVolume * 100) + "%"
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: "戴上耳机后再开启耳返。蓝牙耳机延迟较高时可关闭耳返，保留音高对照。"
                            wrapMode: Text.Wrap
                        }
                        Rule {}
                        RowLayout {
                            Copy {
                                Layout.fillWidth: true
                                text: "音准延迟补偿"
                            }
                            Copy {
                                text: Math.round(desk.audio.latencyMs) + " ms"
                            }
                            Key {
                                text: "归零"
                                onClicked: desk.audio.latencyMs = 0
                            }
                        }
                        Level {
                            Layout.fillWidth: true
                            from: -1000
                            to: 1000
                            stepSize: 5
                            value: desk.audio.latencyMs
                            Accessible.name: "音准延迟补偿"
                            onMoved: desk.audio.latencyMs = value
                        }
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: "暂停歌曲并开启麦克风，将一侧耳机靠近麦克风。校准时会播放短促提示音。"
                        }
                        RowLayout {
                            Key {
                                text: desk.audio.calibrating ? "正在校准…" : "自动校准"
                                enabled: desk.audio.mic && !desk.audio.playing && !desk.audio.calibrating
                                onClicked: desk.audio.calibrate()
                            }
                            Key {
                                visible: desk.audio.playing
                                text: "暂停歌曲"
                                onClicked: desk.audio.pause()
                            }
                        }
                        Copy {
                            Layout.fillWidth: true
                            color: desk.accent
                            text: desk.deviceError
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
    }
    Rectangle {
        visible: desk.compact
        anchors.fill: parent
        color: desk.paper
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 40, 420)
            spacing: 18
            Caption {
                text: "MUSIC STUDIO  /  音乐工作室"
            }
            Rule {
                color: desk.ink
                implicitHeight: 2
            }
            Copy {
                Layout.fillWidth: true
                font.pixelSize: desk.size + 7
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                text: "音乐工作室暂不支持竖屏\n请将播放器窗口拉宽"
            }
            Caption {
                Layout.fillWidth: true
                visible: desk.session.busy || desk.session.queueBusy
                text: "分析仍在后台进行。"
            }
            RowLayout {
                Key {
                    text: "关闭"
                    onClicked: desk.session.close()
                }
                Key {
                    objectName: "rehearsalStopMic"
                    text: "关闭麦克风"
                    visible: desk.audio.mic
                    primary: true
                    onClicked: desk.audio.mic = false
                }
            }
        }
    }
}
