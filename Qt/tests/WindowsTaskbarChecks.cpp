#include "WindowsTaskbar.h"
#include "AppIdentity.h"
#include "Engine.h"
#include "WindowsWindowSize.h"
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
    window.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                    Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    window.resize(480, 320);

    // 主程序在窗口显示前绑定，让任务栏样式在 Explorer 创建按钮前就生效。
    engine.setWindow(&window);
    window.show();
    check(waitFor([&] { return taskbar.m_readyWindows.contains(quintptr(window.winId())); }),
          "readiness arrives before window binding");

    // 主程序在窗口显示前绑定，让任务栏样式在 Explorer 创建按钮前就生效。

    taskbar.bindWindow(&window);
    window.show();
    const auto ensureTaskbarReady = [&](QWindow &target) {
        if (waitFor([&] { return taskbar.m_readyWindows.contains(quintptr(target.winId())); })) {
            return true;
        }
        // 远程/自动化桌面可能不向普通窗口投递该消息，但仍可验证后续真实 COM 注册。
        MSG created{};
        created.hwnd = reinterpret_cast<HWND>(target.winId());
        created.message = taskbar.m_createdMessage;
        qintptr result = 0;
        taskbar.nativeEventFilter({}, &created, &result);
        return waitFor([&] { return taskbar.m_readyWindows.contains(quintptr(target.winId())); });
    };
    check(ensureTaskbarReady(window), "pre-bound frameless window records taskbar readiness");
    check(waitFor([&] { return taskbar.m_taskbar && taskbar.m_buttonsAdded; }),
          "native taskbar accepts thumbnail buttons");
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
        player.state = {{"playing", true}, {"position", 45000}, {"duration", 180000}};
        emit player.changed();
        check(caption(hwnd) == trackTitle && caption(tab) == trackTitle,
              "track title with the application name is selected by default");
        check(taskbar.m_previewTitle == QStringLiteral("测试歌曲") &&
                  taskbar.m_previewArtist == QStringLiteral("测试歌手") &&
                  taskbar.m_previewPositionMs == 45000 && taskbar.m_previewDurationMs == 180000 &&
                  taskbar.m_previewPlaying,
              "native preview receives title, artist, playback time and state");
        const auto previewRefreshes = taskbar.m_previewRefreshCount;
        const auto tooltipRefreshes = taskbar.m_tooltipRefreshCount;
        for (const int position : {45100, 45250, 45999}) {
            player.state["position"] = position;
            emit player.changed();
        }
        check(taskbar.m_previewRefreshCount == previewRefreshes &&
                  taskbar.m_tooltipRefreshCount == tooltipRefreshes,
              "sub-second playback updates avoid redundant native taskbar refreshes");
        player.state["position"] = 46000;
        emit player.changed();
        check(taskbar.m_previewRefreshCount == previewRefreshes + 1,
              "thumbnail refresh is coalesced to displayed seconds");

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
        check(cover.size() == QSize(120, 120) && cover.pixelColor(60, 30) == QColor(Qt::red) &&
                  cover.pixelColor(60, 112).lightness() < 120,
              "thumbnail renders an edge-to-edge cover and a dark information panel");
        const auto bounded = taskbar.previewImage({4096, 4096});
        check(bounded.size() == QSize(512, 512), "thumbnail rendering remains bounded at 512px");
    }
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    check((style & WS_CAPTION) == WS_CAPTION && (style & WS_THICKFRAME),
          "frameless window retains FancyZones eligibility styles");

    const auto titleHit = [&] {
        const auto dpr = window.devicePixelRatio();
        POINT point{qRound(20 * dpr), qRound(16 * dpr)};
        ClientToScreen(hwnd, &point);
        return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y));
    };
    check(titleHit() == HTCAPTION, "custom title bar uses native window movement");

    const auto normalGeometry = window.geometry();
    MONITORINFO monitor{sizeof(MONITORINFO)};
    const bool knownMonitor = GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
    check(knownMonitor, "fullscreen regression resolves the active monitor");
    if (knownMonitor) {
        const auto clientMatches = [&](const RECT &expected) {
            RECT client{};
            return GetClientRect(hwnd, &client) && client.right == expected.right - expected.left &&
                   client.bottom == expected.bottom - expected.top &&
                   WindowsWindowSize::logicalClientSize(window) == window.size();
        };
        for (const bool maximized : {false, true}) {
            if (maximized) {
                window.showMaximized();
                check(waitFor([&] { return IsZoomed(hwnd) && clientMatches(monitor.rcWork); }),
                      "maximized client area excludes the taskbar");
            }
            engine.toggleFullscreen();
            check(waitFor([&] {
                      return engine.nativeFullscreenRequested() && clientMatches(monitor.rcMonitor);
                  }),
                  maximized ? "fullscreen from maximized covers the monitor"
                            : "fullscreen from a normal window covers the monitor");
            check(titleHit() != HTCAPTION, "fullscreen client area does not act as a title bar");
            engine.toggleFullscreen();
            check(waitFor([&] {
                      if (engine.nativeFullscreenRequested()) {
                          return false;
                      }
                      if (maximized) {
                          return IsZoomed(hwnd) && clientMatches(monitor.rcWork);
                      }
                      return window.geometry() == normalGeometry &&
                             WindowsWindowSize::logicalClientSize(window) == normalGeometry.size();
                  }),
                  maximized ? "exiting fullscreen restores the maximized client area"
                            : "exiting fullscreen restores the normal client area");
            check(titleHit() == HTCAPTION, "exiting fullscreen restores title bar hit testing");
        }
        window.showNormal();
    }

    const auto handle = window.winId();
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
    QWindow lateWindow;
    lateWindow.setTitle(QStringLiteral("Rhine late taskbar binding"));
    lateWindow.setFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                        Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    lateWindow.resize(320, 240);
    lateWindow.show();
    check(ensureTaskbarReady(lateWindow), "normal window records taskbar readiness");
    taskbar.bindWindow(&lateWindow);
    check(waitFor([&] {
              return taskbar.m_handle == reinterpret_cast<HWND>(lateWindow.winId()) && taskbar.m_taskbar &&
                     taskbar.m_buttonsAdded;
          }),
          "late binding reuses an existing taskbar button");
    taskbar.bindWindow(nullptr);

    engine.setWindow(nullptr);

    lateWindow.hide();
    window.hide();
    return passed;
}
