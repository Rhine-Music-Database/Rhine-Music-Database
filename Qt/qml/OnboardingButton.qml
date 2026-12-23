pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

// 引导页统一圆角按钮：支持 primary / secondary / subtle 三种视觉层级及加载态。
Controls.AbstractButton {
    id: btn

    required property var tokens
    property string variant: "secondary"
    property bool selected: false
    property bool loading: false
    property string detail: ""
    property real scaleText: 1

    hoverEnabled: true
    padding: 0
    implicitHeight: Math.max(tokens.buttonHeight, labelRow.implicitHeight + 20)
    Accessible.name: text + (selected ? "，已选择" : "")

    background: Rectangle {
        radius: btn.tokens.buttonRadius
        color: {
            if (btn.variant === "primary") {
                if (btn.down) {
                    return btn.tokens.primaryBgPressed
                }
                if (btn.hovered) {
                    return btn.tokens.primaryBgHover
                }
                return btn.tokens.primaryBg
            }
            if (btn.variant === "subtle") {
                if (btn.down || btn.hovered) {
                    return btn.tokens.subtleBgHover
                }
                return btn.tokens.subtleBg
            }
            if (btn.selected || btn.down || btn.hovered) {
                return btn.tokens.secondaryBgHover
            }
            return btn.tokens.secondaryBg
        }
        border.width: {
            if (btn.visualFocus) {
                return 2
            }
            if (btn.variant === "primary") {
                return 0
            }
            return 1
        }
        border.color: {
            if (btn.visualFocus) {
                return btn.tokens.focusRing
            }
            if (btn.variant === "subtle") {
                return btn.tokens.subtleBorder
            }
            if (btn.selected) {
                return btn.tokens.cardBorderSelected
            }
            return btn.tokens.secondaryBorder
        }
        opacity: btn.enabled ? 1 : 0.6

        Behavior on color {
            ColorAnimation {
                duration: btn.tokens.hoverDuration
                easing.type: Easing.InOutQuad
            }
        }
        Behavior on border.color {
            ColorAnimation {
                duration: btn.tokens.hoverDuration
                easing.type: Easing.InOutQuad
            }
        }
    }

    contentItem: Item {
        implicitHeight: labelRow.implicitHeight

        Row {
            id: labelRow
            anchors.centerIn: parent
            spacing: 8

            // 轻量加载指示器：无需依赖 Qt Quick Controls 外部样式资源。
            Canvas {
                id: spinner
                visible: btn.loading
                width: 16
                height: 16
                anchors.verticalCenter: parent.verticalCenter
                property color ringColor: btn.variant === "primary"
                    ? btn.tokens.primaryText
                    : btn.tokens.textPrimary

                onRingColorChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    ctx.strokeStyle = ringColor
                    ctx.lineWidth = 2.0
                    ctx.lineCap = "round"
                    ctx.beginPath()
                    ctx.arc(8, 8, 6, 0, Math.PI * 1.45)
                    ctx.stroke()
                }

                RotationAnimation on rotation {
                    running: btn.loading && btn.visible && !btn.tokens.reduced
                    from: 0
                    to: 360
                    duration: 900
                    loops: Animation.Infinite
                }
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: btn.text
                color: {
                    if (btn.variant === "primary") {
                        return btn.tokens.primaryText
                    }
                    if (btn.variant === "subtle") {
                        return btn.tokens.subtleText
                    }
                    return btn.tokens.textPrimary
                }
                font.pixelSize: 15 * btn.scaleText
                font.weight: btn.variant === "primary" ? Font.Bold : Font.DemiBold
                textFormat: Text.PlainText
            }
        }
    }
}
