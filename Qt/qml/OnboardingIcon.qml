pragma ComponentBehavior: Bound
import QtQuick

// 引导页统一线性矢量图标，使用 Canvas 绘制以兼容软件渲染与任意缩放倍率。
Canvas {
    id: icon

    property string name: "disc"
    property color tint: "#FFFFFF"
    property real strokeWidth: 1.8

    implicitWidth: 22
    implicitHeight: 22
    antialiasing: true

    onNameChanged: requestPaint()
    onTintChanged: requestPaint()
    onStrokeWidthChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        if (width <= 0 || height <= 0) {
            return
        }

        // 所有图标按 24x24 视图框定义，再等比缩放到当前尺寸。
        const scale = Math.min(width, height) / 24
        ctx.save()
        ctx.scale(scale, scale)
        ctx.strokeStyle = tint
        ctx.fillStyle = tint
        ctx.lineWidth = strokeWidth
        ctx.lineCap = "round"
        ctx.lineJoin = "round"

        if (name === "music") {
            ctx.beginPath()
            ctx.moveTo(9.5, 17.5)
            ctx.lineTo(9.5, 6.2)
            ctx.lineTo(18.5, 4.5)
            ctx.lineTo(18.5, 15.8)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(7.2, 17.6, 2.3, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.arc(16.2, 15.9, 2.3, 0, Math.PI * 2)
            ctx.fill()
        } else if (name === "warning") {
            ctx.beginPath()
            ctx.moveTo(12, 3.6)
            ctx.lineTo(21.0, 19.6)
            ctx.lineTo(3.0, 19.6)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(12, 9.2)
            ctx.lineTo(12, 14.0)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(12, 16.9, 1.05, 0, Math.PI * 2)
            ctx.fill()
        } else if (name === "shield-info") {
            ctx.beginPath()
            ctx.moveTo(12, 3.0)
            ctx.lineTo(19.2, 5.8)
            ctx.lineTo(19.2, 11.4)
            ctx.bezierCurveTo(19.2, 16.0, 15.9, 19.6, 12, 21.0)
            ctx.bezierCurveTo(8.1, 19.6, 4.8, 16.0, 4.8, 11.4)
            ctx.lineTo(4.8, 5.8)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(12, 8.6, 1.0, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.moveTo(12, 11.8)
            ctx.lineTo(12, 16.4)
            ctx.stroke()
        } else if (name === "shield") {
            ctx.beginPath()
            ctx.moveTo(12, 3.0)
            ctx.lineTo(19.2, 5.8)
            ctx.lineTo(19.2, 11.4)
            ctx.bezierCurveTo(19.2, 16.0, 15.9, 19.6, 12, 21.0)
            ctx.bezierCurveTo(8.1, 19.6, 4.8, 16.0, 4.8, 11.4)
            ctx.lineTo(4.8, 5.8)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(8.7, 12.1)
            ctx.lineTo(11.1, 14.5)
            ctx.lineTo(15.6, 9.6)
            ctx.stroke()
        } else if (name === "disc") {
            ctx.beginPath()
            ctx.arc(12, 12, 8.6, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(12, 12, 2.7, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(12, 12, 5.6, -0.9, -0.15)
            ctx.stroke()
        } else if (name === "sliders") {
            ctx.beginPath()
            ctx.moveTo(4, 7)
            ctx.lineTo(20, 7)
            ctx.moveTo(4, 12)
            ctx.lineTo(20, 12)
            ctx.moveTo(4, 17)
            ctx.lineTo(20, 17)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(9, 7, 2.1, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.arc(15, 12, 2.1, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.arc(10.5, 17, 2.1, 0, Math.PI * 2)
            ctx.fill()
        } else if (name === "palette") {
            ctx.beginPath()
            ctx.arc(12, 12, 8.6, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(8.8, 9.8, 1.3, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.arc(12.2, 7.6, 1.3, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.arc(15.6, 10.2, 1.3, 0, Math.PI * 2)
            ctx.fill()
            ctx.beginPath()
            ctx.arc(14.0, 15.2, 1.8, 0, Math.PI * 2)
            ctx.stroke()
        } else if (name === "play") {
            ctx.beginPath()
            ctx.arc(12, 12, 8.6, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(10.2, 8.6)
            ctx.lineTo(16.0, 12.0)
            ctx.lineTo(10.2, 15.4)
            ctx.closePath()
            ctx.fill()
        } else if (name === "compass") {
            ctx.beginPath()
            ctx.arc(12, 12, 8.6, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(15.6, 8.4)
            ctx.lineTo(13.2, 13.2)
            ctx.lineTo(8.4, 15.6)
            ctx.lineTo(10.8, 10.8)
            ctx.closePath()
            ctx.stroke()
        } else if (name === "check") {
            ctx.beginPath()
            ctx.moveTo(5.6, 12.6)
            ctx.lineTo(10.0, 17.0)
            ctx.lineTo(18.6, 7.8)
            ctx.stroke()
        } else if (name === "exclamation") {
            ctx.beginPath()
            ctx.moveTo(12, 5.2)
            ctx.lineTo(12, 13.8)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(12, 17.8, 1.35, 0, Math.PI * 2)
            ctx.fill()
        } else if (name === "refresh") {
            ctx.beginPath()
            ctx.arc(12, 12, 7.4, 0.35, Math.PI * 1.85)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(16.8, 5.0)
            ctx.lineTo(18.8, 8.7)
            ctx.lineTo(14.8, 9.2)
            ctx.stroke()
        } else if (name === "sparkle") {
            ctx.beginPath()
            ctx.moveTo(12, 3.8)
            ctx.lineTo(14.1, 9.9)
            ctx.lineTo(20.2, 12)
            ctx.lineTo(14.1, 14.1)
            ctx.lineTo(12, 20.2)
            ctx.lineTo(9.9, 14.1)
            ctx.lineTo(3.8, 12)
            ctx.lineTo(9.9, 9.9)
            ctx.closePath()
            ctx.stroke()
        } else {
            ctx.beginPath()
            ctx.arc(12, 12, 7.6, 0, Math.PI * 2)
            ctx.stroke()
        }

        ctx.restore()
    }
}
