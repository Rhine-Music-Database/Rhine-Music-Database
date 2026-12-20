pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

FocusScope {
    id: root
    required property var backend
    readonly property var guide: backend.state.onboarding || ({})
    readonly property string page: guide.page || "welcome"
    // 播放进度等 HUD 刷新不应重建平台按钮，否则按下与抬起之间会丢失点击。
    readonly property string platformList: JSON.stringify(guide.platforms || [])
    readonly property bool dark: backend.state.dark === true
    readonly property bool glass: guide.glass === true
    readonly property bool wide: width >= 690 && width > height
    readonly property bool shortView: height < 510
    readonly property bool presets: guide.desktop === true && (Qt.platform.os !== "ios" || width > height)
    readonly property var pages: presets ? ["welcome", "platform", "appearance", "preset", "privacy"]
                                         : ["welcome", "platform", "appearance", "privacy"]
    readonly property int step: Math.max(0, pages.indexOf(page))
    readonly property color paper: glass ? "#0E1420" : (dark ? "#131C18" : "#F1F0E7")
    readonly property color ink: glass ? "#ECF1F8" : (dark ? "#F1F0E7" : "#222A25")
    readonly property color secondary: glass ? "#9AA8BE" : (dark ? "#BAC7C2" : "#535E56")
    readonly property color amber: glass ? "#6EB4FF" : (dark ? "#E6B964" : "#805600")
    readonly property real margin: Math.max(18, Math.min(56, width * 0.052))
    readonly property bool reduced: backend.state.reduced === true
    readonly property bool sliding: slideAnimation.running
    readonly property real scaleText: Math.min(1.4, backend.state.textScale || 1)
    readonly property string selectedPlatformId: {
        if (guide.login && guide.login.provider) {
            return guide.login.provider
        }
        const hit = (guide.platforms || []).find(item => item.connected === true)
        return hit ? (hit.id || "") : ""
    }
    readonly property bool showPlatformIcon: guide.community === true && page === "platform" &&
        ["siren", "local", "netease", "qq", "kugou", "bodian", "bilibili"].indexOf(selectedPlatformId) >= 0
    readonly property var titles: ({
        welcome: "欢迎使用" + (guide.community ? "莱茵音乐数据库" : " Echo Music Database"),
        platform: guide.community ? "选择音乐平台" : "连接 Apple Music",
        appearance: "选择你的外观",
        preset: "如何操作唱片？",
        privacy: "使用与诊断数据"
    })
    readonly property var labels: ({
        welcome: "WELCOME", platform: "MUSIC", appearance: "APPEARANCE",
        preset: "PLAYBACK", privacy: "PRIVACY"
    })

    function send(command) {
        backend.action("onboarding:" + command)
    }
    /**
     * 切换显示的页面。前进时新页从右侧滑入、旧页向左滑出，后退方向相反。
     * 动画进行中再次切换会先收束上一次，保证槽位状态一致。
     */
    function showPage(next) {
        const previous = front.page
        slideAnimation.stop()
        settleSlide()
        if (!previous || previous === next || reduced || !visible) {
            front.page = next
            return
        }
        const forward = pages.indexOf(next) >= pages.indexOf(previous)
        slideAnimation.direction = forward ? 1 : -1
        slideAnimation.distance = Math.max(48, viewport.width * 0.32)
        back.page = previous
        back.active = true
        back.visible = true
        front.page = next
        slideAnimation.start()
    }
    function settleSlide() {
        back.visible = false
        back.active = false
        back.x = 0
        back.opacity = 1
        front.x = 0
        front.opacity = 1
    }
    function move(delta) {
        if (guide.installing || !visible) {
            return
        }
        // 内嵌登录中返回只退出登录，回到平台列表。
        if (guide.login && delta < 0) {
            send("login-cancel")
            return
        }
        const next = step + delta
        if (next >= 0) {
            send(pages[next] || "finish")
        }
    }

    onPresetsChanged: {
        if (!presets && page === "preset") {
            send("privacy")
        }
    }
    onPageChanged: {
        viewport.contentY = 0
        forceActiveFocus()
        showPage(page)
    }
    Keys.onEscapePressed: move(-1)
    Keys.onReturnPressed: move(1)
    Keys.onEnterPressed: move(1)
    Component.onCompleted: {
        front.page = page
        forceActiveFocus()
    }

    ParallelAnimation {
        id: slideAnimation
        property int direction: 1
        property real distance: 100
        NumberAnimation {
            target: front
            property: "x"
            from: slideAnimation.direction * slideAnimation.distance
            to: 0
            duration: 300
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: front
            property: "opacity"
            from: 0
            to: 1
            duration: 260
        }
        NumberAnimation {
            target: back
            property: "x"
            from: 0
            to: -slideAnimation.direction * slideAnimation.distance
            duration: 300
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: back
            property: "opacity"
            from: 1
            to: 0
            duration: 200
        }
        onFinished: root.settleSlide()
    }

    Rectangle {
        anchors.fill: parent
        color: root.paper
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: event => event.accepted = true
    }

    component Copy: Text {
        width: parent.width
        color: root.ink
        font.pixelSize: 15 * root.scaleText
        lineHeight: 1.26
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    component Choice: Controls.AbstractButton {
        id: choice
        property bool selected: false
        property bool primary: false
        property string detail
        property bool centered: false
        width: parent.width
        padding: 12
        implicitHeight: Math.max(48, contentItem.implicitHeight + 22)
        hoverEnabled: true
        Accessible.name: text + (selected ? "，已选择" : "") + " " + detail
        background: Rectangle {
            color: choice.primary ? (root.glass ? "#6EB4FF" : "#D5A348") : "transparent"
            border.width: choice.visualFocus ? 2 : 0
            border.color: root.ink
            Rectangle {
                anchors.fill: parent
                color: root.ink
                opacity: choice.down ? 0.15 : (choice.hovered || choice.selected ? 0.075 : 0)
            }
            Rectangle {
                visible: choice.selected
                width: 3
                height: parent.height
                color: root.amber
            }
            Rectangle {
                visible: !choice.primary
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: root.ink
                opacity: 0.2
            }
        }
        contentItem: Column {
            spacing: 4
            Copy {
                text: (choice.selected ? "✓  " : "") + choice.text
                color: choice.primary ? (root.glass ? "#0E1420" : "#222A25") : root.ink
                font.weight: Font.DemiBold
                horizontalAlignment: choice.centered ? Text.AlignHCenter : Text.AlignLeft
            }
            Copy {
                visible: !!choice.detail
                text: choice.detail
                color: root.secondary
                font.pixelSize: 13 * root.scaleText
            }
        }
    }

    // 应用图标：直接使用随包的原始 1024 像素图。
    component AppIcon: Image {
        source: "qrc:/icons/icon-1024.png"
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
    }

    // 外观选项上方的装饰：配色底块加应用图标。
    component Swatch: Item {
        id: swatch
        property bool glass: false
        property bool night: false
        Rectangle {
            anchors.fill: parent
            color: swatch.glass ? "#182132" : (swatch.night ? "#23312C" : "#E1DDD3")
        }
        AppIcon {
            anchors.centerIn: parent
            height: parent.height * 0.78
            width: height
        }
    }

    // 登录字段：与登录页同名同限制（手机号 11 位、验证码 8 位），提交走同一个后端入口。
    component LoginField: Column {
        id: field
        required property var host
        required property string name
        required property string label
        width: parent.width
        spacing: 6
        readonly property bool account: name === "account"
        readonly property bool busy: root.backend.state.loginBusy === true
        function submit() {
            if (busy) {
                return
            }
            root.backend.submitForm(host.accountText, host.captchaText)
            host.captchaText = ""
        }
        function focusInput() {
            input.forceActiveFocus()
        }
        Copy {
            visible: field.name !== "submit"
            text: field.label
            color: root.secondary
            font.pixelSize: 13 * root.scaleText
        }
        Row {
            visible: field.name !== "submit"
            width: parent.width
            spacing: 8
            Rectangle {
                width: field.account ? parent.width - sendCode.width - 8 : parent.width
                height: 48
                color: "transparent"
                border.width: 1
                border.color: input.activeFocus ? root.amber : Qt.alpha(root.ink, 0.35)
                TextInput {
                    id: input
                    anchors.fill: parent
                    leftPadding: 12
                    rightPadding: 12
                    verticalAlignment: TextInput.AlignVCenter
                    color: root.ink
                    font.pixelSize: 17 * root.scaleText
                    selectByMouse: true
                    clip: true
                    cursorVisible: activeFocus
                    maximumLength: field.account ? 11 : 8
                    readOnly: field.busy
                    inputMethodHints: field.account ? Qt.ImhDigitsOnly : (Qt.ImhDigitsOnly | Qt.ImhSensitiveData)
                    text: field.account ? field.host.accountText : field.host.captchaText
                    onTextEdited: {
                        if (field.account) {
                            field.host.accountText = text
                        } else {
                            field.host.captchaText = text
                        }
                    }
                    Accessible.name: field.label
                    function accept() {
                        if (field.account) {
                            field.host.focusCaptcha()
                        } else {
                            field.submit()
                        }
                    }
                    Keys.onReturnPressed: accept()
                    Keys.onEnterPressed: accept()
                    Component.onCompleted: {
                        // 仅在真正处于短信登录页时自动聚焦，避免切换其他引导页时误唤起系统输入法。
                        if (field.account && root.visible && root.page === "platform" &&
                            !!root.guide.login && root.guide.login.qr !== true) {
                            forceActiveFocus()
                        }
                    }
                }
            }
            Choice {
                id: sendCode
                visible: field.account
                width: 150
                centered: true
                enabled: !field.busy && root.backend.state.smsRetrySeconds === 0 &&
                         field.host.accountText.length === 11
                text: root.backend.state.smsRetrySeconds > 0 ? root.backend.state.smsRetrySeconds + " 秒后重发"
                                                             : "发送验证码"
                onClicked: root.backend.sendLoginCode(field.host.accountText)
            }
        }
        Choice {
            visible: field.name === "submit"
            centered: true
            primary: true
            enabled: !field.busy
            text: field.label
            onClicked: field.submit()
        }
    }

    // 单个引导页的内容。切页时新旧两页各自保留一份，用来并排滑动。
    component PageContent: Column {
        id: body
        property string page
        // 内嵌登录的输入内容。登录方式切换时由后端发出清除信号。
        property string accountText
        property string captchaText
        readonly property var loginData: root.guide.login || ({})
        readonly property string variantList: JSON.stringify(loginData.variants || [])
        readonly property string methodList: JSON.stringify(loginData.methods || [])
        function focusCaptcha() {
            captchaFocus.restart()
        }
        Timer {
            id: captchaFocus
            interval: 0
            onTriggered: {
                captchaField.focusInput()
            }
        }
        Connections {
            target: root.backend
            ignoreUnknownSignals: true
            function onClearCredentials() {
                body.accountText = ""
                body.captchaText = ""
            }
        }
        spacing: root.shortView ? 9 : 16
        AppIcon {
            visible: !root.wide && body.page === "welcome"
            width: parent.width
            height: Math.min(220, viewport.height * 0.36)
        }
        ModelImage {
            visible: !root.wide && body.page === "appearance"
            width: parent.width
            height: Math.min(220, viewport.height * 0.34)
        }
        Row {
            spacing: 10
            Canvas {
                id: icon
                width: 26
                height: 26
                property string symbol: body.page
                property color tint: root.amber
                onSymbolChanged: requestPaint()
                onTintChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    ctx.strokeStyle = tint
                    ctx.fillStyle = tint
                    ctx.lineWidth = 1.7
                    ctx.beginPath()
                    ctx.arc(13, 13, 11.5, 0, 2 * Math.PI)
                    ctx.stroke()
                    ctx.beginPath()
                    if (symbol === "privacy") {
                        ctx.moveTo(3, 14)
                        ctx.lineTo(9, 14)
                        ctx.lineTo(12, 7)
                        ctx.lineTo(15, 19)
                        ctx.lineTo(18, 12)
                        ctx.lineTo(23, 12)
                        ctx.stroke()
                        return
                    } else if (symbol === "appearance") {
                        ctx.arc(13, 13, 9, -Math.PI / 2, Math.PI / 2)
                    } else if (symbol === "preset") {
                        ctx.moveTo(10, 7)
                        ctx.lineTo(19, 13)
                        ctx.lineTo(10, 19)
                    } else if (symbol === "platform") {
                        ctx.fillRect(13, 7, 2, 10)
                        ctx.fillRect(13, 7, 6, 3)
                        ctx.arc(11, 17, 3.5, 0, Math.PI * 2)
                    } else {
                        ctx.arc(13, 13, 4, 0, Math.PI * 2)
                    }
                    ctx.fill()
                }
            }
            Copy {
                width: implicitWidth
                anchors.verticalCenter: parent.verticalCenter
                text: root.labels[body.page]
                color: root.amber
                font.pixelSize: 12
                font.letterSpacing: 2
                font.weight: Font.DemiBold
            }
        }
        Copy {
            text: root.titles[body.page]
            font.pixelSize: (root.width < 410 || root.shortView ? 26 : 34) * root.scaleText
            font.weight: Font.DemiBold
        }
        Copy {
            visible: body.page === "welcome"
            text: "在三维唱片架上翻阅专辑，打开歌单，跟着歌词听歌。\n\n用几步设置你的音乐面板。之后可以在「设置 · 终端偏好」中重新打开引导。"
        }
        Column {
            visible: body.page === "platform" && !root.guide.login
            width: parent.width
            spacing: 8
            Copy {
                text: root.guide.community
                      ? "选择内置曲库可直接使用，或选择官方音乐平台下载对应插件。安装完成后将自动打开登录页。切换平台会停止当前播放。"
                      : "允许访问 Apple Music 与媒体资料库。授权由系统管理，可随时在系统设置中更改。"
            }
            Choice {
                visible: !root.guide.community && root.guide.appleMusic === true
                selected: root.guide.authorization === 3
                enabled: !root.guide.busy && !selected && root.guide.authorization !== 1
                text: ["授权访问", "系统限制了访问", "前往系统设置授权", "已允许访问"][root.guide.authorization || 0]
                onClicked: root.send("authorize")
            }
            Repeater {
                model: JSON.parse(root.platformList)
                Choice {
                    required property var modelData
                    text: modelData.name
                    selected: modelData.connected === true
                    enabled: !root.guide.busy && !selected
                    detail: {
                        if (modelData.builtin) {
                            return selected ? "已选择 · 无需登录" : "内置 · 无需登录，点击使用"
                        }
                        if (selected) {
                            return "已登录"
                        }
                        if (modelData.installed) {
                            return modelData.login ? "已安装 · 登录" : "已安装 · 暂不可登录"
                        }
                        return modelData.official ? "官方 · 安装并登录" : "第三方 · 下载并查看权限"
                    }
                    onClicked: root.send("select:" + modelData.id)
                }
            }
            Copy {
                visible: root.guide.community === true || !!root.guide.status
                color: root.secondary
                text: (root.guide.status || "") + (root.guide.installing
                      ? "  " + Math.round(100 * (root.guide.progress || 0)) + "%" : "")
                font.pixelSize: 13 * root.scaleText
            }
            Choice {
                visible: root.guide.community === true && !root.guide.busy
                text: "刷新平台列表"
                centered: true
                onClicked: root.send("refresh")
            }
        }
        Column {
            visible: body.page === "platform" && !!root.guide.login
            width: parent.width
            spacing: 10
            Copy {
                text: ((root.guide.login || ({})).name || "") + " 登录"
                font.weight: Font.DemiBold
            }
            Copy {
                visible: !!(root.guide.login || ({})).hint
                text: (root.guide.login || ({})).hint || ""
                color: root.secondary
                font.pixelSize: 13 * root.scaleText
            }
            Flow {
                visible: (body.loginData.variants || []).length > 0
                width: parent.width
                spacing: 8
                Repeater {
                    model: JSON.parse(body.variantList)
                    Choice {
                        required property var modelData
                        width: Math.floor((body.width - 8) / 2)
                        centered: true
                        selected: modelData.selected === true
                        text: modelData.label || ""
                        onClicked: root.backend.action("music:variant:" + modelData.id)
                    }
                }
            }
            Flow {
                visible: (body.loginData.methods || []).length > 0
                width: parent.width
                spacing: 8
                Repeater {
                    model: JSON.parse(body.methodList)
                    Choice {
                        required property var modelData
                        width: Math.floor((body.width - 8) / 2)
                        centered: true
                        selected: modelData.selected === true
                        text: modelData.label || ""
                        onClicked: root.backend.action("music:login-method:" + modelData.id)
                    }
                }
            }
            Column {
                visible: body.loginData.qr === true
                width: parent.width
                spacing: 10
                Rectangle {
                    visible: !!(body.loginData.image || "")
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(236, body.width)
                    height: width
                    color: "white"
                    Image {
                        anchors.fill: parent
                        anchors.margins: 8
                        source: body.loginData.image || ""
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                    }
                }
                Copy {
                    visible: !!(body.loginData.deviceNotice || "")
                    text: body.loginData.deviceNotice || ""
                    color: root.secondary
                    font.pixelSize: 13 * root.scaleText
                }
                Choice {
                    visible: body.loginData.canRegenerate === true
                    centered: true
                    text: "重新生成二维码"
                    onClicked: root.backend.action("music:qr")
                }
                Copy {
                    visible: body.loginData.canRegenerate !== true
                    color: root.secondary
                    font.pixelSize: 13 * root.scaleText
                    text: (body.loginData.retrySeconds || 0) > 0
                          ? "请等待 " + body.loginData.retrySeconds + " 秒后重新生成"
                          : "正在处理扫码登录…"
                }
            }
            Column {
                visible: !!root.guide.login && body.loginData.qr !== true
                width: parent.width
                spacing: 10
                LoginField {
                    host: body
                    name: "account"
                    label: "手机号码（中国大陆）"
                }
                LoginField {
                    id: captchaField
                    host: body
                    name: "captcha"
                    label: "短信验证码"
                }
                LoginField {
                    host: body
                    name: "submit"
                    label: "登录"
                }
            }
            Copy {
                visible: !!(body.loginData.status || "")
                text: body.loginData.status || ""
                color: root.secondary
                font.pixelSize: 13 * root.scaleText
            }
            Choice {
                centered: true
                text: "本轮跳过账号验证"
                onClicked: root.backend.action("close-modal")
            }
            Copy {
                text: "凭据仅保存至本机钥匙串，不读取官方 App 的登录信息。"
                color: root.secondary
                font.pixelSize: 12 * root.scaleText
            }
        }
        Column {
            visible: body.page === "appearance"
            width: parent.width
            spacing: 12
            Row {
                width: parent.width
                spacing: 10
                Repeater {
                    model: 2
                    Column {
                        id: sample
                        required property int index
                        width: (body.width - 10) / 2
                        Rectangle {
                            visible: root.wide
                            width: parent.width
                            height: Math.min(root.shortView ? 78 : 140, width * 0.67)
                            Swatch {
                                anchors.fill: parent
                                glass: sample.index === 1
                                night: root.dark
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: themeChoice.click()
                            }
                        }
                        Choice {
                            id: themeChoice
                            text: sample.index ? "透明" : (root.guide.community ? "莱茵" : "默认")
                            selected: root.glass === (sample.index === 1)
                            centered: true
                            onClicked: root.backend.action("setting:case-appearance:" + (sample.index ? "glass" : "classic"))
                        }
                    }
                }
            }
            Copy {
                text: root.glass ? "透明主题仅支持暗色配色。" : "界面配色"
            }
            Row {
                width: parent.width
                visible: !root.glass
                Repeater {
                    model: ["light", "dark", "system"]
                    Choice {
                        required property int index
                        required property string modelData
                        width: body.width / 3
                        centered: true
                        selected: root.guide.theme === modelData
                        text: ["亮色", "暗色", "跟随系统"][index]
                        onClicked: root.backend.action("setting:theme:" + modelData)
                    }
                }
            }
        }
        Column {
            visible: body.page === "preset"
            width: parent.width
            spacing: 8
            Choice {
                text: "播放优先"
                detail: "单击、回车、滚轮或拖动直接播放。双击查看详情。上下切换歌单，左右切换歌曲。"
                selected: root.guide.preset === "playback-first"
                onClicked: root.backend.action("setting:playback-preset:playback-first")
            }
            Choice {
                text: "浏览优先"
                detail: "单击、滚轮或拖动先预览歌名。双击播放，回车查看详情。上下切换歌曲，左右切换歌单。"
                selected: root.guide.preset === "browse-first"
                onClicked: root.backend.action("setting:playback-preset:browse-first")
            }
            Copy {
                text: root.guide.preset === "custom" ? "当前为自定义操作。直接继续会保留原设置。" : "两种预设下，方向键都只预览。"
                color: root.secondary
            }
        }
        Column {
            visible: body.page === "privacy"
            width: parent.width
            spacing: 14
            Copy {
                text: root.guide.configured
                      ? "默认开启。Sentry 通过随机安装标识统计使用量，并收集应用与系统版本、启动耗时、部分操作、播放和插件错误及崩溃堆栈。"
                      : "此版本未启用遥测服务，不会向 Sentry 发送使用与诊断数据。"
            }
            Copy {
                visible: root.guide.configured === true
                text: "首次启动会发送一次启动统计。关闭后停止后续发送，已发送的统计会保留。"
            }
            Choice {
                visible: root.guide.configured === true
                text: selected ? "发送使用与诊断数据 · 开启" : "发送使用与诊断数据 · 关闭"
                selected: root.guide.enabled === true
                detail: selected && !root.guide.active ? "下次启动生效" : "点击切换"
                onClicked: root.backend.action(root.guide.consentAction)
            }
        }
    }

    // 音乐平台单色图标：随选中平台与明暗配色切换并淡入淡出。
    component PlatformIcon: Item {
        id: iconFrame
        readonly property string source: root.showPlatformIcon
            ? "qrc:/onboarding/platforms/" + root.selectedPlatformId +
              ((root.dark || root.glass) ? "-dark" : "-light") + ".png"
            : ""
        Image {
            id: prevIcon
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            opacity: 1 - curIcon.opacity
        }
        Image {
            id: curIcon
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
        }
        NumberAnimation {
            id: iconFade
            target: curIcon
            property: "opacity"
            from: 0
            to: 1
            duration: root.reduced ? 0 : 220
        }
        onSourceChanged: {
            if (!source) {
                prevIcon.source = ""
                curIcon.source = ""
                return
            }
            prevIcon.source = curIcon.source
            curIcon.source = source
            iconFade.restart()
        }
        Component.onCompleted: {
            curIcon.source = source
        }
    }

    // 引擎单独渲染的外壳模型（背景透明），随所选外壳与配色切换，新旧图淡入淡出。
    component ModelImage: Item {
        id: render
        readonly property string source: {
            if (root.glass) {
                return "qrc:/onboarding/case-glass.png"
            }
            return "qrc:/onboarding/" + (root.guide.community ? "case-" : "echo-") +
                   (root.dark ? "dark" : "light") + ".png"
        }
        // 透明外壳在深色底上用椭圆柔光衬托半透明边缘，保证渐变在画布边界前归零、无裁切边。
        Canvas {
            id: glassBackdrop
            anchors.fill: parent
            visible: opacity > 0
            opacity: root.glass ? 1 : 0
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                if (width <= 0 || height <= 0) {
                    return
                }
                const rx = width * 0.5
                const ry = height * 0.5
                ctx.save()
                ctx.translate(rx, ry)
                ctx.scale(rx, ry)
                const glow = ctx.createRadialGradient(0, 0, 0.05, 0, 0, 0.98)
                glow.addColorStop(0.0, "rgba(186, 214, 248, 0.34)")
                glow.addColorStop(0.45, "rgba(110, 152, 202, 0.14)")
                glow.addColorStop(0.82, "rgba(14, 20, 32, 0.03)")
                glow.addColorStop(1.0, "rgba(14, 20, 32, 0)")
                ctx.fillStyle = glow
                ctx.fillRect(-1, -1, 2, 2)
                ctx.restore()
            }
            Behavior on opacity {
                NumberAnimation {
                    duration: root.reduced ? 0 : 220
                }
            }
        }
        Image {
            id: previous
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            smooth: true
            opacity: 1 - current.opacity
        }
        Image {
            id: current
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            smooth: true
        }
        NumberAnimation {
            id: fade
            target: current
            property: "opacity"
            from: 0
            to: 1
            duration: root.reduced ? 0 : 220
        }
        onSourceChanged: {
            previous.source = current.source
            current.source = source
            fade.restart()
        }
        Component.onCompleted: {
            current.source = source
        }
    }

    // 一页内容所在的槽位，整体横向滑动。内容在槽位内水平居中，离场的旧页不再使用时释放。
    component PageSlot: Item {
        id: slot
        property string page
        property bool active: true
        readonly property real contentHeight: loader.item ? loader.item.height : 0
        width: parent.width
        height: parent.height
        Loader {
            id: loader
            active: slot.active
            width: Math.min(540, slot.width)
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(0, (viewport.height - height) / 2)
            sourceComponent: PageContent {
                page: slot.page
            }
        }
    }

    Item {
        id: sheet
        readonly property real safeTop: Math.max(SafeArea.margins.top, root.guide.safeTop || 0)
        readonly property real safeBottom: Math.max(SafeArea.margins.bottom, root.guide.safeBottom || 0)
        readonly property real safeLeft: Math.max(SafeArea.margins.left, root.guide.safeLeft || 0)
        readonly property real safeRight: Math.max(SafeArea.margins.right, root.guide.safeRight || 0)
        readonly property real topInset: safeTop > 0 ? safeTop + 10 : (root.shortView ? 10 : 32)
        readonly property real bottomInset: safeBottom > 0 ? safeBottom + 8 : (root.shortView ? 10 : 32)
        readonly property real leftInset: Math.max(root.margin, safeLeft)
        readonly property real rightInset: Math.max(root.margin, safeRight)
        width: Math.min(1130, root.width - leftInset - rightInset)
        height: Math.min(820, root.height - topInset - bottomInset)
        x: leftInset + (root.width - leftInset - rightInset - width) / 2
        y: topInset + (root.height - topInset - bottomInset - height) / 2
        Row {
            id: progress
            width: parent.width
            spacing: 5
            Repeater {
                model: root.pages
                Rectangle {
                    required property int index
                    width: (progress.width + 5) / root.pages.length - 5
                    height: 3
                    color: index <= root.step ? root.amber : root.ink
                    opacity: index <= root.step ? 1 : 0.18
                }
            }
        }
        Copy {
            y: 12
            text: root.guide.brand || ""
            font.pixelSize: 12
            font.letterSpacing: 1.4
            font.weight: Font.DemiBold
        }
        Copy {
            y: 12
            text: "0" + (root.step + 1) + "  /  0" + root.pages.length
            color: root.secondary
            horizontalAlignment: Text.AlignRight
            font.pixelSize: 12
        }
        AppIcon {
            visible: root.wide && opacity > 0
            opacity: (root.page === "appearance" || root.showPlatformIcon) ? 0 : 1
            width: Math.min(sheet.width * 0.46, sheet.height - 82, 440)
            height: width
            x: (sheet.width * 0.46 - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            Behavior on opacity {
                NumberAnimation {
                    duration: root.reduced ? 0 : 240
                }
            }
        }
        // 平台选择页左侧显示当前选中音乐源的单色图标。
        PlatformIcon {
            visible: root.wide && opacity > 0
            opacity: root.showPlatformIcon ? 1 : 0
            width: Math.min(sheet.width * 0.28, sheet.height - 160, 260)
            height: width
            x: (sheet.width * 0.46 - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            Behavior on opacity {
                NumberAnimation {
                    duration: root.reduced ? 0 : 240
                }
            }
        }
        // 外观页左侧显示引擎单独渲染的外壳模型。
        ModelImage {
            visible: root.wide && opacity > 0
            opacity: root.page === "appearance" ? 1 : 0
            width: sheet.width * 0.46
            height: sheet.height - 82
            anchors.verticalCenter: parent.verticalCenter
            Behavior on opacity {
                NumberAnimation {
                    duration: root.reduced ? 0 : 240
                }
            }
        }
        Flickable {
            id: viewport
            objectName: "onboardingViewport"
            anchors.top: parent.top
            anchors.topMargin: root.shortView ? 38 : 46
            anchors.bottom: navigation.top
            anchors.bottomMargin: 12
            anchors.right: parent.right
            width: root.wide ? sheet.width * 0.48 : sheet.width
            contentWidth: width
            contentHeight: stage.height
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            interactive: true
            Controls.ScrollBar.vertical: Controls.ScrollBar {}
            Item {
                id: stage
                width: viewport.width
                height: Math.max(viewport.height, front.contentHeight)
                PageSlot {
                    id: back
                    active: false
                    visible: false
                }
                PageSlot {
                    id: front
                }
            }
        }
        Row {
            id: navigation
            anchors.bottom: parent.bottom
            anchors.right: parent.right
            width: viewport.width
            spacing: 12
            enabled: !root.guide.installing
            opacity: enabled ? 1 : 0.55
            Choice {
                visible: root.step > 0
                width: (navigation.width - 12) * 0.36
                centered: true
                text: "上一步"
                onClicked: root.move(-1)
            }
            Choice {
                width: root.step ? (navigation.width - 12) * 0.64 : navigation.width
                centered: true
                primary: true
                enabled: !(root.page === "platform" && root.guide.appleMusic && root.guide.busy)
                text: {
                    if (root.page === "welcome") {
                        return "开始设置  →"
                    }
                    if (root.page === "platform" && root.guide.authorization !== 3 &&
                        !(root.guide.platforms || []).some(item => item.connected)) {
                        return "稍后连接  →"
                    }
                    return root.page === "privacy" ? "完成设置" : "继续  →"
                }
                onClicked: root.move(1)
            }
        }
    }
}
