pragma ComponentBehavior: Bound
import QtQuick

// 引导页统一设计令牌：根据当前是否处于 Apple Music 无订阅警示态平滑过渡配色。
QtObject {
    id: tokens

    property bool warning: false
    property bool reduced: false

    readonly property int themeDuration: reduced ? 0 : 400
    readonly property int hoverDuration: reduced ? 0 : 160

    // 几何与间距常量
    readonly property real cardRadius: 13
    readonly property real cardSpacing: 12
    readonly property real cardPaddingH: 18
    readonly property real cardPaddingV: 13
    readonly property real buttonRadius: 11
    readonly property real buttonHeight: 46

    // 氛围背景渐变色阶
    property color bgTop: warning ? "#FA243C" : "#141D33"
    property color bgMid: warning ? "#DC1930" : "#0E1526"
    property color bgBottom: warning ? "#B50E22" : "#090D18"

    // 顶部进度导航
    property color progressActive: "#FFFFFF"
    property color progressInactive: warning ? Qt.rgba(1, 1, 1, 0.34) : Qt.rgba(1, 1, 1, 0.24)
    property color brandText: warning ? Qt.rgba(1, 1, 1, 0.92) : Qt.rgba(1, 1, 1, 0.88)
    property color counterText: warning ? Qt.rgba(1, 1, 1, 0.78) : Qt.rgba(1, 1, 1, 0.65)

    // 文字层级
    property color textPrimary: "#FFFFFF"
    property color textSecondary: warning ? Qt.rgba(1, 1, 1, 0.84) : Qt.rgba(1, 1, 1, 0.72)
    property color textMuted: warning ? Qt.rgba(1, 1, 1, 0.70) : Qt.rgba(1, 1, 1, 0.56)

    // 顶部状态胶囊
    property color badgeFill: warning ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(1, 1, 1, 0.10)
    property color badgeBorder: warning ? Qt.rgba(1, 1, 1, 0.30) : Qt.rgba(1, 1, 1, 0.18)

    // 毛玻璃卡片
    property color cardFill: warning ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.06)
    property color cardFillHover: warning ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(1, 1, 1, 0.10)
    property color cardFillSelected: warning ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(1, 1, 1, 0.13)
    property color cardBorder: warning ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(1, 1, 1, 0.12)
    property color cardBorderSelected: warning ? Qt.rgba(1, 1, 1, 0.45) : Qt.rgba(1, 1, 1, 0.36)

    // 按钮层级
    property color primaryBg: "#FFFFFF"
    property color primaryBgHover: "#F1F4F9"
    property color primaryBgPressed: "#E1E6F0"
    property color primaryText: warning ? "#D9162D" : "#0B1020"

    property color secondaryBg: warning ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(1, 1, 1, 0.09)
    property color secondaryBgHover: warning ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(1, 1, 1, 0.15)
    property color secondaryBorder: warning ? Qt.rgba(1, 1, 1, 0.34) : Qt.rgba(1, 1, 1, 0.22)

    property color subtleBg: warning ? Qt.rgba(0, 0, 0, 0.15) : Qt.rgba(1, 1, 1, 0.07)
    property color subtleBgHover: warning ? Qt.rgba(0, 0, 0, 0.24) : Qt.rgba(1, 1, 1, 0.13)
    property color subtleBorder: warning ? Qt.rgba(1, 1, 1, 0.20) : Qt.rgba(1, 1, 1, 0.14)
    property color subtleText: Qt.rgba(1, 1, 1, 0.90)

    // 语义强调色
    property color badgeAlertBg: "#E61E36"
    property color badgeSuccessBg: "#28A745"
    property color focusRing: Qt.rgba(1, 1, 1, 0.78)

    Behavior on bgTop {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on bgMid {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on bgBottom {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on progressInactive {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on brandText {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on counterText {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on textSecondary {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on textMuted {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on badgeFill {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on badgeBorder {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on cardFill {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on cardFillHover {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on cardFillSelected {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on cardBorder {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on cardBorderSelected {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on primaryText {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on secondaryBg {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on secondaryBgHover {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on secondaryBorder {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on subtleBg {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on subtleBgHover {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
    Behavior on subtleBorder {
        ColorAnimation {
            duration: tokens.themeDuration
            easing.type: Easing.InOutQuad
        }
    }
}
