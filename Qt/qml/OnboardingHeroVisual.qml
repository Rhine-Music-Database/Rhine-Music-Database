pragma ComponentBehavior: Bound
import QtQuick

// 引导页左侧（窄屏为顶部）主视觉容器：承载应用图标、平台图标或 3D 外壳图，以及右下角圆形状态角标。
Item {
    id: hero

    required property var tokens
    // 可选模式：app / platform / model
    property string mode: "app"
    property string modelSource: ""
    property string platformSource: ""
    // 可选角标：none / warning / success
    property string statusBadge: "none"
    property bool compact: false
    property bool glassModel: false

    readonly property real visualSize: compact
        ? Math.min(width, height, 176)
        : Math.min(width, height, 420)
    readonly property real badgeSize: Math.max(36, Math.round(visualSize * 0.24))

    // 柔和底座阴影，避免主视觉直接贴平在渐变背景上。
    Canvas {
        id: glowBase
        anchors.centerIn: visualFrame
        width: visualFrame.width * 1.38
        height: visualFrame.height * 1.38
        visible: hero.mode !== "model" || hero.glassModel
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
            const gradient = ctx.createRadialGradient(0, 0, 0.08, 0, 0, 0.96)
            gradient.addColorStop(0.0, hero.glassModel ? "rgba(186, 214, 248, 0.30)" : "rgba(0, 0, 0, 0.26)")
            gradient.addColorStop(0.55, hero.glassModel ? "rgba(110, 152, 202, 0.12)" : "rgba(0, 0, 0, 0.10)")
            gradient.addColorStop(1.0, "rgba(0, 0, 0, 0)")
            ctx.fillStyle = gradient
            ctx.fillRect(-1, -1, 2, 2)
            ctx.restore()
        }
        Behavior on opacity {
            NumberAnimation {
                duration: hero.tokens.reduced ? 0 : 240
            }
        }
    }

    Item {
        id: visualFrame
        anchors.centerIn: parent
        width: hero.mode === "model" ? hero.width : hero.visualSize
        height: hero.mode === "model" ? hero.height : hero.visualSize

        // 1. 应用图标
        Image {
            id: appImage
            anchors.fill: parent
            source: "qrc:/icons/icon-1024.png"
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            visible: opacity > 0
            opacity: hero.mode === "app" ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: hero.tokens.reduced ? 0 : 240
                }
            }
        }

        // 2. 社区版音乐平台单色图标（深色/红底背景统一采用暗色方案的白色图标）
        Item {
            anchors.centerIn: parent
            width: parent.width * 0.68
            height: width
            visible: opacity > 0
            opacity: hero.mode === "platform" ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: hero.tokens.reduced ? 0 : 240
                }
            }

            Image {
                id: prevPlatform
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
                opacity: 1 - curPlatform.opacity
            }
            Image {
                id: curPlatform
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
            }
            NumberAnimation {
                id: platformFade
                target: curPlatform
                property: "opacity"
                from: 0
                to: 1
                duration: hero.tokens.reduced ? 0 : 220
            }
        }

        // 3. 3D 外壳预览图
        Item {
            anchors.fill: parent
            visible: opacity > 0
            opacity: hero.mode === "model" ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: hero.tokens.reduced ? 0 : 240
                }
            }

            Image {
                id: prevModel
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                smooth: true
                opacity: 1 - curModel.opacity
            }
            Image {
                id: curModel
                anchors.fill: parent
                fillMode: Image.PreserveAspectFit
                smooth: true
            }
            NumberAnimation {
                id: modelFade
                target: curModel
                property: "opacity"
                from: 0
                to: 1
                duration: hero.tokens.reduced ? 0 : 220
            }
        }

        // 右下角圆形状态角标：外圈柔和投影 + 白色描边 + 语义底色（红色 ! / 绿色 ✓）
        Item {
            id: badgeOverlay
            width: hero.badgeSize
            height: hero.badgeSize
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: hero.compact ? -6 : -8
            anchors.bottomMargin: hero.compact ? -6 : -8
            visible: opacity > 0
            opacity: hero.statusBadge === "none" ? 0 : 1
            scale: hero.statusBadge === "none" ? 0.72 : 1

            Behavior on opacity {
                NumberAnimation {
                    duration: hero.tokens.reduced ? 0 : 260
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on scale {
                NumberAnimation {
                    duration: hero.tokens.reduced ? 0 : 260
                    easing.type: Easing.OutBack
                }
            }

            // 投影圆环
            Rectangle {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 4
                width: parent.width + 6
                height: parent.height + 6
                radius: width / 2
                color: Qt.rgba(0, 0, 0, 0.22)
            }

            // 白色外边框圆底
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: hero.statusBadge === "success"
                    ? hero.tokens.badgeSuccessBg
                    : hero.tokens.badgeAlertBg
                border.width: Math.max(2.5, Math.round(hero.badgeSize * 0.055))
                border.color: "#FFFFFF"

                OnboardingIcon {
                    anchors.centerIn: parent
                    width: parent.width * 0.50
                    height: width
                    name: hero.statusBadge === "success" ? "check" : "exclamation"
                    tint: "#FFFFFF"
                    strokeWidth: 3.1
                }
            }
        }
    }

    onPlatformSourceChanged: {
        if (!platformSource) {
            prevPlatform.source = ""
            curPlatform.source = ""
            return
        }
        prevPlatform.source = curPlatform.source
        curPlatform.source = platformSource
        platformFade.restart()
    }

    onModelSourceChanged: {
        if (!modelSource) {
            prevModel.source = ""
            curModel.source = ""
            return
        }
        prevModel.source = curModel.source
        curModel.source = modelSource
        modelFade.restart()
    }

    Component.onCompleted: {
        if (platformSource) {
            curPlatform.source = platformSource
        }
        if (modelSource) {
            curModel.source = modelSource
        }
    }
}
