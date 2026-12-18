#pragma once
#include <QRectF>
#include <QRegion>

namespace DesktopLyrics {

// 悬浮歌词窗口的输入区域有三种状态，不能用一个空 QRegion 表示：
// 空区域在 X11/Wayland 上等于“恢复整窗可点”，而锁定态需要的是相反语义。
struct InputRegion {
    QRegion region;
    bool full = false;        // 不设遮罩：整窗接收鼠标（解锁拖拽）
    bool passthrough = false; // 空遮罩：整窗穿透鼠标（锁定但还没有锁按钮几何）
};

inline InputRegion inputRegionFor(bool locked, const QRectF &lockButton) {
    if (!locked) {
        return {QRegion(), true, false};
    }
    if (lockButton.isEmpty()) {
        return {QRegion(), false, true};
    }
    // 锁定态只让锁图标接收鼠标，歌词正文与下方窗口照常交互。
    return {QRegion(lockButton.toRect()), false, false};
}

} // namespace DesktopLyrics
