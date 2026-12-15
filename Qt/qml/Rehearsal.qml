pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Window

FocusScope {
    id: desk
    objectName: "rehearsal"
    required property var session
    required property var host
    required property bool compact
    required property bool dark
    required property real textScale
    required property real chromeHeight
    required property real barHeight

    required property string fontName
    readonly property var audio: session.audio
    readonly property var engine: session.engine
    readonly property bool narrow: width < 850
    readonly property bool queueActive: session.queueMix !== "off"
    readonly property bool editing: queueActive || !session.ready || session.busy || setup
    readonly property var sourceModes: ["mix", "vocals", "stems"]
    readonly property bool hasModelResult: !["vocals", "stems"].includes(session.analysisOptions?.mode)
    readonly property string modelName: session.modelId === "roformer" ? "BS-RoFormer-SW" : "HTDemucs"
    readonly property bool windows: Qt.platform.os === "windows"
    readonly property real inset: narrow ? 15 : 28
    readonly property int size: Math.round((narrow ? 13 : 14) * Math.max(0.9, Math.min(1.25, textScale)))
    readonly property color paper: dark ? "#202622" : "#f6f5ed"
    readonly property color bar: dark ? "#272f29" : "#e5e8da"
    readonly property color ink: dark ? "#edf0df" : "#222a25"
    readonly property color muted: dark ? "#b2bbab" : "#626b60"
    readonly property color line: dark ? "#455043" : "#cccec0"
    readonly property color gold: "#d5a348"
    readonly property color accent: dark ? "#edbd70" : "#805600"
    readonly property real endMs: audio.startMs + audio.durationMs
    readonly property bool selected: session.bMs > session.aMs && (session.aMs > audio.startMs || session.bMs < endMs)
    readonly property bool zoomed: zoomEnd > zoomStart
    readonly property var tracks: session.tracks
    readonly property var vocals: tracks.filter(t => t.vocal)
    readonly property int leadIndex: vocals.findIndex(t => t.id === session.leadId)
    readonly property bool hasLyrics: session.lines.length > 0
    readonly property string songHint: {
        if (session.vocalState === "instrumental")
            return vocals.length ? "纯音乐 · 可自由哼唱，或点「唱」指定参考轨" : "纯音乐 · 可在卡拉 OK 中自由哼唱";
        if (session.vocalState === "accompaniment")
            return "伴奏版 · 可能保留和声，点「唱」可手动选择参考轨";
        if (session.vocalState === "uncertain")
            return vocals.length ? "人声不明确 · 试听后点击「唱」选择参考轨" : "人声不明确 · 可自由哼唱";
        return hasLyrics ? "" : "暂无同步歌词 · 可设置 A/B 循环";
    }
    readonly property string deviceError: audio.error || ""
    property bool setup: false
    property bool devices: false
    property bool pianoOpen: false
    property bool drumsOpen: false
    property real zoomStart: 0
    property real zoomEnd: 0
    property bool midiOnly: false
    property string path: ""
    property bool advanced: false
    // Session.changed also reports progress. Ignore those notifications while
    // the user is editing, but reset even when two songs have the same title.
    readonly property string savedForm: JSON.stringify([session.songIdentity, session.analysisOptions])
    property bool formReady: false
    onSavedFormChanged: if (formReady) restoreAnalysisOptions()

    function analysisOptions() {
        return {
            path: desk.path,
            mode: sourceModes[mode.currentIndex],
            strings: mode.currentIndex === 0 && bowedStrings.checked,
            start: range.currentIndex === 1 ? start.numberOr(0) : 0,
            duration: range.currentIndex === 1 ? duration.numberOr(0) : 0,
            voices: voices.currentIndex + 1,
            sensitivity: sensitivity.value,
            bpm: bpm.numberOr(0),
            beat: beatAt.numberOr(-1),
            device: mode.currentIndex === 0 ? ["auto", "cpu", "dml"][device.currentIndex] : "auto"
        };
    }
    function restoreAnalysisOptions() {
        const saved = session.analysisOptions || {};
        bowedStrings.checked = saved.mode === "mix" && saved.strings === true;
        mode.currentIndex = Math.max(0, sourceModes.indexOf(saved.mode));
        desk.path = saved.path || "";
        range.currentIndex = saved.start > 0 || saved.duration > 0 ? 1 : 0;
        start.text = saved.start > 0 ? String(saved.start) : "";
        duration.text = saved.duration > 0 ? String(saved.duration) : "";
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
        // A cached result is ready to audition immediately. A cache miss
        // leaves the analysis controls visible without starting a job.
        setup = false;
    }

    function clock(ms, decimal = false) {
        const t = Math.max(0, Math.round((ms || 0) / 100));
        return String(Math.floor(t / 600)).padStart(2, "0") + ":" + String(Math.floor(t / 10) % 60).padStart(2, "0") + (decimal ? "." + (t % 10) : "");
    }
    function beat(delta) {
        audio.seek(Math.max(audio.startMs, Math.min(endMs, audio.positionMs + delta * 60000 / (session.bpm || 120))));
    }
    function back() {
        if (compact)
            session.close();
        else if (engine.approvalRequired)
            engine.decline();
        else if (devices)
            devices = false;
        else if (setup)
            setup = false;
        else
            session.close();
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
        if (event.key === Qt.Key_Escape)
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
    onQueueActiveChanged: {
        if (queueActive)
            setup = false;
    }
    onCompactChanged: {
        if (compact)
            devices = false;
    }

    Window {
        id: fallback
        property var activeDialog: null
        title: "排练室"
        width: 720
        height: 520
        transientParent: desk.host
        modality: Qt.WindowModal
        flags: Qt.Dialog
        onClosing: if (activeDialog)
            activeDialog.close()
    }
    FileDialog {
        id: recordingDialog
        title: "选择可分析的本地歌曲或 MV"
        nameFilters: ["音频和视频 (*.wav *.flac *.mp3 *.ogg *.opus *.m4a *.aac *.mp4 *.mkv *.webm *.mov)", "所有文件 (*)"]
        onAccepted: {
            desk.path = selectedFile.toString();
            desk.hideDialog();
        }
        onRejected: desk.hideDialog()
    }
    FolderDialog {
        id: stemsDialog
        title: "选择含对齐 WAV 或 FLAC 的分轨文件夹"
        onAccepted: {
            desk.path = selectedFolder.toString();
            desk.hideDialog();
        }
        onRejected: desk.hideDialog()
    }
    FolderDialog {
        id: exportDialog
        title: desk.midiOnly ? "导出 MIDI 总谱和分谱" : "导出分轨、乐谱与离线试听页"
        onAccepted: {
            desk.session.exportTo(selectedFolder, desk.midiOnly);
            desk.hideDialog();
        }
        onRejected: desk.hideDialog()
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
            color: key.down || key.primary || (key.selected && !key.tab) ? desk.ink : key.hovered ? desk.line : "transparent"
            border.width: key.visualFocus || !key.tab ? 1 : 0
            border.color: key.visualFocus ? desk.gold : desk.line
            Rectangle {
                visible: key.selected && key.tab
                height: 3
                width: parent.width
                anchors.bottom: parent.bottom
                color: desk.gold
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
            color: choice.hovered ? desk.bar : "transparent"
            border.color: choice.visualFocus ? desk.gold : desk.line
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
                color: desk.gold
            }
        }
        handle: Rectangle {
            x: level.leftPadding + level.visualPosition * (level.availableWidth - width)
            y: (level.height - height) / 2
            width: 7
            height: level.pressed ? 21 : 16
            color: desk.ink
            border.color: level.visualFocus ? desk.gold : desk.ink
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
            color: desk.bar
            border.color: field.activeFocus ? desk.gold : desk.line
        }
    }

    MouseArea {
        anchors.fill: parent
        anchors.bottomMargin: (!desk.session.ready || desk.queueActive) && !desk.compact ? desk.barHeight : 0
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onPressed: desk.forceActiveFocus()
        onWheel: wheel => wheel.accepted = true
        onClicked: mouse => {
            if (desk.editing && !desk.compact && mouse.x < analysisPanel.x)
                desk.back();
        }
    }
    Rectangle {
        id: analysisPanel
        visible: desk.editing && !desk.compact
        color: desk.paper
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.bottomMargin: !desk.session.ready || desk.queueActive ? desk.barHeight : 0
        width: Math.min(parent.width, Math.max(480, parent.width * 0.48))
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: desk.inset
            anchors.topMargin: desk.chromeHeight + desk.inset
            spacing: 14
            RowLayout {
                Caption {
                    Layout.fillWidth: true
                    text: "RHINE LAB   /   REHEARSAL"
                    font.letterSpacing: 1
                }
                Key {
                    objectName: "rehearsalClose"
                    text: desk.setup ? "← 返回分轨" : "关闭"
                    onClicked: desk.back()
                }
            }
            Rule {
                implicitHeight: 2
                color: desk.ink
            }
            Copy {
                Layout.fillWidth: true
                text: desk.session.title || "排练室"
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
                    spacing: 12
                    RowLayout {
                        spacing: 6
                        Copy {
                            Layout.fillWidth: true
                            text: "全部歌曲"
                        }
                        Key {
                            objectName: "queueOriginal"
                            text: "原声"
                            selected: !desk.queueActive
                            hint: "关闭自动预拆，恢复原声播放"
                            onClicked: desk.session.queueMix = "off"
                        }
                        Key {
                            objectName: "queueVocals"
                            text: "清唱（含和声）"
                            selected: desk.session.queueMix === "vocals"
                            enabled: !desk.session.shuffle && !desk.session.busy
                            onClicked: desk.session.queueMix = "vocals"
                        }
                        Key {
                            objectName: "queueNoDrums"
                            text: "去鼓点"
                            selected: desk.session.queueMix === "noDrums"
                            enabled: !desk.session.shuffle && !desk.session.busy
                            onClicked: desk.session.queueMix = "noDrums"
                        }
                    }
                    Caption {
                        objectName: "queueHint"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: {
                            if (desk.session.shuffle)
                                return "随机播放时已停用自动预拆。退出随机播放后可重新开启。";
                            if (desk.queueActive)
                                return desk.modelName + " 自动预拆下一首，关闭排练室后仍然生效。切回「原声」可换模型。";
                            if (desk.session.busy)
                                return "请先完成或取消本次拆谱，再切换全部歌曲的播放模式。";
                            return "选择「清唱」或「去鼓点」后，将自动预拆下一首。";
                        }
                    }
                    Rule {}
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
                        visible: !desk.queueActive && mode.currentIndex === 0
                        Layout.fillWidth: true
                        Copy {
                            Layout.fillWidth: true
                            text: "分轨模型"
                        }
                        ModelSwitch {
                            prefix: "analysis"
                        }
                    }
                    ColumnLayout {
                        visible: desk.queueActive || desk.session.busy
                        Layout.fillWidth: true
                        spacing: 12
                        RowLayout {
                            Caption {
                                Layout.fillWidth: true
                                text: desk.queueActive ? "QUEUE  /  队列播放" : "ANALYSIS  /  正在拆谱"
                            }
                            Caption {
                                visible: !desk.queueActive && text.length > 0
                                text: desk.session.backendLabel || ""
                            }
                            Copy {
                                objectName: "queuePercent"
                                visible: desk.queueActive && desk.session.queueBusy
                                text: Math.round(progressBar.fraction * 100) + "%"
                            }
                        }
                        Rectangle {
                            id: progressBar
                            readonly property real fraction: Math.max(0, Math.min(1, desk.queueActive ? desk.session.queueProgress : desk.session.progress))
                            visible: !desk.queueActive || desk.session.queueBusy
                            color: desk.line
                            implicitHeight: 4
                            Layout.fillWidth: true
                            Rectangle {
                                color: desk.gold
                                height: parent.height
                                width: parent.width * progressBar.fraction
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
                            text: "可以关闭排练室，歌曲播放和分析都会继续。"
                        }
                    }
                    ColumnLayout {
                        objectName: "singleSongOptions"
                        visible: !desk.queueActive && !desk.session.busy
                        Layout.fillWidth: true
                        spacing: 12
                        RowLayout {
                            Copy {
                                text: "音源"
                                Layout.fillWidth: true
                            }
                            MenuSelect {
                                id: mode
                                objectName: "rehearsalSourceMode"
                                model: ["完整混音", "独立人声", "已有分轨"]
                                onActivated: desk.path = ""
                            }
                            Key {
                                text: mode.currentIndex === 2 ? "选择文件夹" : "匹配本地文件"
                                onClicked: desk.showDialog(mode.currentIndex === 2 ? stemsDialog : recordingDialog)
                            }
                        }
                        RowLayout {
                            visible: desk.path !== ""
                            Caption {
                                Layout.fillWidth: true
                                text: desk.path
                                elide: Text.ElideMiddle
                            }
                            Key {
                                text: "移除"
                                onClicked: desk.path = ""
                            }
                        }
                        RowLayout {
                            Copy {
                                text: "分析范围"
                                Layout.fillWidth: true
                            }
                            MenuSelect {
                                id: range
                                objectName: "rehearsalRange"
                                model: ["完整歌曲", "指定片段"]
                            }
                        }
                        RowLayout {
                            visible: range.currentIndex === 1
                            Copy {
                                text: "起点（秒）"
                                Layout.fillWidth: true
                            }
                            Seconds {
                                id: start
                                objectName: "rehearsalStart"
                                placeholderText: "0"
                                Accessible.name: "起点（秒）"
                            }
                            Copy {
                                text: "长度（秒）"
                            }
                            Seconds {
                                id: duration
                                objectName: "rehearsalDuration"
                                placeholderText: "至结尾"
                                Accessible.name: "长度（秒）"
                            }
                        }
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
                            text: desk.advanced ? "−  高级选项" : mode.currentIndex === 0 && bowedStrings.checked ? "+  高级选项 · 弓弦乐组已开启" : "+  高级选项"
                            tab: true
                            onClicked: desk.advanced = !desk.advanced
                        }
                        CheckBox {
                            id: bowedStrings
                            objectName: "rehearsalStrings"
                            Layout.fillWidth: true
                            visible: desk.advanced && mode.currentIndex === 0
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
                            palette.highlight: desk.gold
                        }
                        Caption {
                            objectName: "rehearsalStringsHint"
                            Layout.fillWidth: true
                            visible: bowedStrings.visible && bowedStrings.checked
                            text: "从「其他伴奏」中分出弓弦乐组，需额外约 84 MB 的本地模型。分析耗时会增加，建议先试指定片段。"
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            visible: desk.advanced && mode.currentIndex === 0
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
                                Accessible.name: "片段内拍点（秒）"
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            text: (desk.windows && mode.currentIndex === 0 && device.currentIndex === 0
                                   ? "自动模式优先使用 DirectML。" : "播放器在本机分析。")
                                   + (desk.modelName === "BS-RoFormer-SW" && mode.currentIndex === 0
                                      ? "请将 353 MB 的 BS-RoFormer-SW 模型放入模型文件夹。"
                                      : "首次分析按需下载基础模型。")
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
                Item {
                    visible: !desk.queueActive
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
                    enabled: !desk.queueActive && (desk.session.busy || mode.currentIndex !== 2 || desk.path.length > 0)
                    onClicked: {
                        if (desk.session.busy) {
                            desk.session.cancel();
                            return;
                        }
                        desk.session.analyze(desk.analysisOptions());
                        desk.setup = false;
                    }
                }
            }
        }
    }

    Rectangle {
        id: work
        anchors.fill: parent
        visible: !desk.compact && !desk.editing
        color: desk.paper
        enabled: visible && !desk.devices
        ColumnLayout {
            anchors.fill: parent
            anchors.topMargin: desk.chromeHeight + 10
            spacing: 9
            RowLayout {
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                spacing: desk.narrow ? 6 : 12
                Key {
                    text: "← 返回"
                    tab: true
                    onClicked: desk.session.close()
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Caption {
                        objectName: "resultBackend"
                        Layout.fillWidth: true
                        text: desk.session.backendLabel || "REHEARSAL  /  排练室"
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
                    objectName: "rehearsalQueueSettings"
                    text: desk.narrow ? "队列" : "队列播放"
                    hint: "设置全部歌曲的播放模式和自动预拆"
                    onClicked: desk.setup = true
                }
                Key {
                    text: desk.narrow ? "乐队" : "桌面乐队"
                    selected: desk.session.band
                    hint: !desk.session.connected ? "请在明日方舟桌宠中开启桌面乐队" : "联动桌面乐队"
                    onClicked: desk.session.band = !desk.session.band
                }
                Key {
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
                        visible: desk.hasModelResult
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
                Flickable {
                    id: rows
                    readonly property int rail: Math.round(Math.max(278, Math.min(410, width * 0.36)))
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: width
                    contentHeight: rowColumn.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    Column {
                        id: rowColumn
                        width: rows.width
                        Repeater {
                            model: desk.tracks.length
                            delegate: Rectangle {
                                id: strip
                                required property int index
                                readonly property var lane: desk.tracks[index] || ({})
                                readonly property bool chosen: lane.id === desk.session.leadId
                                readonly property bool expanded: lane.id === "piano" ? desk.pianoOpen : desk.drumsOpen
                                visible: !!lane.id && (!lane.parentId || (lane.parentId === "piano" ? desk.pianoOpen : desk.drumsOpen))
                                width: rowColumn.width
                                height: desk.narrow ? 49 : 56
                                color: lane.solo ? desk.bar : "transparent"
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
                                            hint: strip.lane.label || ""
                                            enabled: !!strip.lane.group || !!strip.lane.vocal
                                            opacity: 1
                                            text: (strip.lane.group ? (strip.expanded ? "− " : "+ ") : strip.lane.parentId ? "    " : "") + (strip.lane.label || "")
                                            contentItem: Copy {
                                                text: laneName.text
                                                color: strip.chosen ? desk.accent : desk.ink
                                                font.weight: strip.chosen ? Font.DemiBold : Font.Normal
                                                font.pixelSize: desk.size - (strip.lane.parentId ? 1 : 0)
                                            }
                                            onClicked: {
                                                if (strip.lane.vocal)
                                                    desk.session.track(strip.lane.id, "lead", 0);
                                                else if (strip.lane.id === "piano")
                                                    desk.pianoOpen = !desk.pianoOpen;
                                                else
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
                                        lane: strip.lane
                                        opacity: strip.lane.mute ? 0.4 : 1
                                    }
                                }
                            }
                        }
                    }
                }
                Rule {}
                RowLayout {
                    spacing: 6
                    Caption {
                        Layout.fillWidth: true
                        text: desk.selected ? "选区 " + desk.clock(desk.session.aMs, true) + " – " + desk.clock(desk.session.bMs, true) : "点击音符定位，拖选循环。方向键逐拍跳转。"
                    }
                    Key {
                        text: "重新分析"
                        onClicked: desk.setup = true
                    }
                    Key {
                        text: "导出 MIDI"
                        onClicked: {
                            desk.midiOnly = true;
                            desk.showDialog(exportDialog);
                        }
                    }
                    Key {
                        text: "导出全部 ↗"
                        hint: "包括分轨、MIDI、音符表、分析摘要和含原曲的离线试听页"
                        onClicked: {
                            desk.midiOnly = false;
                            desk.showDialog(exportDialog);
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
                    visible: desk.hasModelResult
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
            Caption {
                visible: text.length > 0
                Layout.leftMargin: desk.inset
                Layout.rightMargin: desk.inset
                Layout.fillWidth: true
                color: desk.accent
                text: desk.deviceError || [desk.session.status, desk.session.karaoke ? "" : desk.songHint].filter(Boolean).join("    /    ")
            }
            Rectangle {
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
                    Accessible.name: "排练播放进度"
                    onMoved: desk.audio.seek(value)
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: desk.inset
                    anchors.rightMargin: desk.inset
                    anchors.topMargin: 8
                    spacing: desk.narrow ? 6 : 12
                    Caption {
                        Layout.fillWidth: true
                        visible: !desk.narrow
                        text: (desk.session.original ? "原曲" : desk.session.karaoke ? "卡拉 OK" : "分轨试听") + (desk.session.bpm > 0 ? "    /    " + Math.round(desk.session.bpm) + " BPM" : "")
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
        visible: desk.devices && !desk.compact && work.visible
        anchors.fill: parent
        color: "#660d1410"
        MouseArea {
            anchors.fill: parent
            onClicked: mouse => {
                if (mouse.x < devicePanel.x)
                    desk.devices = false;
            }
            onWheel: wheel => wheel.accepted = true
        }
        Rectangle {
            id: devicePanel
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            color: desk.paper
            width: Math.min(480, parent.width)
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: desk.inset
                anchors.topMargin: desk.chromeHeight + desk.inset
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
                                color: desk.gold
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
                text: "REHEARSAL  /  排练室"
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
                text: "排练室暂不支持竖屏\n请将播放器窗口拉宽"
            }
            Caption {
                Layout.fillWidth: true
                visible: desk.session.busy || desk.session.queueBusy
                text: "分析仍在后台进行。"
            }
            RowLayout {
                Key {
                    text: "退出排练室"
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
