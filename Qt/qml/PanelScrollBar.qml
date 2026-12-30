import QtQuick
import QtQuick.Controls.Basic

// 加宽透明命中区，滑块本身保持细窄。位置、抓取与视口同步由 Qt 维护。
ScrollBar {
    id: bar
    policy: ScrollBar.AsNeeded
    visible: size > 0 && size < 1 && height > 0
    interactive: true
    implicitWidth: 12
    padding: 0
    minimumSize: height > 0 ? Math.min(1, 30 / height) : 0
    background: Rectangle {
        implicitWidth: 12
        color: "transparent"
        Rectangle {
            anchors.centerIn: parent
            width: 3
            height: parent.height
            color: "#20808080"
        }
    }
    contentItem: Item {
        implicitWidth: 12
        implicitHeight: 30
        Rectangle {
            anchors.centerIn: parent
            width: bar.pressed || bar.hovered ? 5 : 3
            height: parent.height
            radius: width / 2
            color: "#888e8b"
            opacity: bar.active || bar.hovered ? 1 : 0.72
        }
    }
}
