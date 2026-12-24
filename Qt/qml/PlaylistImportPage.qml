pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// 独立歌单导入页：使用纯 Qt Quick 实现，同时遵循 Apple HIG 触控/层级规范与莱茵设计令牌。
// 完整支持莱茵浅色、莱茵深色、透明浅色、透明深色四种主题，以及横竖屏响应式布局。
Item {
    id: root

    required property var backend

    readonly property bool isIos: Qt.platform.os === "ios"
    readonly property bool dark: backend && backend.state && backend.state.dark === true
    readonly property bool glass: backend && backend.state && backend.state.glassCase === true
    readonly property bool reduced: backend && backend.state && backend.state.reduced === true
    readonly property bool landscape: width >= 760 && width > height

    readonly property var importState: backend ? backend.playlistImportState : ({})
    readonly property string phase: importState.phase || "idle"
    readonly property bool isRunning: phase === "parsing" || phase === "running"
    readonly property bool isCompleted: phase === "completed"
    readonly property bool isFailed: phase === "failed"
    readonly property bool isCancelled: phase === "cancelled"
    readonly property int completedCount: importState.completed || 0
    readonly property int totalCount: importState.total || 0
    readonly property real progressRatio: totalCount > 0 ? Math.min(1, Math.max(0, completedCount / totalCount)) : 0
    readonly property var unmatchedList: importState.unmatched || []
    readonly property var failedList: importState.failedWrites || []
    readonly property var searchState: backend ? backend.importSearchState : ({})
    readonly property var searchItems: searchState.items || []
    readonly property bool searchLoading: searchState.loading === true
    readonly property string searchAddingId: searchState.addingId || ""
    readonly property bool searchAdded: searchState.added === true

    property string shareText: ""
    property string customPlaylistName: ""
    property string targetMode: "newPlaylist"
    property int detailFilter: 0 // 0: 未匹配, 1: 写入失败
    property bool showDetails: true
    property bool copiedFeedback: false

    // 手动搜索补录弹窗状态。
    property bool manualDialogOpen: false
    property int manualSourceIndex: -1
    property bool manualFromFailed: false
    property string manualQuery: ""
    property string manualOriginalTitle: ""

    onSearchAddedChanged: {
        if (searchAdded && manualDialogOpen) {
            closeManualSearch();
        }
    }

    Timer {
        id: copyResetTimer
        interval: 1800
        onTriggered: root.copiedFeedback = false
    }

    // 三套主题令牌（与 ResponsiveHudCanvas 设置页实色背景完全一致）。
    // 透明主题在移动端统一使用深蓝实色底板，避免透出底层 3D 场景影响表单可读性。
    readonly property color pageBg: {
        if (glass) {
            return "#0E1420";
        }
        return dark ? "#131C18" : "#EEECE4";
    }
    readonly property color cardBg: {
        if (glass) {
            return "#182132";
        }
        return dark ? "#202A23" : "#E8E6DC";
    }
    readonly property color cardBorder: {
        if (glass) {
            return "#32425E";
        }
        return dark ? "#3B473D" : "#BDC0B3";
    }
    readonly property color insetBg: {
        if (glass) {
            return "#212D42";
        }
        return dark ? "#2A352C" : "#DEDFD1";
    }
    readonly property color inkPrimary: {
        if (glass) {
            return "#ECF1F8";
        }
        return dark ? "#ECEEE2" : "#151C17";
    }
    readonly property color inkSecondary: {
        if (glass) {
            return "#9AA8BE";
        }
        return dark ? "#A1AD99" : "#676E63";
    }
    readonly property color lineColor: {
        if (glass) {
            return "#32425E";
        }
        return dark ? "#3B473D" : "#BDC0B3";
    }
    readonly property color accentBar: {
        if (glass) {
            return "#6EB4FF";
        }
        return "#C79B39";
    }
    readonly property color accentText: {
        if (glass) {
            return "#6EB4FF";
        }
        return dark ? "#C79B39" : "#805600";
    }
    readonly property color primaryBtnBg: {
        if (glass) {
            return "#6EB4FF";
        }
        return dark ? "#ECEEE2" : "#151C17";
    }
    readonly property color primaryBtnText: {
        if (glass) {
            return "#0E1420";
        }
        return dark ? "#131C18" : "#EEECE4";
    }
    readonly property color dangerColor: dark ? "#F08060" : "#994320"
    readonly property color warningBg: dark ? Qt.rgba(199 / 255, 155 / 255, 57 / 255, 0.16) : Qt.rgba(213 / 255, 163 / 255, 72 / 255, 0.16)
    readonly property color successColor: dark ? "#72D69A" : "#1F6E43"

    readonly property real cardRadius: glass ? 16 : 6
    readonly property real controlRadius: glass ? 12 : 4
    readonly property real pillRadius: glass ? 24 : 4
    readonly property real safeTop: isIos ? (landscape ? 24 : 56) : 24
    readonly property real safeBottom: isIos ? 28 : 24
    readonly property real sidePadding: landscape ? 28 : 20

    focus: true
    Keys.onEscapePressed: {
        if (root.manualDialogOpen) {
            root.closeManualSearch();
        } else {
            root.closePage();
        }
    }

    function closePage() {
        if (root.backend) {
            root.backend.closePlaylistImport();
        }
    }

    function copyCurrentList() {
        if (!root.backend) {
            return;
        }
        var items = root.detailFilter === 0 ? root.unmatchedList : root.failedList;
        if (!items || items.length === 0) {
            return;
        }
        var lines = [];
        for (var i = 0; i < items.length; ++i) {
            var entry = items[i];
            var title = entry.title || "";
            var artist = entry.artist || "";
            var reason = entry.reason || entry.message || "";
            var line = artist.length > 0 ? (title + " - " + artist) : title;
            if (reason.length > 0) {
                line += "（" + reason + "）";
            }
            lines.push(line);
        }
        root.backend.copyText(lines.join("\n"));
        root.copiedFeedback = true;
        copyResetTimer.restart();
    }

    function openManualSearch(index, entry, fromFailed) {
        root.manualSourceIndex = index;
        root.manualFromFailed = fromFailed;
        root.manualOriginalTitle = entry.title || "";
        root.manualQuery = entry.title || "";
        root.manualDialogOpen = true;
        if (root.backend && root.manualQuery.trim().length > 0) {
            root.backend.searchImportTrack(root.manualQuery.trim());
        }
    }

    function runManualSearch() {
        if (!root.backend) {
            return;
        }
        root.backend.searchImportTrack(root.manualQuery.trim());
    }

    function closeManualSearch() {
        root.manualDialogOpen = false;
        if (root.backend) {
            root.backend.clearImportSearch();
        }
    }

    function formatDuration(ms) {
        if (!ms || ms <= 0) {
            return "";
        }
        var totalSec = Math.round(ms / 1000);
        var min = Math.floor(totalSec / 60);
        var sec = totalSec % 60;
        return min + ":" + (sec < 10 ? "0" : "") + sec;
    }

    function pasteFromClipboard() {
        if (!root.backend) {
            return;
        }
        var text = root.backend.clipboardText();
        if (text && text.length > 0) {
            root.shareText = text;
        }
    }

    function submitImport() {
        if (!root.backend || root.isRunning) {
            return;
        }
        var trimmed = root.shareText.trim();
        if (trimmed.length === 0) {
            return;
        }
        root.detailFilter = 0;
        root.backend.startPlaylistImport(trimmed, root.targetMode, root.customPlaylistName.trim());
    }

    // 拦截底层 3D 场景与 HUD 的点击穿透。
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: function (wheel) { wheel.accepted = true; }
    }

    // 实色背景层（与设置页一致）。
    Rectangle {
        anchors.fill: parent
        color: root.pageBg
    }

    // 主容器。
    Item {
        id: shell
        anchors.fill: parent
        anchors.topMargin: root.safeTop
        anchors.bottomMargin: root.safeBottom
        anchors.leftMargin: root.sidePadding
        anchors.rightMargin: root.sidePadding

        Item {
            id: centered
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, 1080)

            // 顶部导航栏（严格对齐 ResponsiveHudCanvas::header 设置页样式）。
            Item {
                id: header
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: root.glass ? 52 : 58

                Item {
                    id: backButton
                    width: 44
                    height: 44
                    x: -10
                    anchors.verticalCenter: parent.verticalCenter
                    opacity: backArea.pressed ? 0.45 : 1.0

                    Canvas {
                        id: backChevron
                        width: 22
                        height: 22
                        anchors.centerIn: parent
                        property color strokeColor: root.inkPrimary
                        onStrokeColorChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.strokeStyle = strokeColor;
                            ctx.lineWidth = 2.2;
                            ctx.lineCap = "round";
                            ctx.lineJoin = "round";
                            ctx.beginPath();
                            ctx.moveTo(14, 4);
                            ctx.lineTo(7, 11);
                            ctx.lineTo(14, 18);
                            ctx.stroke();
                        }
                    }

                    MouseArea {
                        id: backArea
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.closePage()
                    }
                }

                Column {
                    anchors.left: backButton.right
                    anchors.leftMargin: root.glass ? 6 : 8
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: root.glass ? 0 : 2

                    Text {
                        visible: !root.glass
                        text: "RHINE MUSIC DATABASE / AUDIO ARCHIVE"
                        color: root.inkSecondary
                        font.pixelSize: 9
                        font.weight: Font.Normal
                        font.letterSpacing: 0.8
                        elide: Text.ElideRight
                        width: parent.width
                    }

                    Text {
                        text: "导入外部歌单"
                        color: root.inkPrimary
                        font.pixelSize: root.glass ? 27 : 25
                        font.weight: root.glass ? Font.Bold : Font.DemiBold
                        elide: Text.ElideRight
                        width: parent.width
                    }
                }
            }

            // 内容区：横屏双栏，竖屏单栏滚动。
            Item {
                anchors.top: header.bottom
                anchors.topMargin: 16
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right

                // 横屏双栏布局。
                RowLayout {
                    anchors.fill: parent
                    spacing: 20
                    visible: root.landscape

                    Flickable {
                        Layout.preferredWidth: Math.round((parent.width - 20) * 0.44)
                        Layout.fillHeight: true
                        contentWidth: width
                        contentHeight: leftColumn.implicitHeight + 24
                        flickableDirection: Flickable.VerticalFlick
                        pressDelay: 0
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        ColumnLayout {
                            id: leftColumn
                            width: parent.width
                            spacing: 14

                            Loader {
                                Layout.fillWidth: true
                                sourceComponent: inputCardComponent
                            }
                            Loader {
                                Layout.fillWidth: true
                                sourceComponent: targetCardComponent
                            }
                            Loader {
                                Layout.fillWidth: true
                                sourceComponent: primaryActionComponent
                            }
                        }
                    }

                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: width
                        contentHeight: rightColumn.implicitHeight + 32
                        flickableDirection: Flickable.VerticalFlick
                        pressDelay: 0
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        ColumnLayout {
                            id: rightColumn
                            width: parent.width
                            spacing: 14

                            Loader {
                                Layout.fillWidth: true
                                sourceComponent: statusPanelComponent
                            }
                        }
                    }
                }

                // 竖屏单栏布局。
                Flickable {
                    anchors.fill: parent
                    contentWidth: width
                    contentHeight: portraitColumn.implicitHeight + 48
                    flickableDirection: Flickable.VerticalFlick
                    pressDelay: 0
                    clip: true
                    visible: !root.landscape
                    boundsBehavior: Flickable.StopAtBounds

                    ColumnLayout {
                        id: portraitColumn
                        width: parent.width
                        spacing: 14

                        Loader {
                            Layout.fillWidth: true
                            sourceComponent: inputCardComponent
                        }
                        Loader {
                            Layout.fillWidth: true
                            sourceComponent: targetCardComponent
                        }
                        Loader {
                            Layout.fillWidth: true
                            sourceComponent: primaryActionComponent
                        }
                        Loader {
                            Layout.fillWidth: true
                            sourceComponent: statusPanelComponent
                        }
                    }
                }
            }
        }
    }

    // 卡片 1：分享链接输入。
    Component {
        id: inputCardComponent
        Rectangle {
            radius: root.cardRadius
            color: root.cardBg
            border.width: 1
            border.color: root.cardBorder
            implicitHeight: innerCol.implicitHeight + 32

            ColumnLayout {
                id: innerCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: "歌单分享链接或文案"
                        color: root.inkPrimary
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                    }

                    Rectangle {
                        Layout.preferredHeight: 32
                        Layout.preferredWidth: 96
                        radius: root.glass ? 16 : 4
                        color: pasteArea.pressed ? root.accentBar : root.insetBg

                        Text {
                            anchors.centerIn: parent
                            text: "粘贴剪贴板"
                            color: pasteArea.pressed ? root.primaryBtnText : root.accentText
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: pasteArea
                            anchors.fill: parent
                            enabled: !root.isRunning
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.pasteFromClipboard()
                        }
                    }

                    Rectangle {
                        visible: root.shareText.length > 0 && !root.isRunning
                        Layout.preferredHeight: 32
                        Layout.preferredWidth: 52
                        radius: root.glass ? 16 : 4
                        color: clearArea.pressed ? root.lineColor : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "清空"
                            color: root.inkSecondary
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: clearArea
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.shareText = ""
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.landscape ? 132 : 104
                    radius: root.controlRadius
                    color: root.insetBg
                    border.width: shareInput.activeFocus ? 1.5 : 1
                    border.color: shareInput.activeFocus ? root.accentBar : root.lineColor

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 10
                        contentWidth: width
                        contentHeight: Math.max(height, shareInput.contentHeight)
                        clip: true

                        TextEdit {
                            id: shareInput
                            objectName: "playlistShareInput"
                            width: parent.width
                            height: Math.max(parent.height, contentHeight)
                            enabled: !root.isRunning
                            text: root.shareText
                            onTextChanged: {
                                if (root.shareText !== text) {
                                    root.shareText = text;
                                }
                            }
                            color: root.inkPrimary
                            selectionColor: root.accentBar
                            selectedTextColor: root.primaryBtnText
                            font.pixelSize: 14
                            wrapMode: TextEdit.WrapAnywhere
                            selectByMouse: true

                            Text {
                                anchors.fill: parent
                                text: "粘贴网易云、QQ 音乐、酷我、汽水、Spotify 等公开歌单链接或分享文案…"
                                color: root.inkSecondary
                                font.pixelSize: 13
                                wrapMode: Text.WordWrap
                                visible: root.shareText.length === 0
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: "歌单链接将直接发往第三方公共解析服务 playlistout-api.lengxiqwq.com（由开源项目 Playlist Out 提供），仅解析公开歌单文字元数据，不上传 Apple 凭据或源平台账号。"
                    color: root.inkSecondary
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    text: "开源服务来源：github.com/LengxiQwQ/playlistout ↗"
                    color: root.accentText
                    font.pixelSize: 12
                    elide: Text.ElideRight

                    TapHandler {
                        onTapped: Qt.openUrlExternally("https://github.com/LengxiQwQ/playlistout")
                    }
                }
            }
        }
    }

    // 卡片 2：写入目标（Apple HIG 分段选择器）。
    Component {
        id: targetCardComponent
        Rectangle {
            radius: root.cardRadius
            color: root.cardBg
            border.width: 1
            border.color: root.cardBorder
            implicitHeight: targetCol.implicitHeight + 32

            ColumnLayout {
                id: targetCol
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                Text {
                    text: "写入目标"
                    color: root.inkPrimary
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: root.glass ? 12 : 4
                    color: root.insetBg

                    Row {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 3

                        Repeater {
                            model: [
                                { id: "newPlaylist", label: "新建播放列表" },
                                { id: "favorites", label: "喜爱歌曲" }
                            ]
                            delegate: Rectangle {
                                id: segItem
                                required property var modelData
                                readonly property bool selected: root.targetMode === segItem.modelData.id
                                width: (parent.width - 3) / 2
                                height: parent.height
                                radius: root.glass ? 9 : 3
                                color: selected ? root.cardBg : "transparent"
                                border.width: selected && !root.glass ? 1 : 0
                                border.color: root.lineColor

                                Text {
                                    anchors.centerIn: parent
                                    text: segItem.modelData.label
                                    color: segItem.selected ? root.inkPrimary : root.inkSecondary
                                    font.pixelSize: 13
                                    font.weight: segItem.selected ? Font.DemiBold : Font.Normal
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: !root.isRunning
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.targetMode = segItem.modelData.id
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: root.targetMode === "newPlaylist"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    radius: root.controlRadius
                    color: root.insetBg
                    border.width: playlistNameInput.activeFocus ? 1.5 : 1
                    border.color: playlistNameInput.activeFocus ? root.accentBar : root.lineColor

                    TextInput {
                        id: playlistNameInput
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        enabled: !root.isRunning
                        text: root.customPlaylistName
                        onTextChanged: {
                            if (root.customPlaylistName !== text) {
                                root.customPlaylistName = text;
                            }
                        }
                        color: root.inkPrimary
                        font.pixelSize: 14
                        selectByMouse: true
                        maximumLength: 100

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "新歌单名称（留空沿用原歌单名）"
                            color: root.inkSecondary
                            font.pixelSize: 13
                            visible: root.customPlaylistName.length === 0
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    // 卡片 3：主操作按钮（最小 48px 高度）。
    Component {
        id: primaryActionComponent
        Rectangle {
            id: actionButton
            readonly property bool canStart: !root.isRunning && root.shareText.trim().length > 0
            Layout.fillWidth: true
            implicitHeight: 48
            radius: root.pillRadius
            color: {
                if (root.isRunning) {
                    return root.cardBg;
                }
                if (!actionButton.canStart) {
                    return root.insetBg;
                }
                return actionArea.pressed ? root.accentBar : root.primaryBtnBg;
            }
            border.width: root.isRunning ? 1.5 : 0
            border.color: root.dangerColor

            Text {
                anchors.centerIn: parent
                text: root.isRunning ? "取消导入" : "一键匹配并写入"
                color: {
                    if (root.isRunning) {
                        return root.dangerColor;
                    }
                    if (!actionButton.canStart) {
                        return root.inkSecondary;
                    }
                    return root.primaryBtnText;
                }
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }

            MouseArea {
                id: actionArea
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                enabled: root.isRunning || actionButton.canStart
                onClicked: {
                    if (root.isRunning) {
                        root.backend.cancelPlaylistImport();
                    } else {
                        root.submitImport();
                    }
                }
            }
        }
    }

    // 卡片 4：实时进度 / 结果报告 / 未匹配与失败明细。
    Component {
        id: statusPanelComponent
        ColumnLayout {
            spacing: 14

            // 初始空状态提示。
            Rectangle {
                visible: root.phase === "idle"
                Layout.fillWidth: true
                implicitHeight: idleCol.implicitHeight + 40
                radius: root.cardRadius
                color: root.cardBg
                border.width: 1
                border.color: root.cardBorder

                ColumnLayout {
                    id: idleCol
                    anchors.fill: parent
                    anchors.margins: 20
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 3
                        color: root.accentBar
                    }

                    Text {
                        text: "匹配与去重规则"
                        color: root.inkPrimary
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "• 自动完成繁简对齐、双语标题拆分与版本校验（防止混入 Live / Remix / 伴奏）\n• 写入前执行三层去重：源歌单 → Apple Music 目录/ISRC → 目标喜爱歌曲\n• 支持随时取消；写入成功后将自动刷新资料库"
                        color: root.inkSecondary
                        font.pixelSize: 13
                        lineHeight: 1.5
                        wrapMode: Text.WordWrap
                    }
                }
            }

            // 进行中进度卡片。
            Rectangle {
                visible: root.isRunning
                Layout.fillWidth: true
                implicitHeight: runCol.implicitHeight + 36
                radius: root.cardRadius
                color: root.cardBg
                border.width: 1
                border.color: root.cardBorder

                ColumnLayout {
                    id: runCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: root.importState.stage || "正在处理…"
                            color: root.inkPrimary
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            Layout.fillWidth: true
                        }
                        Text {
                            visible: root.totalCount > 0
                            text: root.completedCount + " / " + root.totalCount
                            color: root.accentText
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 6
                        radius: 3
                        color: root.insetBg
                        clip: true

                        Rectangle {
                            height: parent.height
                            radius: 3
                            color: root.accentBar
                            width: root.totalCount > 0 ? parent.width * root.progressRatio : parent.width * 0.35

                            Behavior on width {
                                enabled: !root.reduced
                                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                            }
                        }
                    }

                    Text {
                        visible: (root.importState.currentTitle || "").length > 0
                        Layout.fillWidth: true
                        text: root.importState.currentTitle || ""
                        color: root.inkSecondary
                        font.pixelSize: 13
                        elide: Text.ElideRight
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Repeater {
                            model: [
                                { label: "已匹配", value: root.importState.matchedCount || 0 },
                                { label: "已去重", value: root.importState.duplicateCount || 0 },
                                { label: "未匹配", value: root.importState.unmatchedCount || 0 }
                            ]
                            delegate: Rectangle {
                                id: metricTile
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: 54
                                radius: root.controlRadius
                                color: root.insetBg

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 2
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: String(metricTile.modelData.value)
                                        color: root.inkPrimary
                                        font.pixelSize: 18
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: metricTile.modelData.label
                                        color: root.inkSecondary
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 失败或取消提示。
            Rectangle {
                visible: root.isFailed || root.isCancelled
                Layout.fillWidth: true
                implicitHeight: errText.implicitHeight + 32
                radius: root.cardRadius
                color: root.cardBg
                border.width: 1
                border.color: root.isFailed ? root.dangerColor : root.cardBorder

                Text {
                    id: errText
                    anchors.fill: parent
                    anchors.margins: 16
                    text: root.importState.message || (root.isCancelled ? "已取消导入。" : "导入失败。")
                    color: root.isFailed ? root.dangerColor : root.inkSecondary
                    font.pixelSize: 14
                    wrapMode: Text.WordWrap
                }
            }

            // 完成报告卡片。
            Rectangle {
                visible: root.isCompleted
                Layout.fillWidth: true
                implicitHeight: doneCol.implicitHeight + 36
                radius: root.cardRadius
                color: root.cardBg
                border.width: 1
                border.color: root.cardBorder

                ColumnLayout {
                    id: doneCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    Text {
                        text: "导入完成"
                        color: root.successColor
                        font.pixelSize: 16
                        font.weight: Font.Bold
                    }

                    Rectangle {
                        visible: root.importState.isTruncated === true
                        Layout.fillWidth: true
                        implicitHeight: truncText.implicitHeight + 20
                        radius: root.controlRadius
                        color: root.warningBg

                        Text {
                            id: truncText
                            anchors.fill: parent
                            anchors.margins: 10
                            text: "仅获取前 " + (root.importState.sourceTrackCount || 0) + " 首（原歌单声明 " + (root.importState.declaredTrackCount || 0) + " 首）。"
                            color: root.accentText
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: root.landscape ? 5 : 3
                        columnSpacing: 8
                        rowSpacing: 8

                        Repeater {
                            model: [
                                { label: "源曲目", value: root.importState.sourceTrackCount || 0 },
                                { label: "成功写入", value: root.importState.writtenCount || 0 },
                                { label: "已去重", value: root.importState.skippedDuplicates || 0 },
                                { label: "未匹配", value: root.unmatchedList.length },
                                { label: "写入失败", value: root.failedList.length }
                            ]
                            delegate: Rectangle {
                                id: statTile
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: 56
                                radius: root.controlRadius
                                color: root.insetBg

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 2
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: String(statTile.modelData.value)
                                        color: root.inkPrimary
                                        font.pixelSize: 18
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: statTile.modelData.label
                                        color: root.inkSecondary
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 未匹配 / 失败明细卡片。
            Rectangle {
                visible: root.isCompleted && (root.unmatchedList.length > 0 || root.failedList.length > 0)
                Layout.fillWidth: true
                implicitHeight: detailCol.implicitHeight + 28
                radius: root.cardRadius
                color: root.cardBg
                border.width: 1
                border.color: root.cardBorder

                ColumnLayout {
                    id: detailCol
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Repeater {
                            model: [
                                { id: 0, label: "未匹配 (" + root.unmatchedList.length + ")" },
                                { id: 1, label: "写入失败 (" + root.failedList.length + ")" }
                            ]
                            delegate: Rectangle {
                                id: filterChip
                                required property var modelData
                                readonly property bool active: root.detailFilter === filterChip.modelData.id
                                height: 32
                                implicitWidth: filterLabel.implicitWidth + 24
                                radius: root.glass ? 16 : 4
                                color: active ? root.primaryBtnBg : root.insetBg

                                Text {
                                    id: filterLabel
                                    anchors.centerIn: parent
                                    text: filterChip.modelData.label
                                    color: filterChip.active ? root.primaryBtnText : root.inkSecondary
                                    font.pixelSize: 12
                                    font.weight: filterChip.active ? Font.DemiBold : Font.Normal
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.detailFilter = filterChip.modelData.id
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Rectangle {
                            Layout.preferredHeight: 32
                            Layout.preferredWidth: copyLabel.implicitWidth + 24
                            radius: root.glass ? 16 : 4
                            color: copyArea.pressed ? root.accentBar : root.insetBg

                            Text {
                                id: copyLabel
                                anchors.centerIn: parent
                                text: root.copiedFeedback ? "已复制" : "复制列表"
                                color: copyArea.pressed ? root.primaryBtnText : (root.copiedFeedback ? root.successColor : root.accentText)
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                id: copyArea
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.copyCurrentList()
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: "点击任意曲目可手动搜索 Apple Music 并直接加入目标歌单。"
                        color: root.inkSecondary
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }

                    Repeater {
                        model: root.detailFilter === 0 ? root.unmatchedList : root.failedList
                        delegate: Item {
                            id: trackRow
                            required property int index
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 54

                            Rectangle {
                                anchors.top: parent.top
                                width: parent.width
                                height: 1
                                color: root.lineColor
                            }

                            Rectangle {
                                anchors.fill: parent
                                anchors.topMargin: 1
                                color: rowTap.pressed ? root.insetBg : "transparent"
                                radius: root.glass ? 8 : 2
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 4
                                anchors.rightMargin: 4
                                spacing: 10

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        width: parent.width
                                        text: trackRow.modelData.title || ""
                                        color: root.inkPrimary
                                        font.pixelSize: 13
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        text: (trackRow.modelData.artist || "") + " · " + (trackRow.modelData.reason || trackRow.modelData.message || "")
                                        color: root.inkSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }

                                Text {
                                    text: "搜索 ›"
                                    color: root.accentText
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                }
                            }

                            // 使用 TapHandler，避免拦截外层 Flickable 的垂直滑动手势。
                            TapHandler {
                                id: rowTap
                                onTapped: root.openManualSearch(trackRow.index, trackRow.modelData, root.detailFilter === 1)
                            }
                        }
                    }
                }
            }
        }
    }

    // 手动搜索补录弹窗。
    Item {
        id: manualDialog
        anchors.fill: parent
        visible: root.manualDialogOpen
        z: 20

        Rectangle {
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, root.dark || root.glass ? 0.56 : 0.36)

            MouseArea {
                anchors.fill: parent
                onClicked: root.closeManualSearch()
            }
        }

        Rectangle {
            id: dialogCard
            width: Math.min(parent.width - 32, 560)
            height: Math.min(parent.height - root.safeTop - root.safeBottom - 32, 560)
            anchors.centerIn: parent
            radius: root.glass ? 18 : 6
            color: root.cardBg
            border.width: 1
            border.color: root.cardBorder

            // 阻止弹窗空白点击穿透到背景关闭热区，同时不抢占内部 ListView 滑动。
            TapHandler {}

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Column {
                        Layout.fillWidth: true
                        spacing: 2

                        Text {
                            width: parent.width
                            text: "手动搜索并添加"
                            color: root.inkPrimary
                            font.pixelSize: 17
                            font.weight: Font.Bold
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            text: root.manualOriginalTitle
                            color: root.inkSecondary
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 56
                        Layout.preferredHeight: 34
                        radius: root.glass ? 17 : 4
                        color: dialogCloseArea.pressed ? root.insetBg : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "关闭"
                            color: root.accentText
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: dialogCloseArea
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.closeManualSearch()
                        }
                    }
                }

                // 可编辑搜索框 + 搜索按钮。
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        radius: root.controlRadius
                        color: root.insetBg
                        border.width: manualInput.activeFocus ? 1.5 : 1
                        border.color: manualInput.activeFocus ? root.accentBar : root.lineColor

                        TextInput {
                            id: manualInput
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            text: root.manualQuery
                            onTextChanged: {
                                if (root.manualQuery !== text) {
                                    root.manualQuery = text;
                                }
                            }
                            color: root.inkPrimary
                            font.pixelSize: 14
                            selectByMouse: true
                            Keys.onReturnPressed: root.runManualSearch()
                            Keys.onEnterPressed: root.runManualSearch()

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "输入歌名或歌手关键词…"
                                color: root.inkSecondary
                                font.pixelSize: 13
                                visible: root.manualQuery.length === 0
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 68
                        Layout.preferredHeight: 42
                        radius: root.controlRadius
                        color: manualSearchArea.pressed ? root.accentBar : root.primaryBtnBg

                        Text {
                            anchors.centerIn: parent
                            text: "搜索"
                            color: root.primaryBtnText
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: manualSearchArea
                            anchors.fill: parent
                            enabled: !root.searchLoading
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.runManualSearch()
                        }
                    }
                }

                // 常驻结果容器：加载中、空状态、错误与结果列表均在内部渲染，避免弹窗头部与搜索栏位置跳动。
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.bottomMargin: 2
                    radius: root.controlRadius
                    color: root.pageBg
                    clip: true

                    Text {
                        visible: root.searchLoading
                        anchors.centerIn: parent
                        text: "正在搜索 Apple Music…"
                        color: root.inkSecondary
                        font.pixelSize: 13
                    }

                    Text {
                        visible: !root.searchLoading && (root.searchState.error || "").length > 0
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 20
                        horizontalAlignment: Text.AlignHCenter
                        text: root.searchState.error || ""
                        color: root.dangerColor
                        font.pixelSize: 13
                        wrapMode: Text.WordWrap
                    }

                    ListView {
                        id: searchResultList
                        anchors.fill: parent
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        topMargin: 4
                        bottomMargin: 12
                        flickableDirection: Flickable.VerticalFlick
                        pressDelay: 0
                        clip: true
                        visible: !root.searchLoading && root.searchItems.length > 0
                        model: root.searchItems
                        spacing: 2
                        boundsBehavior: Flickable.StopAtBounds

                        delegate: Item {
                            id: resultRow
                            required property var modelData
                            readonly property string itemId: resultRow.modelData.id || ""
                            readonly property bool isAdding: root.searchAddingId === resultRow.itemId && resultRow.itemId.length > 0
                            width: ListView.view.width
                            height: 64

                            Rectangle {
                                anchors.fill: parent
                                radius: root.glass ? 10 : 4
                                color: resultTap.pressed ? root.insetBg : "transparent"
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 6
                                spacing: 10

                                // 专辑封面缩略图。
                                Rectangle {
                                    Layout.preferredWidth: 44
                                    Layout.preferredHeight: 44
                                    radius: root.glass ? 8 : 3
                                    color: root.insetBg
                                    clip: true

                                    Image {
                                        anchors.fill: parent
                                        source: resultRow.modelData.cover || ""
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        sourceSize.width: 96
                                        sourceSize.height: 96
                                    }
                                }

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 3

                                    Text {
                                        width: parent.width
                                        text: resultRow.modelData.title || ""
                                        color: root.inkPrimary
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        text: {
                                            var parts = [];
                                            if (resultRow.modelData.artist) {
                                                parts.push(resultRow.modelData.artist);
                                            }
                                            if (resultRow.modelData.album) {
                                                parts.push(resultRow.modelData.album);
                                            }
                                            var dur = root.formatDuration(resultRow.modelData.duration);
                                            if (dur.length > 0) {
                                                parts.push(dur);
                                            }
                                            return parts.join(" · ");
                                        }
                                        color: root.inkSecondary
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                }

                                Rectangle {
                                    Layout.preferredWidth: 60
                                    Layout.preferredHeight: 32
                                    radius: root.glass ? 16 : 4
                                    color: resultRow.isAdding ? root.insetBg : root.primaryBtnBg
                                    opacity: root.searchAddingId.length > 0 && !resultRow.isAdding ? 0.45 : 1.0

                                    Text {
                                        anchors.centerIn: parent
                                        text: resultRow.isAdding ? "添加中" : "添加"
                                        color: resultRow.isAdding ? root.inkSecondary : root.primaryBtnText
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }

                            Rectangle {
                                anchors.bottom: parent.bottom
                                anchors.left: parent.left
                                anchors.leftMargin: 60
                                anchors.right: parent.right
                                height: 1
                                color: root.lineColor
                            }

                            // 使用 TapHandler 避免劫持 ListView 垂直滑动手势。
                            TapHandler {
                                id: resultTap
                                enabled: root.searchAddingId.length === 0 && resultRow.itemId.length > 0
                                onTapped: {
                                    if (root.backend) {
                                        root.backend.addImportSearchTrack(
                                            resultRow.itemId,
                                            root.manualSourceIndex,
                                            root.manualFromFailed
                                        );
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
