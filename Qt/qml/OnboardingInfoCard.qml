pragma ComponentBehavior: Bound
import QtQuick

// 引导页圆角毛玻璃信息/警示卡片：左侧线性图标，右侧双行文案。
Rectangle {
    id: card

    required property var tokens
    property string iconName: "warning"
    property string title: ""
    property string description: ""
    property real scaleText: 1

    width: parent ? parent.width : 0
    radius: tokens.cardRadius
    color: tokens.cardFill
    border.width: 1
    border.color: tokens.cardBorder
    implicitHeight: contentRow.implicitHeight + tokens.cardPaddingV * 2

    Row {
        id: contentRow
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: card.tokens.cardPaddingH
        anchors.rightMargin: card.tokens.cardPaddingH
        spacing: 14

        OnboardingIcon {
            id: cardIcon
            width: 22
            height: 22
            y: Math.max(0, (textColumn.implicitHeight - height) / 2)
            name: card.iconName
            tint: card.tokens.textPrimary
            strokeWidth: 1.9
        }

        Column {
            id: textColumn
            width: Math.max(0, contentRow.width - cardIcon.width - contentRow.spacing)
            spacing: 4

            Text {
                width: parent.width
                visible: !!card.title
                text: card.title
                color: card.tokens.textPrimary
                font.pixelSize: 15 * card.scaleText
                font.weight: Font.Bold
                lineHeight: 1.24
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            Text {
                width: parent.width
                visible: !!card.description
                text: card.description
                color: card.tokens.textSecondary
                font.pixelSize: 13 * card.scaleText
                lineHeight: 1.32
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
    }
}
