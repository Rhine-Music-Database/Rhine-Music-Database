#include "AppStorage.h"
#include "WindowsWindowSize.h"

#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QTemporaryDir>
#include <QWindow>
#include <algorithm>
#include <windows.h>

namespace {

// QAbstractNativeEventFilter 由 QEventDispatcherWin32::processEvents() 从消息队列取出时
// 才派发；SendMessageW 会直呼 WndProc，完全绕过滤器的判定，测不出真实路径。
void postMessage(HWND handle, UINT message) {
    PostMessageW(handle, message, 0, 0);
    QCoreApplication::processEvents();
}

// 生产路径：用户拖边缩放走 WindowChrome.qml 的 startSystemResize()，它会进入 Win32
// 模态尺寸循环，系统在循环首尾发 WM_ENTERSIZEMOVE / WM_EXITSIZEMOVE。程序自己调的
// resize()/setGeometry() 不会触发这对消息，这正是被测代码区分两者的依据。
void userResize(QWindow &window, QSize size) {
    const auto handle = reinterpret_cast<HWND>(window.winId());
    postMessage(handle, WM_ENTERSIZEMOVE);
    window.resize(size);
    QCoreApplication::processEvents();
    postMessage(handle, WM_EXITSIZEMOVE);
    QCoreApplication::processEvents();
}

QSize savedSize() {
    return AppStorage::settings().value(QStringLiteral("window/normal-size")).toSize();
}

} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid() || !AppStorage::initializePortable(directory.path()).isEmpty()) {
        qCritical() << "Could not isolate window placement settings";
        return 1;
    }

    QWindow window;
    // 与 Main.qml:20 一致：产品主窗是无边框的，没有 WS_THICKFRAME。
    window.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowTitleHint |
                    Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint |
                    Qt::WindowCloseButtonHint | Qt::WindowFullscreenButtonHint);
    window.setMinimumSize(QSize(320, 540));
    const auto workArea = window.screen()->availableGeometry();
    const auto testSize = QSize(440, 560).boundedTo(workArea.size()).expandedTo(QSize(320, 540));
    const auto space = workArea.size() - testSize;
    const QPoint offset(std::clamp(space.width(), 0, 24), std::clamp(space.height(), 0, 24));
    window.setGeometry(QRect(workArea.topLeft() + offset, testSize));
    window.show();
    QCoreApplication::processEvents();
    const auto normalSize = window.size();
    const auto normalPosition = window.position();
    const auto handle = reinterpret_cast<HWND>(window.winId());
    if (WindowsWindowSize::logicalClientSize(window) != normalSize) {
        qCritical() << "Native client size disagrees with Qt logical size at DPR"
                    << window.devicePixelRatio() << WindowsWindowSize::logicalClientSize(window) << normalSize;
        return 1;
    }
    WindowsWindowSize::track(&window);

    // 核心保证：程序自己调 resize()（无用户手势）不得写进持久层。
    // restore() 的 boundedTo() 钳制值就属于这一类，若被当成用户尺寸存盘，
    // 会把「唤醒后窗口被系统改动」变成永久生效的错误尺寸。
    {
        window.resize(QSize(500, 620));
        QCoreApplication::processEvents();
        window.resize(normalSize);
        QCoreApplication::processEvents();
        if (!savedSize().isEmpty()) {
            qCritical() << "A programmatic resize was persisted as a user size:" << savedSize();
            return 1;
        }
    }

    // 用户手势改尺寸必须被记住。
    {
        const auto userSize = QSize(520, 600).boundedTo(workArea.size()).expandedTo(QSize(320, 540));
        userResize(window, userSize);
        const auto remembered = savedSize();
        if (remembered != userSize) {
            qCritical() << "A user resize was not remembered: expected" << userSize << "got" << remembered;
            return 1;
        }
        userResize(window, normalSize);
        if (savedSize() != normalSize) {
            qCritical() << "Restoring the original size via gesture was not remembered" << savedSize();
            return 1;
        }
    }

    auto check = [&](const char *action, Qt::WindowState state, bool maximized) {
        QCoreApplication::processEvents();
        if (window.windowState() != state) {
            qCritical() << action << "did not set the window state:" << window.windowState();
            return false;
        }
        window.hide();
        const auto placement = WindowsWindowSize::restore(QSize(1280, 720));
        window.setVisible(true);
        if (placement.maximized != maximized || placement.size != normalSize ||
            placement.position != normalPosition) {
            qCritical() << action << "saved the wrong placement:" << placement.maximized << placement.size
                        << placement.position.value_or(QPoint());
            return false;
        }
        return true;
    };

    window.showMaximized();
    if (!check("Qt maximize", Qt::WindowMaximized, true)) {
        return 1;
    }
    window.showFullScreen();
    if (!check("Fullscreen from maximized", Qt::WindowFullScreen, true)) {
        return 1;
    }
    window.showNormal();
    if (!check("Qt restore", Qt::WindowNoState, false)) {
        return 1;
    }
    PostMessageW(handle, WM_NCLBUTTONDBLCLK, HTCAPTION, 0);
    QCoreApplication::processEvents();
    if (!check("Title bar double-click", Qt::WindowMaximized, true)) {
        return 1;
    }
    PostMessageW(handle, WM_SYSCOMMAND, SC_RESTORE, 0);
    QCoreApplication::processEvents();
    if (!check("Windows restore", Qt::WindowNoState, false)) {
        return 1;
    }
    PostMessageW(handle, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
    QCoreApplication::processEvents();
    window.showMinimized();
    if (!check("Minimize after Windows maximize", Qt::WindowMinimized, true)) {
        return 1;
    }
    window.hide();

    const auto saved = WindowsWindowSize::restore(QSize(1280, 720));
    QWindow reopened;
    reopened.setFlags(window.flags());
    reopened.setGeometry(QRect(saved.position.value_or(workArea.topLeft()), saved.size));
    reopened.show();
    WindowsWindowSize::track(&reopened, saved.maximized);
    QCoreApplication::processEvents();
    if (reopened.windowState() != Qt::WindowMaximized ||
        !IsZoomed(reinterpret_cast<HWND>(reopened.winId()))) {
        qCritical() << "A saved maximized window did not reopen maximized";
        return 1;
    }
    reopened.hide();
    const auto placement = WindowsWindowSize::restore(QSize(1280, 720));
    if (!placement.maximized || placement.size != normalSize || placement.position != normalPosition) {
        qCritical() << "Reopening maximized overwrote the saved normal geometry";
        return 1;
    }
    return 0;
}
