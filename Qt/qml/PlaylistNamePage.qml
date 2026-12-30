pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

FocusScope {
    id: page

    required property bool rename
    required property string originalName
    required property int maximum
    required property bool dark
    property bool glass: false
    required property bool busy
    required property string errorMessage
    required property real textScale
    property url discSource: "qrc:/hud/quality-disc.png"
    property real keyboardInset: InputMethod.visible ? InputMethod.keyboardRectangle.height : 0
    signal cancelled
    signal submitted(string name)
    signal edited(string name)

    property bool nativeGlass: false
    property string fontName: ""
    readonly property string title: rename ? "重命名歌单" : "创建歌单"
    readonly property color paper: glass ? "#0e1420" : dark ? "#131c18" : "#f1f0e7"
    readonly property color surface: glass ? "#182132" : dark ? "#202a23" : "#f8f7ee"
    readonly property color raised: glass ? "#263449" : dark ? "#2a352c" : "#e5e7da"
    readonly property color ink: glass ? "#ecf1f8" : dark ? "#eceee2" : "#222a25"
    readonly property color secondary: glass ? "#aab9d0" : dark ? "#a1ad99" : "#626b60"
    readonly property color disabledInk: glass || dark ? secondary : "#596256"
    readonly property color line: glass ? "#384960" : dark ? "#3b473d" : "#cccec0"
    readonly property color accent: glass ? "#6eb4ff" : "#d5a348"
    readonly property color accentInk: glass ? "#0e1420" : "#222a25"
    readonly property color focusColor: glass || dark ? accent : "#805600"
    readonly property color errorColor: dark || glass ? "#ff9984" : "#992e20"
    readonly property var glassButtons: glass ? [cancel.geometry, save.geometry] : []
    readonly property real scaleFactor: Math.max(1, textScale)
    readonly property string name: field.text.trim()
    // 与 MusicLibrary::playlistForm 的 toUcs4() 计数一致，代理对只计一次。
    readonly property int count: name.replace(/[\uD800-\uDBFF][\uDC00-\uDFFF]/g, "_").length
    readonly property bool overLimit: count > maximum
    readonly property bool canSubmit: !busy && !field.inputMethodComposing && count > 0 && !overLimit && (!rename || name !== originalName.trim())
    property bool errorDismissed: false
    onErrorMessageChanged: errorDismissed = false

    function start(draft) {
        field.text = draft;
        field.forceActiveFocus();
        if (rename && draft === originalName)
            field.selectAll();
        InputMethod.show();
    }

    function updateDraft() {
        errorDismissed = true;
        edited(field.text);
    }

    function submit() {
        if (canSubmit) {
            errorDismissed = false;
            submitted(name);
        }
    }

    Keys.onEscapePressed: cancelled()
    Keys.onBackPressed: cancelled()

    Rectangle {
        anchors.fill: parent
        color: page.paper
        gradient: page.glass ? glassBackground : null
        Gradient {
            id: glassBackground
            GradientStop {
                position: 0
                color: "#263953"
            }
            GradientStop {
                position: 0.5
                color: page.paper
            }
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            onClicked: InputMethod.hide()
            onWheel: wheel => wheel.accepted = true
        }
    }

    component BarButton: Controls.Button {
        id: control
        required property bool primary
        // 玻璃在原生视图中显示，点击、焦点与无障碍仍由同一个 QML 按钮负责。
        readonly property var geometry: ({
                bounds: Qt.rect(body.x + bar.x + x, body.y + bar.y + y, width, height),
                text: text,
                fontSize: font.pixelSize,
                primary: primary,
                enabled: enabled,
                pressed: down,
                focused: visualFocus
            })
        implicitWidth: Math.max(72, label.implicitWidth + 30)
        font.family: page.fontName
        implicitHeight: Math.max(44, label.implicitHeight + 16)
        font.pixelSize: 17 * page.scaleFactor
        font.weight: primary ? Font.DemiBold : Font.Normal
        focusPolicy: Qt.TabFocus
        Accessible.name: text
        contentItem: Text {
            id: label
            text: control.text
            font: control.font
            opacity: page.nativeGlass ? 0 : 1
            color: !control.enabled ? page.disabledInk : control.primary ? page.accentInk : page.ink
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            visible: !page.nativeGlass
            radius: page.glass ? height / 2 : 2
            color: !control.enabled ? page.raised : control.primary ? page.accent : page.glass || control.down ? page.surface : "transparent"
            opacity: control.down ? 0.72 : 1
            border.color: control.visualFocus ? page.ink : page.line
            border.width: control.visualFocus ? 2 : !control.primary ? 1 : 0
        }
    }

    Item {
        id: body
        anchors.fill: parent
        anchors.topMargin: page.SafeArea.margins.top + 8
        anchors.bottomMargin: Math.max(page.SafeArea.margins.bottom, page.keyboardInset)
        anchors.leftMargin: page.SafeArea.margins.left
        anchors.rightMargin: page.SafeArea.margins.right

        readonly property real columnWidth: Math.min(width - 40, 520)
        readonly property bool compactTitle: height - Math.max(cancel.height, save.height) - form.height < 164

        Item {
            id: bar
            anchors.horizontalCenter: parent.horizontalCenter
            width: body.columnWidth
            readonly property real titleSpace: width - 2 * (Math.max(cancel.width, save.width) + 8)
            readonly property bool stacked: body.compactTitle && titleSpace < 17 * heading.text.length
            height: Math.max(cancel.height, save.height) + (stacked ? heading.height + 8 : 0)

            BarButton {
                id: cancel
                objectName: "playlistCancel"
                primary: false
                text: "取消"
                onClicked: page.cancelled()
            }
            Text {
                id: heading
                visible: body.compactTitle
                font.family: page.fontName
                anchors.horizontalCenter: parent.horizontalCenter
                width: bar.stacked ? bar.width : bar.titleSpace
                y: bar.stacked ? cancel.height + 8 : (bar.height - height) / 2
                horizontalAlignment: Text.AlignHCenter
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 17
                text: page.title
                font.pixelSize: 17 * page.scaleFactor
                font.weight: Font.DemiBold
                color: page.ink
                Accessible.role: Accessible.Heading
            }
            BarButton {
                id: save
                objectName: "playlistSave"
                anchors.right: parent.right
                primary: true
                enabled: page.canSubmit
                text: page.busy ? "处理中" : page.rename ? "保存" : "创建"
                onClicked: page.submit()
            }
        }

        Flickable {
            id: viewport
            anchors.top: bar.bottom
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: width
            contentHeight: form.y + form.height + 16
            interactive: contentHeight > height
            // 键盘挤占空间时将标题收回工具栏，名称输入与错误说明保持可见。
            Item {
                id: masthead
                objectName: "playlistMasthead"
                visible: !body.compactTitle
                width: body.columnWidth
                anchors.horizontalCenter: parent.horizontalCenter
                height: visible ? Math.min(width * 0.58, (viewport.height - form.height - 56) * 0.80) : 0
                y: visible ? Math.min(54, viewport.height * 0.08) : 0
                clip: true

                Column {
                    id: titles
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.50
                    spacing: 7
                    Row {
                        spacing: 8
                        Accessible.ignored: true
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 7
                            height: width
                            color: page.accent
                        }
                        Text {
                            text: "PLAYLIST"
                            font.family: page.fontName
                            font.letterSpacing: 1.7
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: page.focusColor
                        }
                    }
                    Text {
                        objectName: "playlistHeading"
                        text: page.title
                        width: parent.width
                        font.family: page.fontName
                        font.pixelSize: Math.min(40, parent.width * 0.2) * page.scaleFactor
                        font.weight: Font.DemiBold
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 20
                        color: page.ink
                        Accessible.role: Accessible.Heading
                    }
                }

                Image {
                    id: disc
                    width: Math.min(parent.width * 0.47, parent.height * 0.94)
                    height: width
                    anchors.right: parent.right
                    anchors.rightMargin: -width * 0.018
                    y: (parent.height - height) / 2
                    source: page.discSource
                    mipmap: true
                    Accessible.ignored: true

                    // 唱片中签与当前主题的操作强调色共用同一色值。
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width * 0.345
                        height: width
                        radius: width / 2
                        color: page.accent
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width * 0.85
                            height: width
                            radius: width / 2
                            color: "transparent"
                            border.color: page.accentInk
                            opacity: 0.45
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width * 0.14
                            height: width
                            radius: width / 2
                            color: page.paper
                            border.color: page.accentInk
                        }
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: 1
                    color: page.line
                }
            }

            Column {
                id: form
                anchors.horizontalCenter: parent.horizontalCenter
                width: body.columnWidth
                y: body.compactTitle ? 10 : masthead.y + masthead.height + 26
                // compactTitle 由表单高度决定，间距不能反过来随标题折叠变化。
                spacing: 9

                Item {
                    width: parent.width
                    height: caption.implicitHeight
                    Text {
                        id: caption
                        text: "歌单名称"
                        color: page.ink
                        font.family: page.fontName
                        font.weight: Font.Medium
                        font.pixelSize: 15 * page.scaleFactor
                    }
                    Text {
                        anchors.right: parent.right
                        text: page.count + " / " + page.maximum
                        color: page.overLimit ? page.errorColor : page.secondary
                        font.family: page.fontName
                        font.pixelSize: caption.font.pixelSize
                        font.features: {
                            "tnum": 1
                        }
                        Accessible.name: "已输入 " + page.count + " 字，最多 " + page.maximum + " 字"
                    }
                }
                Controls.TextField {
                    id: field
                    objectName: "playlistName"
                    width: parent.width
                    height: Math.max(56, implicitHeight)
                    leftPadding: 16
                    rightPadding: clearButton.visible ? 48 : 16
                    topPadding: 14
                    bottomPadding: 14
                    font.family: page.fontName
                    font.pixelSize: 19 * page.scaleFactor
                    font.weight: Font.Medium
                    color: page.ink
                    placeholderText: "输入歌单名称"
                    placeholderTextColor: page.secondary
                    selectionColor: page.accent
                    selectedTextColor: page.accentInk
                    verticalAlignment: TextInput.AlignVCenter
                    readOnly: page.busy
                    focus: true
                    Accessible.name: caption.text
                    EnterKey.type: Qt.EnterKeyDone
                    onAccepted: page.submit()
                    onTextEdited: page.updateDraft()
                    background: Rectangle {
                        radius: page.glass ? 16 : 2
                        color: page.surface
                        border.width: page.glass && field.activeFocus ? 2 : 1
                        border.color: page.glass && field.activeFocus ? page.focusColor : page.line
                        Rectangle {
                            visible: !page.glass || page.overLimit
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: field.activeFocus || page.overLimit ? 2 : 1
                            color: page.overLimit ? page.errorColor : field.activeFocus ? page.focusColor : page.secondary
                        }
                    }
                    Controls.AbstractButton {
                        id: clearButton
                        objectName: "playlistClear"
                        anchors.right: parent.right
                        anchors.rightMargin: 3
                        anchors.verticalCenter: parent.verticalCenter
                        width: 44
                        height: 44
                        visible: field.text.length > 0 && !field.readOnly && !field.inputMethodComposing
                        focusPolicy: Qt.TabFocus
                        Accessible.name: "清空歌单名称"
                        onClicked: {
                            field.clear();
                            page.updateDraft();
                            field.forceActiveFocus();
                            InputMethod.show();
                        }
                        background: Rectangle {
                            anchors.centerIn: parent
                            width: 20
                            height: 20
                            radius: 10
                            color: clearButton.down || clearButton.visualFocus ? page.focusColor : page.secondary
                            Text {
                                anchors.centerIn: parent
                                text: "×"
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                                color: page.surface
                            }
                        }
                    }
                }
                Text {
                    objectName: "playlistError"
                    font.family: page.fontName
                    width: parent.width
                    visible: text.length > 0
                    text: page.overLimit ? "请删减 " + (page.count - page.maximum) + " 个字" : page.errorDismissed ? "" : page.errorMessage
                    font.pixelSize: 15 * page.scaleFactor
                    color: page.errorColor
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                }
            }
        }
    }
}
