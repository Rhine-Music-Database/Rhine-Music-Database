#include "DesktopLyricsWindow.h"
#include "DesktopLyricsInputRegion.h"
#include <QCursor>
#include <QDebug>
#include <QGuiApplication>
#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QWindow>
#include <memory>
#if defined(RHINE_HAVE_XCB_SHAPE)
#include <QGuiApplication>
#include <qguiapplication_platform.h>
#include <xcb/shape.h>
#include <xcb/xcb.h>
#endif

namespace {

// X11 的 QWindow::setMask 会同时裁掉绘制与输入；歌词本身必须保持可见，
// 因此这里只改 ShapeInput。Wayland 的 setMask 本身就是输入区域，直接用它。
void setInputRegion(QWindow *window, const QRegion &region) {
#if defined(RHINE_HAVE_XCB_SHAPE)
    if (auto *x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>()) {
        if (xcb_connection_t *connection = x11->connection()) {
            const QVector<QRect> rects = region.begin() ? (QVector<QRect>(region.begin(), region.end()))
                                                        : QVector<QRect>();
            QVector<xcb_rectangle_t> xcbRects;
            xcbRects.reserve(rects.size());
            for (const QRect &rect : rects) {
                if (rect.isEmpty()) {
                    continue;
                }
                xcbRects.append({static_cast<int16_t>(rect.x()), static_cast<int16_t>(rect.y()),
                                 static_cast<uint16_t>(rect.width()), static_cast<uint16_t>(rect.height())});
            }
            if (xcbRects.isEmpty()) {
                xcb_shape_mask(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, window->winId(), 0, 0,
                               XCB_NONE);
            } else {
                xcb_shape_rectangles(connection, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT,
                                     XCB_CLIP_ORDERING_UNSORTED, window->winId(), 0, 0,
                                     static_cast<uint32_t>(xcbRects.size()), xcbRects.constData());
            }
            xcb_flush(connection);
            return;
        }
    }
#endif
    window->setMask(region);
}

// Linux 没有统一的窗口管理器扩展做逐像素点击穿透：锁定状态下把输入区域缩到
// 锁图标（或空区域），解锁状态整窗可拖。输入区域用 QWindow::setMask 交给
// X11 的 ShapeInput / Wayland 的 wl_surface.set_input_region，不用自己碰原生句柄。
class LinuxDesktopLyricsPlatform final : public DesktopLyricsPlatform {
  public:
    LinuxDesktopLyricsPlatform() {
        // Wayland 下拿不到全局鼠标位置，也没有可靠的移出事件；悬停锁图标只能靠
        // 低频轮询。60ms 足够让图标跟手，又不会在空闲时占住 GUI 线程。
        m_hoverTimer.setInterval(60);
        QObject::connect(&m_hoverTimer, &QTimer::timeout, &m_hoverTimer,
                         [this] { pollHover(); });
    }

    ~LinuxDesktopLyricsPlatform() override = default;

    void attach(QWindow *window) override {
        if (!window) {
            return;
        }
        m_window = window;
        // Qt::Tool 的窗口在部分桌面会被当作对话框加边框，这里重申无边框且不抢焦点。
        if (!window->flags().testFlag(Qt::FramelessWindowHint)) {
            window->setFlags(window->flags() | Qt::FramelessWindowHint |
                             Qt::WindowDoesNotAcceptFocus | Qt::WindowStaysOnTopHint);
        }
        // hide/show 会让 X11 重建原生窗口，遮罩随之失效；每次可见都重新提交。
        // attach() 在每次 show() 后都会调用，连接只建立一次。
        if (!m_visibilityConnected) {
            QObject::connect(window, &QWindow::visibleChanged, window, [this] { applyInputRegion(); });
            m_visibilityConnected = true;
        }
        applyInputRegion();
        updateHoverTimer();
    }

    void setHoverCallback(HoverCallback callback) override {
        m_hoverCallback = std::move(callback);
        updateHoverTimer();
    }

    void setInteractionState(QWindow *window, bool locked, const QRectF &lockButtonRect) override {
        m_window = window;
        m_locked = locked;
        m_lockButtonRect = lockButtonRect;
        applyInputRegion();
        // 尺寸在 present() 里先于本函数更新，轮询用实时几何即可，不必等下一次绘制。
        updateHoverTimer();
        pollHover();
    }

  private:
    void applyInputRegion() const {
        if (!m_window) {
            return;
        }
        const DesktopLyrics::InputRegion state = DesktopLyrics::inputRegionFor(m_locked, m_lockButtonRect);
        if (!m_window->isVisible()) {
            // 隐藏窗口不必反复提交遮罩；下次 show() 会重新 apply。
            return;
        }
        if (state.full) {
            setInputRegion(m_window, QRegion(QRect(QPoint(0, 0), m_window->size())));
        } else if (state.passthrough) {
            setInputRegion(m_window, QRegion());
        } else {
            setInputRegion(m_window, state.region);
        }
    }

    void updateHoverTimer() {
        const bool wanted = m_window && m_window->isVisible() && m_locked && !m_lockButtonRect.isEmpty() &&
                            static_cast<bool>(m_hoverCallback);
        if (wanted && !m_hoverTimer.isActive()) {
            m_hoverTimer.start();
        } else if (!wanted && m_hoverTimer.isActive()) {
            m_hoverTimer.stop();
            notifyHover(false, false);
        }
    }

    void pollHover() {
        if (!m_window || !m_window->isVisible() || !m_locked || m_lockButtonRect.isEmpty()) {
            notifyHover(false, false);
            return;
        }
        const QPointF cursor(QCursor::pos());
        const QRectF windowRect(QPointF(m_window->position()), QSizeF(m_window->size()));
        const bool overWindow = windowRect.contains(cursor);
        const bool overLock =
            overWindow && m_lockButtonRect.translated(windowRect.topLeft()).contains(cursor);
        notifyHover(overWindow, overLock);
    }

    void notifyHover(bool overWindow, bool overLock) {
        if (m_lastOverWindow == overWindow && m_lastOverLock == overLock) {
            return;
        }
        m_lastOverWindow = overWindow;
        m_lastOverLock = overLock;
        if (m_hoverCallback) {
            m_hoverCallback(overWindow, overLock);
        }
    }

    QPointer<QWindow> m_window;
    HoverCallback m_hoverCallback;
    QTimer m_hoverTimer;
    bool m_locked = true;
    bool m_lastOverWindow = false;
    bool m_lastOverLock = false;
    QRectF m_lockButtonRect;
    bool m_visibilityConnected = false;
};

} // namespace

std::unique_ptr<DesktopLyricsPlatform> createDesktopLyricsPlatform() {
    return std::make_unique<LinuxDesktopLyricsPlatform>();
}
