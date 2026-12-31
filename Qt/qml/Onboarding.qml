pragma ComponentBehavior: Bound
import QtQuick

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
    readonly property var pages: presets
        ? ["welcome", "platform", "appearance", "preset", "privacy"]
        : ["welcome", "platform", "appearance", "privacy"]
    readonly property int step: Math.max(0, pages.indexOf(page))
    readonly property real margin: Math.max(18, Math.min(56, width * 0.052))
    readonly property bool reduced: backend.state.reduced === true
    readonly property bool sliding: slideAnimation.running
    readonly property real scaleText: Math.min(1.4, backend.state.textScale || 1)

    // Apple Music 已授权但无有效订阅时切入红色警示主题。
    readonly property bool isSubscriptionWarning: page === "platform" &&
        guide.appleMusic === true &&
        guide.authorization === 3 &&
        guide.subscription === "none"

    readonly property string selectedPlatformId: {
        if (guide.login && guide.login.provider) {
            return guide.login.provider
        }
        const hit = (guide.platforms || []).find(item => item.connected === true)
        return hit ? (hit.id || "") : ""
    }
    readonly property bool showPlatformIcon: guide.community === true && page === "platform" &&
        ["siren", "local", "netease", "qq", "kugou", "bodian", "bilibili"].indexOf(selectedPlatformId) >= 0

    // 主视觉图标与外壳渲染资源
    readonly property string heroMode: {
        if (page === "appearance") {
            return "model"
        }
        if (showPlatformIcon) {
            return "platform"
        }
        return "app"
    }
    readonly property string heroModelSource: {
        if (glass) {
            return "qrc:/onboarding/case-glass.png"
        }
        const prefix = guide.community ? "case-" : "echo-"
        const suffix = dark ? "dark" : "light"
        return "qrc:/onboarding/" + prefix + suffix + ".png"
    }
    readonly property string heroPlatformSource: showPlatformIcon
        ? "qrc:/onboarding/platforms/" + selectedPlatformId + "-dark.png"
        : ""
    readonly property string heroStatusBadge: {
        if (isSubscriptionWarning) {
            return "warning"
        }
        if (page === "platform" && guide.appleMusic === true && guide.authorization === 3) {
            if (!guide.subscription || guide.subscription === "vip") {
                return "success"
            }
        }
        if (page === "platform" && guide.community === true && selectedPlatformId !== "") {
            return "success"
        }
        return "none"
    }

    readonly property var titles: ({
        welcome: guide.community ? "欢迎使用 Rhine Music Database" : "欢迎使用 " + guide.brand,
        platform: guide.community ? "选择音乐平台" : "连接 Apple Music",
        appearance: "选择你的外观",
        preset: "如何操作唱片？",
        privacy: "使用与诊断数据"
    })
    readonly property var badgeTexts: ({
        welcome: "欢迎使用",
        platform: guide.community ? "音乐来源" : "媒体库连接",
        appearance: "外观风格",
        preset: "操控方式",
        privacy: "隐私与诊断"
    })
    readonly property var badgeIcons: ({
        welcome: "sparkle",
        platform: "music",
        appearance: "palette",
        preset: "sliders",
        privacy: "shield"
    })

    OnboardingTokens {
        id: tokens
        warning: root.isSubscriptionWarning
        reduced: root.reduced
    }

    function send(command) {
        backend.action("onboarding:" + command)
    }

    function badgeTextFor(pageId) {
        if (pageId === "platform" && root.isSubscriptionWarning) {
            return "未检测到有效订阅"
        }
        if (pageId === "platform" && root.guide.appleMusic === true && root.guide.authorization === 3) {
            if (root.guide.subscription === "vip") {
                return "订阅已激活"
            }
            if (root.guide.subscription === "checking") {
                return "正在检查订阅"
            }
            if (root.guide.subscription === "unknown") {
                return "订阅状态待确认"
            }
            return "已授权访问"
        }
        return root.badgeTexts[pageId] || ""
    }

    function titleFor(pageId) {
        if (pageId === "platform" && root.isSubscriptionWarning) {
            return "需要 Apple Music 订阅"
        }
        return root.titles[pageId] || ""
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
        if (guide.installing || guide.finishing === true || !visible ||
            (delta > 0 && page === "platform" && guide.appleMusic && guide.busy)) {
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

    // 氛围渐变背景：通过 GradientStop 颜色动画平滑切换常规深海蓝与 Apple Music 红主题。
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop {
                position: 0.0
                color: tokens.bgTop
            }
            GradientStop {
                position: 0.52
                color: tokens.bgMid
            }
            GradientStop {
                position: 1.0
                color: tokens.bgBottom
            }
        }
    }

    // 静态径向柔光层：交叉淡入淡出，避免主题切换动画期间逐帧重绘 Canvas。
    Canvas {
        id: deepSeaGlow
        anchors.fill: parent
        opacity: root.isSubscriptionWarning ? 0 : 1
        visible: opacity > 0
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (width <= 0 || height <= 0) {
                return
            }
            const g1 = ctx.createRadialGradient(
                width * 0.24, height * 0.42, 0,
                width * 0.24, height * 0.42, Math.max(width, height) * 0.56
            )
            g1.addColorStop(0.0, "rgba(62, 112, 198, 0.24)")
            g1.addColorStop(0.55, "rgba(28, 52, 102, 0.08)")
            g1.addColorStop(1.0, "rgba(9, 13, 24, 0)")
            ctx.fillStyle = g1
            ctx.fillRect(0, 0, width, height)

            const g2 = ctx.createRadialGradient(
                width * 0.85, height * 0.14, 0,
                width * 0.85, height * 0.14, Math.max(width, height) * 0.44
            )
            g2.addColorStop(0.0, "rgba(94, 148, 224, 0.12)")
            g2.addColorStop(1.0, "rgba(9, 13, 24, 0)")
            ctx.fillStyle = g2
            ctx.fillRect(0, 0, width, height)
        }
        Behavior on opacity {
            NumberAnimation {
                duration: tokens.themeDuration
                easing.type: Easing.InOutQuad
            }
        }
    }

    Canvas {
        id: warningGlow
        anchors.fill: parent
        opacity: root.isSubscriptionWarning ? 1 : 0
        visible: opacity > 0
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            if (width <= 0 || height <= 0) {
                return
            }
            const g1 = ctx.createRadialGradient(
                width * 0.26, height * 0.44, 0,
                width * 0.26, height * 0.44, Math.max(width, height) * 0.58
            )
            g1.addColorStop(0.0, "rgba(255, 116, 132, 0.24)")
            g1.addColorStop(0.55, "rgba(250, 36, 60, 0.08)")
            g1.addColorStop(1.0, "rgba(181, 14, 34, 0)")
            ctx.fillStyle = g1
            ctx.fillRect(0, 0, width, height)

            const g2 = ctx.createRadialGradient(
                width * 0.86, height * 0.86, 0,
                width * 0.86, height * 0.86, Math.max(width, height) * 0.50
            )
            g2.addColorStop(0.0, "rgba(110, 6, 18, 0.30)")
            g2.addColorStop(1.0, "rgba(181, 14, 34, 0)")
            ctx.fillStyle = g2
            ctx.fillRect(0, 0, width, height)
        }
        Behavior on opacity {
            NumberAnimation {
                duration: tokens.themeDuration
                easing.type: Easing.InOutQuad
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: event => event.accepted = true
    }

    component Copy: Text {
        width: parent ? parent.width : 0
        color: tokens.textPrimary
        font.pixelSize: 15 * root.scaleText
        lineHeight: 1.32
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }

    // 外观选项上方的配色预览块，带圆角与细边框。
    component Swatch: Rectangle {
        id: swatch
        property bool glass: false
        property bool night: false
        radius: 10
        color: swatch.glass ? "#182132" : (swatch.night ? "#23312C" : "#E6E2D8")
        border.width: 1
        border.color: swatch.glass ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(1, 1, 1, 0.14)

        Image {
            anchors.centerIn: parent
            source: "qrc:/icons/icon-1024.png"
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            height: parent.height * 0.72
            width: height
        }
    }

    // 登录字段：与登录页同名同限制（手机号 11 位、验证码 8 位），提交走同一个后端入口。
    component LoginField: Column {
        id: field
        required property var host
        required property string name
        required property string label
        width: parent ? parent.width : 0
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
            color: tokens.textSecondary
            font.pixelSize: 13 * root.scaleText
            font.weight: Font.Medium
        }
        Row {
            visible: field.name !== "submit"
            width: parent.width
            spacing: 8

            Rectangle {
                width: field.account ? parent.width - sendCode.width - 8 : parent.width
                height: 46
                radius: tokens.buttonRadius
                color: tokens.cardFill
                border.width: 1
                border.color: input.activeFocus ? tokens.focusRing : tokens.cardBorder

                TextInput {
                    id: input
                    anchors.fill: parent
                    leftPadding: 14
                    rightPadding: 14
                    verticalAlignment: TextInput.AlignVCenter
                    color: tokens.textPrimary
                    font.pixelSize: 16 * root.scaleText
                    selectByMouse: true
                    clip: true
                    cursorVisible: activeFocus
                    maximumLength: field.account ? 11 : 8
                    readOnly: field.busy
                    inputMethodHints: field.account
                        ? Qt.ImhDigitsOnly
                        : (Qt.ImhDigitsOnly | Qt.ImhSensitiveData)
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

            OnboardingButton {
                id: sendCode
                tokens: tokens
                visible: field.account
                width: 144
                variant: "secondary"
                scaleText: root.scaleText
                enabled: !field.busy && root.backend.state.smsRetrySeconds === 0 &&
                         field.host.accountText.length === 11
                text: root.backend.state.smsRetrySeconds > 0
                    ? root.backend.state.smsRetrySeconds + " 秒后重发"
                    : "发送验证码"
                onClicked: root.backend.sendLoginCode(field.host.accountText)
            }
        }
        OnboardingButton {
            tokens: tokens
            visible: field.name === "submit"
            width: parent.width
            variant: "primary"
            scaleText: root.scaleText
            enabled: !field.busy
            loading: field.busy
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

        spacing: root.shortView ? 8 : (root.height < 720 ? 11 : 14)

        // 窄屏顶部紧凑主视觉：welcome / appearance / 无订阅警示态均展示，保持移动端一致性。
        OnboardingHeroVisual {
            tokens: tokens
            visible: !root.wide && (
                body.page === "welcome" ||
                body.page === "appearance" ||
                (body.page === "platform" && root.isSubscriptionWarning)
            )
            width: parent.width
            height: body.page === "platform" && root.isSubscriptionWarning
                ? Math.min(92, Math.max(76, viewport.height * 0.16))
                : Math.min(176, Math.max(112, viewport.height * 0.26))
            compact: true
            mode: body.page === "appearance" ? "model" : "app"
            modelSource: root.heroModelSource
            glassModel: root.glass
            statusBadge: body.page === "platform" && root.isSubscriptionWarning ? "warning" : "none"
        }

        // 顶部状态胶囊
        OnboardingBadge {
            tokens: tokens
            scaleText: root.scaleText
            iconName: root.badgeIcons[body.page] || "disc"
            text: root.badgeTextFor(body.page)
        }

        // 页面主标题
        Copy {
            text: root.titleFor(body.page)
            font.pixelSize: (root.width < 410 || root.shortView ? 25 : 32) * root.scaleText
            font.weight: Font.Bold
            lineHeight: 1.16
        }

        // 01 / 欢迎页
        Column {
            visible: body.page === "welcome"
            width: parent.width
            spacing: tokens.cardSpacing

            OnboardingInfoCard {
                tokens: tokens
                scaleText: root.scaleText
                iconName: "disc"
                title: "沉浸式三维唱片架"
                description: "在桌面与移动端自由翻阅专辑封面，打开歌单，跟随逐行歌词聆听。"
            }
            OnboardingInfoCard {
                tokens: tokens
                scaleText: root.scaleText
                iconName: "sliders"
                title: "几步完成个性化设置"
                description: "连接音乐源、挑选外观材质与操控偏好。之后可在「设置 · 终端偏好」中随时重开引导。"
            }
        }

        // 02 / 平台连接与 Apple Music 授权 / 订阅状态
        Column {
            visible: body.page === "platform" && !root.guide.login
            width: parent.width
            spacing: tokens.cardSpacing

            // Apple Music 无订阅警示态（对应红色视觉基准）
            Column {
                visible: root.isSubscriptionWarning
                width: parent.width
                spacing: tokens.cardSpacing

                OnboardingInfoCard {
                    tokens: tokens
                    scaleText: root.scaleText
                    iconName: "warning"
                    title: "所有功能均不可用"
                    description: "必须拥有有效的 Apple Music 订阅，否则本播放器的全部功能都无法使用。"
                }
                OnboardingInfoCard {
                    tokens: tokens
                    scaleText: root.scaleText
                    iconName: "shield-info"
                    title: "由 Apple 官方提供与收费"
                    description: "此订阅完全归属 Apple 官方服务，并非本播放器提供或向您收费。"
                }
                OnboardingButton {
                    tokens: tokens
                    width: parent.width
                    visible: root.guide.canSubscribe === true
                    variant: "primary"
                    scaleText: root.scaleText
                    text: "查看 Apple 官方订阅方案"
                    onClicked: root.send("subscribe")
                }
                OnboardingButton {
                    tokens: tokens
                    width: parent.width
                    variant: root.guide.canSubscribe === true ? "secondary" : "primary"
                    scaleText: root.scaleText
                    enabled: !root.guide.busy
                    loading: root.guide.busy === true
                    text: "重新检查订阅"
                    onClicked: root.send("check-subscription")
                }
            }

            // 常规态引导说明（非无订阅警示态）
            Copy {
                visible: !root.isSubscriptionWarning
                color: tokens.textSecondary
                font.pixelSize: 14 * root.scaleText
                text: root.guide.community
                    ? "选择内置曲库可直接使用，或选择官方音乐平台下载对应插件。安装完成后将自动打开登录页，切换平台会停止当前播放。"
                    : root.guide.subscription
                        ? "完整播放曲库需要有效订阅。歌词、百科和评论会向第三方发送歌曲信息。"
                        : "授权后可访问 Apple Music 和媒体资料库。播放或查看歌曲时，歌词、百科和评论会向第三方发送歌曲信息。"
            }

            // Apple Music 授权卡片（常规态）
            OnboardingOptionCard {
                tokens: tokens
                visible: !root.guide.community && root.guide.appleMusic === true && !root.isSubscriptionWarning
                iconName: "music"
                selected: root.guide.authorization === 3
                enabled: !root.guide.busy && !selected && root.guide.authorization !== 1
                scaleText: root.scaleText
                text: ["授权访问", "系统限制了访问", "前往系统设置授权", "已允许访问"][root.guide.authorization || 0]
                detail: selected
                    ? "媒体资料库访问权限已就绪"
                    : (root.guide.authorization === 1
                        ? "请检查设备屏幕使用时间或系统限制设置"
                        : "点击允许本播放器访问您的 Apple Music 资料库")
                onClicked: root.send("authorize")
            }

            // Apple Music 订阅状态卡片（checking / vip / unknown）
            Column {
                width: parent.width
                spacing: tokens.cardSpacing
                visible: root.guide.appleMusic === true &&
                    root.guide.authorization === 3 &&
                    !!root.guide.subscription &&
                    !root.isSubscriptionWarning

                OnboardingInfoCard {
                    tokens: tokens
                    scaleText: root.scaleText
                    iconName: root.guide.subscription === "vip"
                        ? "shield"
                        : (root.guide.subscription === "unknown" ? "warning" : "music")
                    title: {
                        if (root.guide.subscription === "checking") {
                            return "正在检查订阅状态…"
                        }
                        if (root.guide.subscription === "vip") {
                            return "Apple Music 订阅有效"
                        }
                        return "暂时无法确认订阅状态"
                    }
                    description: {
                        if (root.guide.subscription === "checking") {
                            return "正在向系统确认当前账号的完整播放权限，请稍候。"
                        }
                        if (root.guide.subscription === "vip") {
                            return "订阅有效，可以完整播放 Apple Music 曲库。"
                        }
                        return "请检查网络连接后重试，或点击「稍后检查」继续完成引导。"
                    }
                }

                OnboardingButton {
                    tokens: tokens
                    width: parent.width
                    visible: root.guide.subscription === "unknown"
                    variant: "secondary"
                    scaleText: root.scaleText
                    enabled: !root.guide.busy
                    loading: root.guide.busy === true
                    text: "重新检查订阅"
                    onClicked: root.send("check-subscription")
                }
            }

            // 社区版平台选择列表
            Repeater {
                model: JSON.parse(root.platformList)
                OnboardingOptionCard {
                    required property var modelData
                    tokens: tokens
                    scaleText: root.scaleText
                    iconName: modelData.builtin ? "disc" : "music"
                    text: modelData.name
                    selected: modelData.connected === true
                    enabled: !selected && (modelData.builtin && modelData.login
                        ? !root.guide.installing && !modelData.busy : !root.guide.busy)
                    detail: {
                        if (modelData.builtin && modelData.login) {
                            if (modelData.busy) {
                                return "正在连接 Apple Music…"
                            }
                            return selected ? "已连接" : "内置 · 点击授权登录"
                        }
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

            // 社区版状态与安装进度提示
            Rectangle {
                visible: (root.guide.community === true || !!root.guide.status) && !root.isSubscriptionWarning &&
                    !!(root.guide.status || "")
                width: parent.width
                radius: tokens.cardRadius
                color: tokens.cardFill
                border.width: 1
                border.color: tokens.cardBorder
                implicitHeight: statusText.implicitHeight + 22

                Copy {
                    id: statusText
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    color: tokens.textSecondary
                    font.pixelSize: 13 * root.scaleText
                    text: (root.guide.status || "") + (root.guide.installing
                        ? "  " + Math.round(100 * (root.guide.progress || 0)) + "%"
                        : "")
                }
            }

            OnboardingButton {
                tokens: tokens
                width: parent.width
                visible: root.guide.community === true && !root.guide.busy
                variant: "secondary"
                scaleText: root.scaleText
                text: "刷新平台列表"
                onClicked: root.send("refresh")
            }
        }

        // 02 / 社区版内嵌登录
        Column {
            visible: body.page === "platform" && !!root.guide.login
            width: parent.width
            spacing: tokens.cardSpacing

            OnboardingInfoCard {
                tokens: tokens
                scaleText: root.scaleText
                iconName: "shield"
                title: ((root.guide.login || ({})).name || "") + " 登录"
                description: (root.guide.login || ({})).hint || "凭据仅保存至本机钥匙串，不读取官方 App 的登录信息。"
            }

            Flow {
                visible: (body.loginData.variants || []).length > 0
                width: parent.width
                spacing: 8
                Repeater {
                    model: JSON.parse(body.variantList)
                    OnboardingButton {
                        required property var modelData
                        tokens: tokens
                        width: Math.floor((body.width - 8) / 2)
                        variant: "secondary"
                        scaleText: root.scaleText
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
                    OnboardingButton {
                        required property var modelData
                        tokens: tokens
                        width: Math.floor((body.width - 8) / 2)
                        variant: "secondary"
                        scaleText: root.scaleText
                        selected: modelData.selected === true
                        text: modelData.label || ""
                        onClicked: root.backend.action("music:login-method:" + modelData.id)
                    }
                }
            }

            Column {
                visible: body.loginData.qr === true
                width: parent.width
                spacing: tokens.cardSpacing

                Rectangle {
                    visible: !!(body.loginData.image || "")
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(236, body.width)
                    height: width
                    radius: 14
                    color: "#FFFFFF"
                    Image {
                        anchors.fill: parent
                        anchors.margins: 10
                        source: body.loginData.image || ""
                        fillMode: Image.PreserveAspectFit
                        smooth: false
                    }
                }
                Copy {
                    visible: !!(body.loginData.deviceNotice || "")
                    text: body.loginData.deviceNotice || ""
                    color: tokens.textSecondary
                    font.pixelSize: 13 * root.scaleText
                    horizontalAlignment: Text.AlignHCenter
                }
                OnboardingButton {
                    tokens: tokens
                    width: parent.width
                    visible: body.loginData.canRegenerate === true
                    variant: "secondary"
                    scaleText: root.scaleText
                    text: "重新生成二维码"
                    onClicked: root.backend.action("music:qr")
                }
                Copy {
                    visible: body.loginData.canRegenerate !== true
                    color: tokens.textSecondary
                    font.pixelSize: 13 * root.scaleText
                    horizontalAlignment: Text.AlignHCenter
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
                Copy {
                    visible: !!(body.loginData.deviceNotice || "")
                    text: body.loginData.deviceNotice || ""
                    color: tokens.textSecondary
                    font.pixelSize: 13 * root.scaleText
                }
            }

            Copy {
                visible: !!(body.loginData.status || "")
                text: body.loginData.status || ""
                color: tokens.textSecondary
                font.pixelSize: 13 * root.scaleText
            }
            OnboardingButton {
                tokens: tokens
                width: parent.width
                variant: "subtle"
                scaleText: root.scaleText
                text: "本轮跳过账号验证"
                onClicked: root.backend.action("close-modal")
            }
            Copy {
                text: "凭据仅保存至本机钥匙串，不读取官方 App 的登录信息。"
                color: tokens.textMuted
                font.pixelSize: 12 * root.scaleText
            }
        }

        // 03 / 外观选择
        Column {
            visible: body.page === "appearance"
            width: parent.width
            spacing: tokens.cardSpacing

            Row {
                width: parent.width
                spacing: tokens.cardSpacing
                Repeater {
                    model: 2
                    Column {
                        id: sample
                        required property int index
                        width: (body.width - tokens.cardSpacing) / 2
                        spacing: 8

                        Rectangle {
                            visible: root.wide
                            width: parent.width
                            height: Math.min(root.shortView ? 76 : 132, width * 0.64)
                            radius: tokens.cardRadius
                            color: tokens.cardFill
                            border.width: 1
                            border.color: root.glass === (sample.index === 1)
                                ? tokens.cardBorderSelected
                                : tokens.cardBorder

                            Swatch {
                                anchors.fill: parent
                                anchors.margins: 8
                                glass: sample.index === 1
                                night: root.dark
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: themeChoice.click()
                            }
                        }

                        OnboardingOptionCard {
                            id: themeChoice
                            tokens: tokens
                            scaleText: root.scaleText
                            centered: true
                            indicatorType: "none"
                            text: sample.index ? "透明" : (root.guide.community ? "莱茵" : "默认")
                            selected: root.glass === (sample.index === 1)
                            onClicked: root.backend.action("setting:case-appearance:" + (sample.index ? "glass" : "classic"))
                        }
                    }
                }
            }

            OnboardingInfoCard {
                tokens: tokens
                visible: root.glass
                scaleText: root.scaleText
                iconName: "palette"
                title: "透明玻璃材质"
                description: "透明主题仅支持暗色配色，以确保文字与封面对比清晰。"
            }

            Column {
                width: parent.width
                spacing: 8
                visible: !root.glass

                Copy {
                    text: "界面配色"
                    color: tokens.textSecondary
                    font.pixelSize: 13 * root.scaleText
                    font.weight: Font.Medium
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: ["light", "dark", "system"]
                        OnboardingButton {
                            required property int index
                            required property string modelData
                            tokens: tokens
                            width: (body.width - 16) / 3
                            variant: "secondary"
                            scaleText: root.scaleText
                            selected: root.guide.theme === modelData
                            text: ["亮色", "暗色", "跟随系统"][index]
                            onClicked: root.backend.action("setting:theme:" + modelData)
                        }
                    }
                }
            }
        }

        // 04 / 操控方式预设
        Column {
            visible: body.page === "preset"
            width: parent.width
            spacing: tokens.cardSpacing

            OnboardingOptionCard {
                tokens: tokens
                scaleText: root.scaleText
                iconName: "play"
                text: "播放优先"
                detail: "单击、回车、滚轮或拖动直接播放。双击查看详情。上下切换歌单，左右切换歌曲。"
                selected: root.guide.preset === "playback-first"
                onClicked: root.backend.action("setting:playback-preset:playback-first")
            }
            OnboardingOptionCard {
                tokens: tokens
                scaleText: root.scaleText
                iconName: "compass"
                text: "浏览优先"
                detail: "单击、滚轮或拖动先预览歌名。双击播放，回车查看详情。上下切换歌曲，左右切换歌单。"
                selected: root.guide.preset === "browse-first"
                onClicked: root.backend.action("setting:playback-preset:browse-first")
            }
            Copy {
                text: root.guide.preset === "custom"
                    ? "当前为自定义操作。直接继续会保留原设置。"
                    : "两种预设下，方向键都只用于预览。"
                color: tokens.textMuted
                font.pixelSize: 13 * root.scaleText
            }
        }

        // 05 / 隐私与诊断数据
        Column {
            visible: body.page === "privacy"
            width: parent.width
            spacing: tokens.cardSpacing

            OnboardingInfoCard {
                tokens: tokens
                scaleText: root.scaleText
                iconName: "shield-info"
                title: root.guide.configured ? "诊断与使用统计说明" : "遥测服务未启用"
                description: root.guide.configured
                    ? "默认开启。Sentry 通过随机安装标识统计使用量，并收集应用与系统版本、启动耗时、部分操作、播放和插件错误及崩溃堆栈。首次启动会发送一次启动统计，关闭后停止后续发送，已发送的统计会保留。"
                    : "此版本未启用遥测服务，不会向 Sentry 发送使用与诊断数据。"
            }

            OnboardingOptionCard {
                tokens: tokens
                scaleText: root.scaleText
                visible: root.guide.configured === true
                iconName: "shield"
                indicatorType: "toggle"
                text: selected ? "发送使用与诊断数据 · 开启" : "发送使用与诊断数据 · 关闭"
                selected: root.guide.enabled === true
                detail: selected && !root.guide.active ? "下次启动生效" : "点击切换"
                onClicked: root.backend.action(root.guide.consentAction)
            }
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
        readonly property real topInset: safeTop > 0 ? safeTop + 10 : (root.shortView ? 12 : (root.height < 720 ? 18 : 30))
        readonly property real bottomInset: safeBottom > 0 ? safeBottom + 8 : (root.shortView ? 12 : (root.height < 720 ? 18 : 30))
        readonly property real leftInset: Math.max(root.margin, safeLeft)
        readonly property real rightInset: Math.max(root.margin, safeRight)
        width: Math.min(1130, root.width - leftInset - rightInset)
        height: Math.min(820, root.height - topInset - bottomInset)
        x: leftInset + (root.width - leftInset - rightInset - width) / 2
        y: topInset + (root.height - topInset - bottomInset - height) / 2

        OnboardingHeader {
            id: header
            tokens: tokens
            width: parent.width
            brand: root.guide.brand || ""
            step: root.step
            totalSteps: root.pages.length
        }

        // 宽屏左侧主视觉区（带柔和底座投影与状态角标）
        OnboardingHeroVisual {
            tokens: tokens
            visible: root.wide
            width: sheet.width * 0.45
            height: Math.min(sheet.height - 96, 440)
            x: 0
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 10
            mode: root.heroMode
            modelSource: root.heroModelSource
            platformSource: root.heroPlatformSource
            glassModel: root.glass
            statusBadge: root.heroStatusBadge
        }

        PanelFlickable {
            id: viewport
            objectName: "onboardingViewport"
            anchors.top: header.bottom
            anchors.topMargin: root.shortView ? 12 : 20
            anchors.bottom: navigation.top
            anchors.bottomMargin: 16
            anchors.right: parent.right
            width: root.wide ? sheet.width * 0.48 : sheet.width
            contentWidth: width
            contentHeight: stage.height
            clip: true
            interactive: true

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
            enabled: !root.guide.installing && root.guide.finishing !== true
            opacity: enabled ? 1 : 0.55

            OnboardingButton {
                tokens: tokens
                visible: root.step > 0
                width: (navigation.width - 12) * 0.36
                variant: "subtle"
                scaleText: root.scaleText
                text: "上一步"
                onClicked: root.move(-1)
            }

            OnboardingButton {
                tokens: tokens
                width: root.step > 0 ? (navigation.width - 12) * 0.64 : navigation.width
                // 无订阅警示态将底部「稍后订阅 →」降权为次级按钮，引导视线聚焦主操作按钮。
                variant: root.isSubscriptionWarning ? "subtle" : "primary"
                scaleText: root.scaleText
                loading: root.page === "privacy" && root.guide.finishing === true
                enabled: !(root.page === "platform" && root.guide.appleMusic && root.guide.busy) &&
                         root.guide.finishing !== true
                text: {
                    if (root.page === "privacy" && root.guide.finishing === true) {
                        return root.guide.finishStatus || "正在加载资料库…"
                    }
                    if (root.page === "welcome") {
                        return "开始设置  →"
                    }
                    if (root.page === "platform" && root.guide.authorization !== 3 &&
                        !(root.guide.platforms || []).some(item => item.connected)) {
                        return "稍后连接  →"
                    }
                    if (root.page === "platform" && root.guide.appleMusic && root.guide.authorization === 3) {
                        if (root.guide.subscription === "none") {
                            return "稍后订阅  →"
                        }
                        if (root.guide.subscription === "unknown") {
                            return "稍后检查  →"
                        }
                    }
                    return root.page === "privacy" ? "完成设置" : "继续  →"
                }
                onClicked: root.move(1)
            }
        }
    }
}
