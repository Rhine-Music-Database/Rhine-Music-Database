pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Controls

// 引导页圆角半透明选项/开关卡片，兼容原有 text / detail / selected 接口。
Controls.AbstractButton {
    id: option

    required property var tokens
    property bool selected: false
    property string detail: ""
    property string iconName: ""
    property string indicatorType: "check"
    property bool centered: false
    property real scaleText: 1

    width: parent ? parent.width : 0
    hoverEnabled: true
    padding: 0
    implicitHeight: Math.max(52, innerRow.implicitHeight + tokens.cardPaddingV * 2)
    Accessible.name: text + (selected ? "，已选择" : "") + (detail ? " " + detail : "")

    background: Rectangle {
        radius: option.tokens.cardRadius
        color: {
            if (option.down) {
                return option.tokens.cardFillSelected
            }
            if (option.selected) {
                return option.tokens.cardFillSelected
            }
            if (option.hovered) {
                return option.tokens.cardFillHover
            }
            return option.tokens.cardFill
        }
        border.width: option.visualFocus ? 2 : 1
        border.color: {
            if (option.visualFocus) {
                return option.tokens.focusRing
            }
            if (option.selected) {
                return option.tokens.cardBorderSelected
            }
            return option.tokens.cardBorder
        }
        opacity: option.enabled ? 1 : 0.62

        Behavior on color {
            ColorAnimation {
                duration: option.tokens.hoverDuration
                easing.type: Easing.InOutQuad
            }
        }
        Behavior on border.color {
            ColorAnimation {
                duration: option.tokens.hoverDuration
                easing.type: Easing.InOutQuad
            }
        }
    }

    contentItem: Item {
        implicitHeight: innerRow.implicitHeight

        Row {
            id: innerRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: option.tokens.cardPaddingH
            anchors.rightMargin: option.tokens.cardPaddingH
            spacing: 12
            opacity: option.enabled ? 1 : 0.72

            OnboardingIcon {
                id: leadingIcon
                visible: !!option.iconName
                width: 22
                height: 22
                anchors.verticalCenter: parent.verticalCenter
                name: option.iconName || "disc"
                tint: option.tokens.textPrimary
                strokeWidth: 1.85
            }

            Column {
                id: copyColumn
                readonly property real leadingSpace: leadingIcon.visible
                    ? (leadingIcon.width + innerRow.spacing)
                    : 0
                readonly property real trailingSpace: trailingIndicator.visible
                    ? (trailingIndicator.width + innerRow.spacing)
                    : 0
                width: Math.max(0, innerRow.width - leadingSpace - trailingSpace)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Text {
                    width: parent.width
                    text: option.text
                    color: option.tokens.textPrimary
                    font.pixelSize: 15 * option.scaleText
                    font.weight: Font.DemiBold
                    lineHeight: 1.24
                    wrapMode: Text.Wrap
                    horizontalAlignment: option.centered ? Text.AlignHCenter : Text.AlignLeft
                    textFormat: Text.PlainText
                }

                Text {
                    width: parent.width
                    visible: !!option.detail
                    text: option.detail
                    color: option.tokens.textSecondary
                    font.pixelSize: 13 * option.scaleText
                    lineHeight: 1.28
                    wrapMode: Text.Wrap
                    horizontalAlignment: option.centered ? Text.AlignHCenter : Text.AlignLeft
                    textFormat: Text.PlainText
                }
            }

            Item {
                id: trailingIndicator
                visible: option.indicatorType !== "none"
                width: option.indicatorType === "toggle" ? 42 : 22
                height: 24
                anchors.verticalCenter: parent.verticalCenter

                // 圆形勾选指示器
                Rectangle {
                    visible: option.indicatorType === "check"
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    radius: 10
                    color: option.selected ? option.tokens.textPrimary : "transparent"
                    border.width: option.selected ? 0 : 1.5
                    border.color: Qt.rgba(1, 1, 1, 0.42)

                    OnboardingIcon {
                        visible: option.selected
                        anchors.centerIn: parent
                        width: 12
                        height: 12
                        name: "check"
                        tint: option.tokens.primaryText
                        strokeWidth: 2.6
                    }
                }

                // 拨动开关指示器（用于诊断数据等布尔开关项）
                Rectangle {
                    visible: option.indicatorType === "toggle"
                    anchors.centerIn: parent
                    width: 42
                    height: 24
                    radius: 12
                    color: option.selected ? option.tokens.badgeSuccessBg : Qt.rgba(1, 1, 1, 0.18)
                    border.width: 1
                    border.color: option.selected ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(1, 1, 1, 0.24)

                    Behavior on color {
                        ColorAnimation {
                            duration: option.tokens.hoverDuration
                            easing.type: Easing.InOutQuad
                        }
                    }

                    Rectangle {
                        width: 18
                        height: 18
                        radius: 9
                        y: 2
                        x: option.selected ? 21 : 2
                        color: "#FFFFFF"

                        Behavior on x {
                            NumberAnimation {
                                duration: option.tokens.hoverDuration
                                easing.type: Easing.OutCubic
                            }
                        }
                    }
                }
            }
        }
    }
}
