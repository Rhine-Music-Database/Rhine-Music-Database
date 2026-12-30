pragma ComponentBehavior: Bound
import QtQuick

// 引导页顶部导航：分段步骤条、品牌标识与页码。
Item {
    id: header

    required property var tokens
    property string brand: ""
    property int step: 0
    property int totalSteps: 5

    implicitHeight: 34

    Row {
        id: progressRow
        width: parent.width
        spacing: 6

        Repeater {
            model: Math.max(1, header.totalSteps)

            Rectangle {
                required property int index
                width: (progressRow.width - (header.totalSteps - 1) * progressRow.spacing) /
                       Math.max(1, header.totalSteps)
                height: 3
                radius: 1.5
                color: index <= header.step ? header.tokens.progressActive : header.tokens.progressInactive
            }
        }
    }

    Text {
        anchors.left: parent.left
        anchors.top: progressRow.bottom
        anchors.topMargin: 10
        text: header.brand
        color: header.tokens.brandText
        font.pixelSize: 12
        font.letterSpacing: 1.4
        font.weight: Font.DemiBold
        textFormat: Text.PlainText
    }

    Text {
        anchors.right: parent.right
        anchors.top: progressRow.bottom
        anchors.topMargin: 10
        text: "0" + (header.step + 1) + " / 0" + Math.max(1, header.totalSteps)
        color: header.tokens.counterText
        font.pixelSize: 12
        font.letterSpacing: 0.8
        font.weight: Font.Medium
        textFormat: Text.PlainText
    }
}
