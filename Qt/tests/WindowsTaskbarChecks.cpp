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
#include <dwmapi.h>
#include <functional>
#include <vector>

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
    std::vector<QString> activatedActions;
    taskbar.m_buttonAction = [&activatedActions](const QString &action) {
        activatedActions.push_back(action);
    };
    QWindow window;
    window.setTitle(QStringLiteral("Rhine taskbar regression"));
    window.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                    Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    window.resize(480, 320);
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
    check(taskbar.m_handle == hwnd && taskbar.m_previewConfigured,
          "custom preview and thumbnail controls share the real taskbar window");
    check(!taskbar.buttonFromId(WindowsTaskbar::FirstButtonId - 1) &&
              taskbar.buttonFromId(WindowsTaskbar::FirstButtonId) ==
                  WindowsTaskbar::ThumbnailButton::Previous &&
              taskbar.buttonFromId(taskbar.buttonId(WindowsTaskbar::ThumbnailButton::Like)) ==
                  WindowsTaskbar::ThumbnailButton::Like &&
              !taskbar.buttonFromId(taskbar.buttonId(WindowsTaskbar::ThumbnailButton::Like) + 1),
          "thumbnail button id mapping covers every valid boundary");
    {
        QScopedValueRollback<bool> preferences(engine.host.offline, false);
        check(engine.host.preference("taskbar-title").isEmpty(),
              "taskbar test starts with an empty preference");
        const auto appCaption = caption(hwnd);
        const auto softwareSuffix = QStringLiteral(" - ") + QString::fromLatin1(AppIdentity::DisplayName);
        const auto trackTitle = QStringLiteral("测试歌曲 - 测试歌手") + softwareSuffix;
        auto &player = engine.app->music.player;
        const QJsonObject firstTrack{{"kind", "song"},
                                     {"id", "taskbar-first"},
                                     {"key", "taskbar-first"},
                                     {"title", QStringLiteral("测试歌曲")},
                                     {"artist", QStringLiteral("测试歌手")}};
        const QJsonObject secondTrack{{"kind", "song"},
                                      {"id", "taskbar-second"},
                                      {"key", "taskbar-second"},
                                      {"title", QStringLiteral("下一首")},
                                      {"artist", QStringLiteral("测试歌手")}};
        player.current = firstTrack;
        player.queue.syncSnapshot({firstTrack, secondTrack}, 0);
        player.loading = false;
        player.failed = false;
        player.state = {{"playing", true},   {"requested", true},  {"buffering", false},
                        {"position", 45000}, {"duration", 180000}, {"error", ""}};
        emit player.changed();
        check(caption(hwnd) == trackTitle, "track title with the application name is selected by default");
        check(taskbar.m_previewTitle == QStringLiteral("测试歌曲") &&
                  taskbar.m_previewArtist == QStringLiteral("测试歌手") &&
                  taskbar.m_previewPositionMs == 45000 && taskbar.m_previewDurationMs == 180000 &&
                  taskbar.m_previewStatus == QStringLiteral("播放中"),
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
        check(caption(hwnd) == appCaption && engine.host.preference("taskbar-title") == "app",
              "selecting the application title takes effect during playback");
        engine.app->hud.action("setting:taskbar-title:track");
        check(caption(hwnd) == trackTitle && engine.host.preference("taskbar-title") == "track",
              "track title updates the native taskbar captions and saves the preference");

        player.current = {{"kind", "song"}, {"title", QStringLiteral("另一首歌")}};
        emit player.changed();
        check(caption(hwnd) == QStringLiteral("另一首歌") + softwareSuffix,
              "track changes update both captions and omit missing artist metadata");
        player.current = {};
        player.queue.clear();
        player.state = {{"playing", false}, {"requested", false}, {"buffering", false}, {"error", ""}};
        emit player.changed();
        check(caption(hwnd) == appCaption, "clearing playback restores the original caption");

        auto model = taskbar.thumbnailState();
        check(taskbar.playbackStatusLabel() == QString::fromLatin1(AppIdentity::DisplayName) &&
                  !model.enabled[int(WindowsTaskbar::ThumbnailButton::Previous)] &&
                  !model.enabled[int(WindowsTaskbar::ThumbnailButton::Toggle)] &&
                  !model.enabled[int(WindowsTaskbar::ThumbnailButton::Next)],
              "empty playback disables transport controls and shows the application identity");

        player.current = firstTrack;
        player.queue.syncSnapshot({firstTrack, secondTrack}, 0);
        player.loading = true;
        player.failed = false;
        player.state = {{"playing", false}, {"requested", true}, {"buffering", false},
                        {"position", 0},    {"duration", 0},     {"error", ""}};
        emit player.changed();
        model = taskbar.thumbnailState();
        check(taskbar.playbackStatusLabel() == QStringLiteral("加载中…") &&
                  taskbar.m_previewStatus == QStringLiteral("加载中…"),
              "loading has an explicit status instead of being reported as paused");
        check(model.playing && model.enabled[int(WindowsTaskbar::ThumbnailButton::Previous)] &&
                  model.enabled[int(WindowsTaskbar::ThumbnailButton::Toggle)] &&
                  model.enabled[int(WindowsTaskbar::ThumbnailButton::Next)],
              "loading keeps previous, pause-intent and next controls available");

        activatedActions.clear();
        const auto clickButton = [&](WindowsTaskbar::ThumbnailButton button) {
            PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(taskbar.buttonId(button), THBN_CLICKED), 0);
        };
        clickButton(WindowsTaskbar::ThumbnailButton::Previous);
        clickButton(WindowsTaskbar::ThumbnailButton::Toggle);
        clickButton(WindowsTaskbar::ThumbnailButton::Next);
        check(waitFor([&] { return activatedActions.size() == 3; }),
              "thumbnail command messages reach the real taskbar window");
        check(activatedActions == std::vector<QString>{QStringLiteral("player:prev"),
                                                       QStringLiteral("player:toggle"),
                                                       QStringLiteral("player:next")},
              "transport buttons map to previous, toggle and next");
        PostMessageW(hwnd, WM_COMMAND, MAKEWPARAM(0x7fff, THBN_CLICKED), 0);
        QThread::msleep(25);
        QCoreApplication::processEvents();
        check(activatedActions.size() == 3, "unknown thumbnail button ids are ignored");

        player.current = {};
        player.queue.clear();
        player.loading = false;
        player.state = {{"playing", false}, {"requested", false}, {"buffering", false}, {"error", ""}};
        taskbar.updateButtons();
        PostMessageW(hwnd, WM_COMMAND,
                     MAKEWPARAM(taskbar.buttonId(WindowsTaskbar::ThumbnailButton::Toggle), THBN_CLICKED), 0);
        QThread::msleep(25);
        QCoreApplication::processEvents();
        check(activatedActions.size() == 3, "disabled thumbnail controls do not dispatch playback");

        player.current = firstTrack;
        player.queue.syncSnapshot({firstTrack, secondTrack}, 0);
        player.state = {{"playing", false}, {"requested", true}, {"buffering", true},
                        {"position", 0},    {"duration", 0},     {"error", ""}};
        check(taskbar.playbackStatusLabel() == QStringLiteral("缓冲中…") && taskbar.thumbnailState().playing,
              "buffering is distinct from paused and keeps the pause control visible");

        player.state = {{"playing", false}, {"requested", false}, {"buffering", false},
                        {"position", 0},    {"duration", 0},      {"error", ""}};
        check(taskbar.playbackStatusLabel() == QStringLiteral("已暂停"),
              "an intentional stopped request is reported as paused");

        player.failed = true;
        player.state["error"] = QStringLiteral("decoder failed");
        model = taskbar.thumbnailState();
        check(taskbar.playbackStatusLabel() == QStringLiteral("播放失败") && model.enabled[1] &&
                  !model.playing,
              "failed playback exposes retry through the play control");
        player.failed = false;

        // 加载新歌时点「暂停加载」：按钮要可用，且点下去要记住"加载完成后保持暂停"。
        player.loading = true;
        player.state = {{"playing", false}, {"requested", true}, {"buffering", true},
                        {"position", 0},    {"duration", 0},     {"error", ""}};
        emit player.changed();
        model = taskbar.thumbnailState();
        check(model.enabled[1], "loading a new track keeps the pause control enabled");
        check(taskbar.toggleTooltip() == QStringLiteral("暂停加载"),
              "the toggle tooltip announces the pending load");
        player.toggle();
        check(player.waitsForPause(), "pausing while loading is remembered for the pending track");
        check(taskbar.toggleTooltip() == QStringLiteral("继续加载"),
              "the toggle tooltip follows the paused-while-loading state");
        player.loading = false;
        player.state["requested"] = false;
        emit player.changed();

        player.coverImage = QStringLiteral("missing-taskbar-cover");
        player.loading = false;
        player.state = {{"playing", false}, {"requested", false}, {"buffering", false},
                        {"position", 0},    {"duration", 0},      {"error", ""}};
        emit player.changed();
        check(taskbar.m_previewCover.isNull() && !taskbar.m_previewStateKey.isEmpty() &&
                  !taskbar.previewImage({160, 120}).isNull(),
              "a missing cover falls back without leaving the preview unloaded");
        const auto missingCoverRefreshes = taskbar.m_previewRefreshCount;
        emit player.changed();
        check(taskbar.m_previewRefreshCount == missingCoverRefreshes,
              "an unchanged missing cover does not churn DWM invalidations");
    }
    MSG preview{};
    preview.hwnd = hwnd;
    qintptr result = 0;
    preview.message = WM_DWMSENDICONICTHUMBNAIL;
    preview.lParam = MAKELPARAM(160, 240);
    check(taskbar.nativeEventFilter({}, &preview, &result) && result == 0,
          "the taskbar window supplies its iconic thumbnail");
    preview.message = WM_DWMSENDICONICLIVEPREVIEWBITMAP;
    check(taskbar.nativeEventFilter({}, &preview, &result) && result == 0,
          "the taskbar window supplies its live preview");
    {
        // Peek 的实时预览不带尺寸：lParam 为空时也必须自己算出边界并交出位图。
        MSG peek{};
        peek.hwnd = hwnd;
        peek.message = WM_DWMSENDICONICLIVEPREVIEWBITMAP;
        const auto bounds = taskbar.previewBounds(peek);
        check(!bounds.isEmpty() && !taskbar.previewImage(bounds).isNull(),
              "peek live preview derives its own size when lParam is empty");
    }
    taskbar.m_previewCover = QImage(24, 16, QImage::Format_RGB32);
    taskbar.m_previewCover.fill(Qt::red);
    const auto cover = taskbar.previewImage({180, 120});
    check(cover.size() == QSize(120, 120) && cover.pixelColor(60, 30) == QColor(Qt::red) &&
              cover.pixelColor(104, 16) == QColor(Qt::red) && cover.pixelColor(60, 112).lightness() < 120,
          "thumbnail renders an edge-to-edge cover without a non-interactive playback badge");
    const auto shortThumbnail = taskbar.previewImage({96, 48});
    check(shortThumbnail.size() == QSize(48, 48),
          "thumbnail never exceeds the shorter dimension requested by DWM");
    const auto tinyThumbnail = taskbar.previewImage({31, 17});
    check(tinyThumbnail.size() == QSize(17, 17), "thumbnail honors DWM requests below the former 64px floor");
    const auto tallThumbnail = taskbar.previewImage({48, 96});
    check(tallThumbnail.size() == QSize(48, 48),
          "thumbnail also bounds width when DWM requests a tall image");
    const auto onePixelThumbnail = taskbar.previewImage({1, 1});
    check(onePixelThumbnail.size() == QSize(1, 1), "thumbnail accepts a one-pixel DWM request");
    const auto invalidThumbnail = taskbar.previewImage({0, 10});
    check(invalidThumbnail.isNull(), "thumbnail rejects zero-sized DWM requests");
    const auto bounded = taskbar.previewImage({4096, 4096});
    check(bounded.size() == QSize(512, 512), "thumbnail rendering remains bounded at 512px");
    const auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    check((style & WS_CAPTION) == WS_CAPTION && (style & WS_THICKFRAME),
          "frameless window retains FancyZones eligibility styles");
    const auto scale = window.devicePixelRatio();
    POINT titlePoint{qRound(20 * scale), qRound(16 * scale)};
    ClientToScreen(hwnd, &titlePoint);
    check(SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(titlePoint.x, titlePoint.y)) == HTCAPTION,
          "custom title bar uses native window movement");
    const auto handle = window.winId();
    window.hide();
    window.show();
    check(waitFor([&] { return window.isExposed(); }), "window restores after hiding");
    check(window.winId() == handle && taskbar.m_buttonsAdded,
          "restoration preserves the handle and registered buttons");
    window.destroy();
    check(!window.handle() && !taskbar.m_handle && !taskbar.m_buttonsAdded,
          "native destruction clears registration without recreating a window");
    window.show();
    check(waitFor([&] {
              return taskbar.m_handle == reinterpret_cast<HWND>(window.winId()) && taskbar.m_taskbar &&
                     taskbar.m_buttonsAdded;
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
    lateWindow.hide();
    window.hide();
    return passed;
}
