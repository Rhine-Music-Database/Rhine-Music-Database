pragma ComponentBehavior: Bound
import QtQuick

// 顶部圆角胶囊状态标签：半透明填充、细描边、线性图标与简短中文文案。
Rectangle {
    id: badge

    required property var tokens
    property string text: ""
    property string iconName: "disc"
    property real scaleText: 1

    radius: height / 2
    color: tokens.badgeFill
    border.width: 1
    border.color: tokens.badgeBorder
    implicitWidth: contentRow.implicitWidth + 24
    implicitHeight: Math.max(28, contentRow.implicitHeight + 10)

    Row {
        id: contentRow
        anchors.centerIn: parent
        spacing: 6

        OnboardingIcon {
            width: 14
            height: 14
            anchors.verticalCenter: parent.verticalCenter
            name: badge.iconName
            tint: badge.tokens.textPrimary
            strokeWidth: 2.0
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: badge.text
            color: badge.tokens.textPrimary
            font.pixelSize: 12 * badge.scaleText
            font.weight: Font.DemiBold
            textFormat: Text.PlainText
        }
    }
}
