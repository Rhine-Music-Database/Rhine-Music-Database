#include "WindowsTaskbar.h"
#include "AppIdentity.h"
#include "Engine.h"
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QScopedValueRollback>
#include <QThread>
#include <QWindow>
#include <functional>

namespace {
QString caption(HWND window) {
    wchar_t title[512]{};
    return QString::fromWCharArray(title, GetWindowTextW(window, title, 512));
}

bool waitFor(const std::function<bool()> &ready) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < 5000) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    return ready();
}
}

/** 在交互桌面验证真实 Explorer 通知与 COM 注册，不创建 Vulkan 设备或访问音乐账号。 */
bool runWindowsTaskbarChecks(Engine &engine) {
    QGuiApplication::setQuitOnLastWindowClosed(false);
    bool passed = true;
    const auto check = [&](bool value, const char *message) {
        qInfo() << (value ? "PASS:" : "FAIL:") << message;
        passed = passed && value;
    };
    WindowsTaskbar taskbar(&engine);
    QWindow window;
    window.setTitle(QStringLiteral("Rhine taskbar regression"));
    window.setFlags(Qt::Window | Qt::FramelessWindowHint);
    window.resize(480, 320);
    engine.setWindow(&window);
    window.show();
    check(waitFor([&] { return taskbar.m_readyWindows.contains(quintptr(window.winId())); }),
          "readiness arrives before window binding");
    taskbar.bindWindow(&window);
    check(waitFor([&] { return taskbar.m_taskbar && taskbar.m_buttonsAdded; }),
          "late binding registers real thumbnail buttons");
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    const auto tab = taskbar.m_previewHandle;
    check(tab && tab != hwnd && taskbar.toolbarHandle() == tab && GetWindow(tab, GW_OWNER) == hwnd &&
              !IsWindowVisible(tab) && (GetWindowLongPtrW(tab, GWL_EXSTYLE) & WS_EX_TOOLWINDOW),
          "taskbar cover and buttons use a hidden owned tab");
    {
        QScopedValueRollback<bool> preferences(engine.host.offline, false);
        check(engine.host.preference("taskbar-title").isEmpty(),
              "taskbar test starts with an empty preference");
        const auto appCaption = caption(hwnd);
        const auto tabCaption = caption(tab);
        const auto softwareSuffix = QStringLiteral(" - ") + QString::fromLatin1(AppIdentity::DisplayName);
        const auto trackTitle = QStringLiteral("测试歌曲 - 测试歌手") + softwareSuffix;
        auto &player = engine.app->music.player;
        player.current = {
            {"kind", "song"}, {"title", QStringLiteral("测试歌曲")}, {"artist", QStringLiteral("测试歌手")}};
        emit player.changed();
        check(caption(hwnd) == trackTitle && caption(tab) == trackTitle,
              "track title with the application name is selected by default");

        engine.app->hud.action("setting:taskbar-title:app");
        check(caption(hwnd) == appCaption && caption(tab) == tabCaption &&
                  engine.host.preference("taskbar-title") == "app",
              "selecting the application title takes effect during playback");
        engine.app->hud.action("setting:taskbar-title:track");
        check(caption(hwnd) == trackTitle && caption(tab) == trackTitle &&
                  engine.host.preference("taskbar-title") == "track",
              "track title updates the native taskbar captions and saves the preference");

        player.current = {{"kind", "song"}, {"title", QStringLiteral("另一首歌")}};
        emit player.changed();
        check(caption(hwnd) == QStringLiteral("另一首歌") + softwareSuffix && caption(tab) == caption(hwnd),
              "track changes update both captions and omit missing artist metadata");
        player.current = {};
        emit player.changed();
        check(caption(hwnd) == appCaption && caption(tab) == tabCaption,
              "clearing playback restores the original captions");
    }
    MSG preview{};
    preview.hwnd = hwnd;
    qintptr result = 0;
    preview.message = WM_DWMSENDICONICTHUMBNAIL;
    preview.lParam = MAKELPARAM(160, 240);
    check(!taskbar.nativeEventFilter({}, &preview, &result), "DWM owns the window thumbnail");
    preview.message = WM_DWMSENDICONICLIVEPREVIEWBITMAP;
    check(!taskbar.nativeEventFilter({}, &preview, &result), "DWM owns the live window preview");
    if (tab) {
        preview.hwnd = tab;
        preview.message = WM_DWMSENDICONICTHUMBNAIL;
        check(taskbar.nativeEventFilter({}, &preview, &result), "taskbar tab supplies its own thumbnail");
        taskbar.m_previewCover = QImage(24, 16, QImage::Format_RGB32);
        taskbar.m_previewCover.fill(Qt::red);
        const auto cover = taskbar.previewImage({180, 120});
        check(cover.size() == QSize(120, 120) && cover.pixelColor(60, 60) == QColor(Qt::red) &&
                  cover.pixelColor(60, 0) == QColor(30, 30, 30),
              "thumbnail contains the album cover with its aspect ratio");
    }
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    check((style & WS_CAPTION) == WS_CAPTION && (style & WS_THICKFRAME),
          "frameless window retains FancyZones eligibility styles");
    const auto scale = window.devicePixelRatio();
    POINT titlePoint{qRound(20 * scale), qRound(16 * scale)};
    ClientToScreen(hwnd, &titlePoint);
    check(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(titlePoint.x, titlePoint.y)) == HTCAPTION,
          "custom title bar uses native window movement");
    const auto handle = window.winId();
    engine.toggleFullscreen();
    check(waitFor([&] {
              RECT client{};
              MONITORINFO monitor{sizeof(MONITORINFO)};
              return window.visibility() == QWindow::FullScreen && GetClientRect(hwnd, &client) &&
                     GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) &&
                     client.right - client.left == monitor.rcMonitor.right - monitor.rcMonitor.left &&
                     client.bottom - client.top == monitor.rcMonitor.bottom - monitor.rcMonitor.top;
          }),
          "fullscreen uses the requested target state for the client area");
    engine.toggleFullscreen();
    check(waitFor([&] { return !engine.nativeFullscreenRequested(); }),
          "leaving fullscreen clears the requested target state");
    MONITORINFO monitor{sizeof(MONITORINFO)};
    check(GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor),
          "fullscreen regression resolves the active monitor");
    NCCALCSIZE_PARAMS params{};
    params.rgrc[0] = monitor.rcWork;
    MSG calculate{};
    calculate.hwnd = hwnd;
    calculate.message = WM_NCCALCSIZE;
    calculate.wParam = TRUE;
    calculate.lParam = reinterpret_cast<LPARAM>(&params);
    qintptr calculateResult = 0;
    check(taskbar.nativeEventFilter({}, &calculate, &calculateResult) && calculateResult == 0 &&
              params.rgrc[0].bottom == monitor.rcWork.bottom,
          "stale fullscreen visibility cannot turn a restored client area into the whole monitor");
    window.hide();
    window.show();
    check(waitFor([&] { return window.isExposed(); }), "window restores after hiding");
    check(window.winId() == handle && taskbar.m_buttonsAdded,
          "restoration preserves the handle and registered buttons");
    window.destroy();
    check(!window.handle() && !taskbar.m_handle && !taskbar.m_previewHandle && !IsWindow(tab) &&
              !taskbar.m_buttonsAdded,
          "native destruction clears registration without recreating a window");
    window.show();
    check(waitFor([&] {
              return taskbar.m_handle == reinterpret_cast<HWND>(window.winId()) && taskbar.m_taskbar &&
                     taskbar.m_previewHandle && taskbar.m_buttonsAdded;
          }),
          "new native handle registers thumbnail buttons");
    taskbar.bindWindow(nullptr);
    window.hide();
    return passed;
}
