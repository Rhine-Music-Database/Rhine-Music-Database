#include "DesktopWallpaper.h"

DesktopWallpaper::~DesktopWallpaper() {
    detach();
}

bool DesktopWallpaper::supported() {
    return false;
}

bool DesktopWallpaper::healthy() const {
    return false;
}

bool DesktopWallpaper::attach(QWindow *window, QScreen *screen, QString *error) {
    Q_UNUSED(window);
    Q_UNUSED(screen);
    if (error) {
        error->clear();
    }
    return false;
}

void DesktopWallpaper::detach() {
    setInteractive(false);
    if (m_window) {
        m_window->hide();
        m_window->setParent(nullptr);
    }
    m_window = nullptr;
}

bool DesktopWallpaper::setInteractive(bool enabled) {
    return !enabled;
}

bool DesktopWallpaper::desktopUnderPointer() {
    return false;
}

void DesktopWallpaper::setVisible(bool visible) {
    if (m_window) {
        m_window->setVisible(visible);
    }
}

QRectF DesktopWallpaper::controlsRect() const {
    return {};
}
