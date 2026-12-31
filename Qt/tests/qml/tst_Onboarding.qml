// @rhine-test qt_onboarding_regression ui.onboarding.navigate_steps | 首次引导页面切换
import QtQuick
import QtTest
import "../../qml"

Item {
    width: 1100
    height: 880
    QtObject {
        id: panel
        property string lastAction
        property string submitted
        property string codeRequest
        property var state: ({})
        function action(route) {
            lastAction = route
        }
        function submitForm(account, captcha) {
            submitted = account + "/" + captcha
        }
        function sendLoginCode(phone) {
            codeRequest = phone
        }
    }
    Onboarding {
        id: guide
        width: 390
        height: 844
        backend: panel
    }
    TestCase {
        name: "Onboarding"
        when: windowShown

        function showPage(page, options) {
            panel.lastAction = ""
            panel.state = {
                dark: !!options.glass || options.theme === "dark",
                onboarding: Object.assign({page, community: true, theme: "system"}, options)
            }
            wait(20)
            // 切页是左右滑动，等动画结束后再点击，避开中途的位置偏移与离场旧页。
            tryCompare(guide, "sliding", false, 2000)
        }

        function test_distributionWelcome() {
            showPage("welcome", {community: false, brand: "Track 0"})
            compare(guide.titles.welcome, "欢迎使用 Track 0")
            showPage("welcome", {community: true, brand: "RHINE MUSIC DATABASE"})
            compare(guide.titles.welcome, "欢迎使用 Rhine Music Database")
        }

        function findButton(item, label) {
            if (item.text === label && item.click) {
                return item
            }
            for (const child of item.children) {
                const found = findButton(child, label)
                if (found) {
                    return found
                }
            }
            return null
        }

        function findInputs(item, result) {
            if (item instanceof TextInput && item.visible) {
                result.push(item)
            }
            for (const child of item.children) {
                findInputs(child, result)
            }
            return result
        }

        function readyButton(label) {
            // The same page can replace all repeater delegates without a slide.
            const button = findButton(guide, label)
            verify(button && button.visible && button.enabled, label)
            for (let item = button.parent; item && item !== guide; item = item.parent) {
                if (item.forceLayout) item.forceLayout()
            }
            verify(button.height >= 44)
            return button
        }

        function revealInViewport(button) {
            // 小屏或字体行高较大时按钮可能被滚动视口裁剪，先滚动祖先 Flickable 再点击。
            for (let item = button.parent; item && item !== guide; item = item.parent) {
                if (item instanceof Flickable && item.contentHeight > item.height) {
                    const top = button.mapToItem(item, 0, 0).y
                    const bottom = top + button.height
                    if (top < 0 || bottom > item.height) {
                        item.contentY = Math.max(0, Math.min(item.contentHeight - item.height,
                            item.contentY + (top < 0 ? top : bottom - item.height)))
                    }
                }
            }
        }

        function click(label, route) {
            const button = readyButton(label)
            revealInViewport(button)
            mouseClick(button)
            compare(panel.lastAction, route)
        }

        function test_portrait() {
            guide.width = 390
            guide.height = 844
            showPage("welcome", {})
            click("开始设置  →", "onboarding:platform")
            showPage("platform", {platforms: [{id: "fixture", name: "测试平台", official: true}]})
            const platform = readyButton("测试平台")
            mousePress(platform)
            panel.state = JSON.parse(JSON.stringify(panel.state))
            mouseRelease(platform)
            compare(panel.lastAction, "onboarding:select:fixture")
            click("稍后连接  →", "onboarding:appearance")
            showPage("appearance", {})
            click("暗色", "setting:theme:dark")
            click("透明", "setting:case-appearance:glass")
            showPage("appearance", {glass: true})
            verify(!findButton(guide, "亮色").visible)
            click("莱茵", "setting:case-appearance:classic")
            click("继续  →", "onboarding:privacy")
            showPage("privacy", {configured: true, enabled: true, active: true, consentAction: "sentry-consent"})
            click("发送使用与诊断数据 · 开启", "sentry-consent")
            click("完成设置", "onboarding:finish")
        }

        function test_landscape() {
            guide.width = 1050
            guide.height = 670
            const options = {desktop: true, theme: "dark"}
            showPage("appearance", options)
            click("继续  →", "onboarding:preset")
            showPage("preset", options)
            click("播放优先", "setting:playback-preset:playback-first")
            click("浏览优先", "setting:playback-preset:browse-first")
            click("继续  →", "onboarding:privacy")
            showPage("privacy", options)
            verify(!findButton(guide, "发送使用与诊断数据 · 关闭").visible)
            click("上一步", "onboarding:preset")
        }

        function test_slide() {
            guide.width = 390
            guide.height = 844
            showPage("welcome", {})
            panel.state = {dark: false, onboarding: {page: "platform", community: true, platforms: []}}
            wait(40)
            verify(guide.sliding)
            tryCompare(guide, "sliding", false, 2000)
            const button = findButton(guide, "刷新平台列表")
            verify(button && button.visible)
            compare(button.mapToItem(guide, 0, 0).x >= 0, true)
            // 减少动态效果时直接切换，不播放滑动。
            panel.state = {dark: false, reduced: true, onboarding: {page: "platform", community: true}}
            wait(20)
            panel.state = {dark: false, reduced: true, onboarding: {page: "appearance", community: true}}
            wait(40)
            verify(!guide.sliding)
        }

        function test_inline_login() {
            guide.width = 1050
            guide.height = 760
            panel.lastAction = ""
            panel.submitted = ""
            panel.codeRequest = ""
            const deviceNotice = "账号仅限 7 天内在最多 5 台设备登录"
            const login = {
                name: "测试平台",
                deviceNotice: deviceNotice,
                variants: [{id: "main", label: "主站", selected: true}],
                methods: [
                    {id: "qr", label: "二维码登录", selected: false},
                    {id: "sms", label: "手机验证码", selected: true}
                ],
                qr: false,
                status: ""
            }
            panel.state = {loginMethod: "sms", smsRetrySeconds: 0, loginBusy: false, onboarding: {
                page: "platform", community: true, desktop: true, login: login}}
            wait(40)
            tryCompare(guide, "sliding", false, 2000)
            verify(findButton(guide, "手机验证码"))
            verify(findButton(guide, "主站"))
            verify(findText(guide, deviceNotice))
            const send = findButton(guide, "发送验证码")
            verify(send && !send.enabled)
            const inputs = findInputs(guide, [])
            compare(inputs.length, 2)
            mouseClick(inputs[0])
            keyClick("1"); keyClick("3"); keyClick("8"); keyClick("0"); keyClick("0")
            keyClick("1"); keyClick("3"); keyClick("8"); keyClick("0"); keyClick("0"); keyClick("0")
            verify(send.enabled)
            mouseClick(send)
            compare(panel.codeRequest, "13800138000")
            mouseClick(inputs[1])
            keyClick("1"); keyClick("2"); keyClick("3"); keyClick("4"); keyClick("5"); keyClick("6")
            click("登录", "")
            compare(panel.submitted, "13800138000/123456")
            click("本轮跳过账号验证", "close-modal")
            click("上一步", "onboarding:login-cancel")
            click("手机验证码", "music:login-method:sms")
            click("二维码登录", "music:login-method:qr")
            panel.state = {loginMethod: "qr", onboarding: {
                page: "platform", community: true, desktop: true,
                login: Object.assign({}, login, {qr: true, canRegenerate: true})}}
            // Wait for the SMS column to collapse and the QR button to be laid out.
            const regenerate = findButton(guide, "重新生成二维码")
            tryVerify(() => regenerate && regenerate.visible && regenerate.enabled)
            verify(findText(guide, deviceNotice))
            click("重新生成二维码", "music:qr")
            panel.state = {loginMethod: "sms", onboarding: {
                page: "platform", community: true, desktop: true,
                login: Object.assign({}, login, {qr: false, deviceNotice: ""})}}
            tryVerify(() => !findText(guide, deviceNotice))
        }

        function test_builtin_platforms() {
            guide.width = 1050
            guide.height = 760
            const base = [
                {id: "siren", name: "塞壬唱片", builtin: true, official: true, installed: true, login: false},
                {id: "local", name: "本地音乐", builtin: true, official: true, installed: true, login: false},
                {id: "fixture", name: "测试平台", official: true}
            ]
            showPage("platform", {platforms: base})
            const siren = findButton(guide, "塞壬唱片")
            const local = findButton(guide, "本地音乐")
            verify(siren && local && siren.visible && local.visible)
            compare(siren.detail, "内置 · 无需登录，点击使用")
            compare(local.detail, "内置 · 无需登录，点击使用")
            verify(findButton(guide, "稍后连接  →"))
            click("塞壬唱片", "onboarding:select:siren")
            click("本地音乐", "onboarding:select:local")

            const withSiren = base.map(item => Object.assign({}, item, {connected: item.id === "siren"}))
            showPage("platform", {platforms: withSiren})
            compare(findButton(guide, "塞壬唱片").detail, "已选择 · 无需登录")
            click("继续  →", "onboarding:appearance")

            const withLocal = base.map(item => Object.assign({}, item, {connected: item.id === "local"}))
            showPage("platform", {platforms: withLocal})
            compare(findButton(guide, "本地音乐").detail, "已选择 · 无需登录")
            click("继续  →", "onboarding:appearance")
        }

        function test_platform_icon_and_scroll() {
            guide.width = 1050
            guide.height = 620
            const all = [
                {id: "siren", name: "塞壬唱片", builtin: true, official: true, installed: true, login: false, connected: true},
                {id: "local", name: "本地音乐", builtin: true, official: true, installed: true, login: false},
                {id: "netease", name: "网易云音乐", official: true, installed: true, login: true},
                {id: "qq", name: "QQ 音乐", official: true, installed: true, login: false},
                {id: "kugou", name: "酷狗音乐", official: true, installed: false, login: false},
                {id: "bodian", name: "波点音乐", official: true, installed: false, login: false},
                {id: "bilibili", name: "哔哩哔哩音乐", official: false, installed: false, login: false}
            ]
            showPage("platform", {platforms: all})
            compare(guide.selectedPlatformId, "siren")
            verify(guide.showPlatformIcon)

            const viewport = findChild(guide, "onboardingViewport")
            verify(viewport)
            readyButton("哔哩哔哩音乐")
            tryVerify(() => viewport.contentHeight > viewport.height)
            mouseWheel(viewport, viewport.width / 2, viewport.height / 2, 0, -240)
            tryVerify(() => viewport.contentY > 0, 1000)

            showPage("platform", {platforms: all.map(item => Object.assign({}, item, {connected: item.id === "netease"}))})
            compare(guide.selectedPlatformId, "netease")
            verify(guide.showPlatformIcon)
        }

        function findText(item, label) {
            if (item instanceof Text && item.visible && item.text === label) {
                return item
            }
            for (const child of item.children) {
                const found = findText(child, label)
                if (found) {
                    return found
                }
            }
            return null
        }

        function test_appleSubscription() {
            guide.width = 375
            guide.height = 680
            const connected = {community: false, appleMusic: true, authorization: 3}
            const offer = "查看 Apple 官方订阅方案"
            const retry = "重新检查订阅"
            showPage("platform", Object.assign({}, connected, {subscription: "checking", busy: true}))
            verify(!guide.isSubscriptionWarning)
            verify(!findButton(guide, "继续  →").enabled)
            guide.move(1)
            compare(panel.lastAction, "")
            showPage("platform", Object.assign({}, connected, {subscription: "none", canSubscribe: true}))
            verify(guide.isSubscriptionWarning)
            compare(guide.heroStatusBadge, "warning")
            verify(findText(guide, "未检测到有效订阅"))
            verify(findText(guide, "所有功能均不可用"))
            verify(findText(guide, "由 Apple 官方提供与收费"))
            compare(findButton(guide, "稍后订阅  →").variant, "subtle")
            compare(panel.lastAction, "")
            click(offer, "onboarding:subscribe")
            click(retry, "onboarding:check-subscription")
            click("稍后订阅  →", "onboarding:appearance")
            showPage("platform", Object.assign({}, connected, {subscription: "none", canSubscribe: false}))
            verify(guide.isSubscriptionWarning)
            verify(!findButton(guide, offer).visible)
            compare(findButton(guide, retry).variant, "primary")
            click(retry, "onboarding:check-subscription")
            showPage("platform", Object.assign({}, connected, {subscription: "unknown"}))
            verify(!guide.isSubscriptionWarning)
            verify(!findButton(guide, offer).visible)
            click("稍后检查  →", "onboarding:appearance")
            showPage("platform", Object.assign({}, connected, {subscription: "vip"}))
            verify(!guide.isSubscriptionWarning)
            compare(guide.heroStatusBadge, "success")
            verify(!findButton(guide, offer).visible)
            verify(!findButton(guide, retry).visible)
            verify(!findText(guide, "所有功能均不可用"))
            compare(findButton(guide, "继续  →").variant, "primary")
            click("继续  →", "onboarding:appearance")
        }

        function test_apple() {
            guide.width = 375
            guide.height = 680
            showPage("platform", {community: false, appleMusic: true, authorization: 0})
            click("授权访问", "onboarding:authorize")
            showPage("platform", {community: false, appleMusic: true, authorization: 0, busy: true})
            verify(!findButton(guide, "授权访问").enabled)
            verify(!findButton(guide, "稍后连接  →").enabled)
            showPage("platform", {community: false, appleMusic: true, authorization: 3})
            verify(!findButton(guide, "已允许访问").enabled)
            click("继续  →", "onboarding:appearance")
            showPage("platform", {community: false, appleMusic: false})
            verify(!findButton(guide, "授权访问").visible)
        }

        function test_finish_loading() {
            guide.width = 375
            guide.height = 680
            panel.lastAction = ""
            showPage("privacy", {
                community: false,
                appleMusic: true,
                finishing: true,
                finishStatus: "正在读取歌单目录…"
            })
            const finishButton = findButton(guide, "正在读取歌单目录…")
            verify(finishButton && finishButton.visible && finishButton.loading && !finishButton.enabled)
            verify(!findButton(guide, "上一步").enabled)
            guide.move(1)
            guide.move(-1)
            compare(panel.lastAction, "")
        }
    }
}
