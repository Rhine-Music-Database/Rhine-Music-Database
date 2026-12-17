#include "WindowsWindowSize.h"

#include "AppStorage.h"

#include <QCursor>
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

class WindowSizeTracker final : public QObject {
  public:
    explicit WindowSizeTracker(QWindow *window) : QObject(window), m_window(window) {
        m_saveTimer.setSingleShot(true);
        m_saveTimer.setInterval(300);
        connect(&m_saveTimer, &QTimer::timeout, this, &WindowSizeTracker::save);
        connect(qApp, &QCoreApplication::aboutToQuit, this, &WindowSizeTracker::save);
        connect(window, &QWindow::windowStateChanged, this, &WindowSizeTracker::rememberState);
        window->installEventFilter(this);
        rememberState(window->windowState());
    }

    void rememberPlacement(const QScreen &screen, const QRect &geometry) {
        m_normalSize = geometry.size();
        m_offset = geometry.topLeft() - screen.availableGeometry().topLeft();
        m_screenName = screen.name();
        m_dirty = true;
        m_saveTimer.start();
    }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        switch (event->type()) {
        case QEvent::Move:
        case QEvent::Resize:
            remember();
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
        if (state == Qt::WindowNoState) {
            remember();
        } else if (state != Qt::WindowMaximized) {
            // Minimize and fullscreen preserve the last windowed state.
            save();
            return;
        }

        const bool maximized = state == Qt::WindowMaximized;
        if (m_maximized != maximized) {
            m_maximized = maximized;
            m_dirty = true;
            m_saveTimer.start();
        }
    }

    void remember() {
        const auto *screen = m_window->screen();
        if (!screen || !m_window->isVisible() || !isNormalWindow() || m_window->size().isEmpty()) {
            return;
        }
        rememberPlacement(*screen, m_window->geometry());
    }

    bool isNormalWindow() const {
        if (m_window->windowStates() & (Qt::WindowMinimized | Qt::WindowMaximized | Qt::WindowFullScreen)) {
            return false;
        }
        // Qt may deliver the resize before publishing its new state. The main window
        // has WS_THICKFRAME in windowed mode, which Qt removes before resizing to fullscreen.
        const auto handle = reinterpret_cast<HWND>(m_window->winId());
        const auto style = GetWindowLongPtrW(handle, GWL_STYLE);
        return (style & WS_THICKFRAME) && !(style & (WS_MINIMIZE | WS_MAXIMIZE));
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
    const auto savedOffset = settings.value(QLatin1String(positionKey));
    const bool hasPosition = savedOffset.canConvert<QPoint>();
    std::optional<QPoint> offset;
    if (hasPosition && screen->name() == savedScreen) {
        offset = savedOffset.toPoint();
    }
    const auto rect = fitToWorkArea(size, screen->availableGeometry(), offset);
    return {rect.size(), hasPosition ? std::optional{rect.topLeft()} : std::nullopt, maximized};
}

QRect WindowsWindowSize::fitToWorkArea(QSize size, const QRect &work, std::optional<QPoint> offset) {
    size = size.boundedTo(work.size()).expandedTo(minimumSize);
    const int maxX = std::max(0, work.width() - size.width());
    const int maxY = std::max(0, work.height() - size.height());
    const QPoint pos = offset.value_or(QPoint(maxX / 2, maxY / 2));
    return {work.topLeft() + QPoint(std::clamp(pos.x(), 0, maxX), std::clamp(pos.y(), 0, maxY)), size};
}

void WindowsWindowSize::moveToScreen(QWindow &window, QScreen &target) {
    // 先移动普通窗口，确保还原时仍留在目标屏。Qt 的工作区已是逻辑坐标。
    const bool maximized = window.visibility() == QWindow::Maximized;
    if (maximized) {
        window.showNormal();
    }
    const auto geometry = fitToWorkArea(window.size(), target.availableGeometry());
    window.setScreen(&target);
    window.setGeometry(geometry);
    // Qt 可能在重新最大化或全屏后才派发 Move，届时跟踪器会忽略非普通窗口的位置。
    for (auto *child : window.children()) {
        if (auto *tracker = dynamic_cast<WindowSizeTracker *>(child)) {
            tracker->rememberPlacement(target, geometry);
            break;
        }
    }
    if (maximized) {
        window.showMaximized();
    }
}

void WindowsWindowSize::dragFromFullscreen(QWindow &window) {
    const QPoint cursor = QCursor::pos();
    const double fraction = std::clamp(double(cursor.x() - window.x()) / std::max(1, window.width()), 0., 1.);
    window.showNormal();
    // 保持指针在标题栏的相对位置，再交给系统处理跨屏、贴靠和拖动结束。
    if (auto *screen = QGuiApplication::screenAt(cursor)) {
        const auto work = screen->availableGeometry();
        const int width = std::min(window.width(), work.width());
        const QPoint offset = cursor - work.topLeft() - QPoint(qRound(width * fraction), 16);
        window.setGeometry(fitToWorkArea(window.size(), work, offset));
    }
    window.startSystemMove();
}

void WindowsWindowSize::track(QWindow *window, bool startMaximized) {
    new WindowSizeTracker(window);
    if (startMaximized) {
        window->showMaximized();
    }
}

namespace {
bool sameAxis(int a, int b) {
    return std::abs(a - b) <= 2;
}

bool matchesScale(const QSize &qtSize, const QSize &nativeSize, qreal scale) {
    return scale > 0. && !qtSize.isEmpty() &&
           sameAxis(nativeSize.width(), qRound(qtSize.width() * scale)) &&
           sameAxis(nativeSize.height(), qRound(qtSize.height() * scale));
}

// 启动早期 QWindow::devicePixelRatio() 可能还没跟上显示器缩放（150% 机器上仍是 1.0）；
// QT_SCALE_FACTOR 也可让有效 DPR 低于系统 DPI。先信任与原生客户区自洽的 Qt 有效缩放，
// 只有不一致时才用窗口真实 DPI 与 Qt 比例中较大的一个兜底。
qreal windowScaleFactor(const QWindow &window, const QSize &nativeSize) {
    const qreal qtScale = window.devicePixelRatio();
    if (matchesScale(window.size(), nativeSize, qtScale)) {
        return qtScale;
    }
    const auto handle = reinterpret_cast<HWND>(window.winId());
    const UINT dpi = handle ? GetDpiForWindow(handle) : 0;
    const qreal systemScale = dpi ? qreal(dpi) / 96. : 0.;
    if (systemScale > 0.) {
        return std::max(systemScale, qtScale > 0. ? qtScale : 1.);
    }
    return qtScale > 0. ? qtScale : 1.;
}

int conservativeAxis(int qtSize, int nativeSize) {
    return sameAxis(qtSize, nativeSize) ? nativeSize : std::min(qtSize, nativeSize);
}
} // namespace

QSize WindowsWindowSize::logicalClientSize(const QWindow &window) {
    RECT client{};
    if (!window.handle() || !GetClientRect(reinterpret_cast<HWND>(window.winId()), &client)) {
        return {};
    }
    const QSize nativeSize(client.right - client.left, client.bottom - client.top);
    const qreal scale = windowScaleFactor(window, nativeSize);
    return QSize(qRound(nativeSize.width() / scale), qRound(nativeSize.height() / scale));
}

QSize WindowsWindowSize::resolvedWindowSize(QSize qtSize, QSize nativeLogicalClient, qreal devicePixelRatio) {
    if (nativeLogicalClient.width() <= 0 || nativeLogicalClient.height() <= 0) {
        return qtSize;
    }
    if (qtSize.width() <= 0 || qtSize.height() <= 0) {
        return nativeLogicalClient;
    }
    // 原生客户区恰好是 Qt 尺寸乘 DPR，说明它是物理像素漏进了逻辑尺寸，一律回到 Qt 值。
    if (devicePixelRatio > 1. &&
        sameAxis(nativeLogicalClient.width(), qRound(qtSize.width() * devicePixelRatio)) &&
        sameAxis(nativeLogicalClient.height(), qRound(qtSize.height() * devicePixelRatio))) {
        return qtSize;
    }
    return QSize(conservativeAxis(qtSize.width(), nativeLogicalClient.width()),
                 conservativeAxis(qtSize.height(), nativeLogicalClient.height()));
}

QSize WindowsWindowSize::clampStageToClient(QSize stage, QSize logicalClient) {
    if (logicalClient.width() <= 0 || logicalClient.height() <= 0 || stage.width() <= 0 || stage.height() <= 0) {
        return stage;
    }
    return QSize(std::min(stage.width(), logicalClient.width()), std::min(stage.height(), logicalClient.height()));
}
