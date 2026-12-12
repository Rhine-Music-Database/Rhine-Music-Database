#include "WindowsWindowSize.h"

#include "AppStorage.h"

#include <QAbstractNativeEventFilter>
#include <QEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <algorithm>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
constexpr auto settingsKey = "window/normal-size";
constexpr auto positionKey = "window/normal-offset";
constexpr auto screenKey = "window/normal-screen";
constexpr auto maximizedKey = "window/maximized";
constexpr auto minimumSize = QSize(320, 540);

class WindowSizeTracker final : public QObject, public QAbstractNativeEventFilter {
  public:
    explicit WindowSizeTracker(QWindow *window) : QObject(window), m_window(window) {
        m_saveTimer.setSingleShot(true);
        m_saveTimer.setInterval(300);
        connect(&m_saveTimer, &QTimer::timeout, this, &WindowSizeTracker::save);
        connect(qApp, &QCoreApplication::aboutToQuit, this, &WindowSizeTracker::save);
        connect(window, &QWindow::windowStateChanged, this, &WindowSizeTracker::rememberState);
        window->installEventFilter(this);
        qApp->installNativeEventFilter(this);
        rememberState(window->windowState());
    }

    ~WindowSizeTracker() override {
        qApp->removeNativeEventFilter(this);
    }

    bool nativeEventFilter(const QByteArray &, void *message, qintptr *) override {
        const auto *event = static_cast<MSG *>(message);
        if (event->message != WM_ENTERSIZEMOVE && event->message != WM_EXITSIZEMOVE) {
            return false;
        }
        const auto handle = reinterpret_cast<HWND>(m_window->winId());
        if (!handle || event->hwnd != handle) {
            return false;
        }
        // 只有用户手势（拖边缩放、拖标题栏移动）能进入 Win32 的模态尺寸循环，
        // 程序自己调的 resize()/setGeometry() 不会触发这对消息。
        if (event->message == WM_ENTERSIZEMOVE) {
            m_userGesture = true;
        } else {
            m_userGesture = false;
            // 循环结束时取最终几何：拖动过程中的 Resize 可能还落后于原生客户区。
            // 手势已定稿，直接落盘，不必等 300ms 防抖。
            remember();
            save();
        }
        return false;
    }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        switch (event->type()) {
        case QEvent::Move:
        case QEvent::Resize:
            if (m_userGesture) {
                remember();
            }
            break;
        case QEvent::Hide:
        case QEvent::Close:
            save();
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

  private:
    void rememberState(Qt::WindowState state) {
        if (state == Qt::WindowNoState || state == Qt::WindowMaximized) {
            const bool maximized = state == Qt::WindowMaximized;
            if (m_maximized != maximized) {
                m_maximized = maximized;
                m_dirty = true;
                m_saveTimer.start();
            }
            return;
        }
        // Minimize and fullscreen preserve the last windowed state.
        save();
    }

    void remember() {
        const auto *screen = m_window->screen();
        if (!screen || !m_window->isVisible() || !isNormalWindow() || m_window->size().isEmpty()) {
            return;
        }
        m_normalSize = m_window->size();
        m_offset = m_window->position() - screen->availableGeometry().topLeft();
        m_screenName = screen->name();
        m_dirty = true;
        m_saveTimer.start();
    }

    bool isNormalWindow() const {
        if (m_window->windowStates() & (Qt::WindowMinimized | Qt::WindowMaximized | Qt::WindowFullScreen)) {
            return false;
        }
        // 主窗是无边框的，没有 WS_THICKFRAME，不能用样式位区分"用户窗口"与全屏；
        // 真正要排除的是原生的最大化/最小化状态。
        const auto handle = reinterpret_cast<HWND>(m_window->winId());
        return handle && !IsZoomed(handle) && !IsIconic(handle);
    }

    void save() {
        if (!m_dirty) {
            return;
        }
        m_saveTimer.stop();
        m_dirty = false;
        auto settings = AppStorage::settings();
        if (!m_normalSize.isEmpty()) {
            settings.setValue(QLatin1String(settingsKey), m_normalSize);
            settings.setValue(QLatin1String(positionKey), m_offset);
            settings.setValue(QLatin1String(screenKey), m_screenName);
        }
        settings.setValue(QLatin1String(maximizedKey), m_maximized);
        settings.sync();
    }

    QWindow *m_window;
    QSize m_normalSize;
    QPoint m_offset;
    QString m_screenName;
    QTimer m_saveTimer;
    bool m_maximized = false;
    bool m_dirty = false;
    bool m_userGesture = false;
};
} // namespace

WindowsWindowSize::Placement WindowsWindowSize::restore(QSize defaultSize) {
    const auto settings = AppStorage::settings();
    const auto remembered = settings.value(QLatin1String(settingsKey)).toSize();
    const auto size = remembered.isEmpty() ? defaultSize : remembered;
    const bool maximized = settings.value(QLatin1String(maximizedKey), false).toBool();
    const auto savedScreen = settings.value(QLatin1String(screenKey)).toString();
    auto *screen = QGuiApplication::primaryScreen();
    for (auto *candidate : QGuiApplication::screens()) {
        if (candidate->name() == savedScreen) {
            screen = candidate;
            break;
        }
    }
    if (!screen) {
        return {size.expandedTo(minimumSize), std::nullopt, maximized};
    }
    const auto work = screen->availableGeometry();
    const auto restored = size.expandedTo(minimumSize).boundedTo(work.size().expandedTo(minimumSize));
    const auto savedOffset = settings.value(QLatin1String(positionKey));
    if (!savedOffset.canConvert<QPoint>()) {
        return {restored, std::nullopt, maximized};
    }
    const int maxX = std::max(0, work.width() - restored.width());
    const int maxY = std::max(0, work.height() - restored.height());
    const auto offset = screen->name() == savedScreen ? savedOffset.toPoint() : QPoint(maxX / 2, maxY / 2);
    return {restored,
            work.topLeft() + QPoint(std::clamp(offset.x(), 0, maxX), std::clamp(offset.y(), 0, maxY)),
            maximized};
}

void WindowsWindowSize::track(QWindow *window, bool startMaximized) {
    new WindowSizeTracker(window);
    if (startMaximized) {
        window->showMaximized();
    }
}

QSize WindowsWindowSize::logicalClientSize(const QWindow &window) {
    RECT client{};
    if (!window.handle() || !GetClientRect(reinterpret_cast<HWND>(window.winId()), &client)) {
        return {};
    }
    return QSize(client.right - client.left, client.bottom - client.top) / window.devicePixelRatio();
}
