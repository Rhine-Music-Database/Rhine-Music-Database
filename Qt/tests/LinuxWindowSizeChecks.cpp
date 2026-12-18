// Linux 主窗口记忆的回归：窗口尺寸/位置/最大化共用 WindowsWindowSize，
// 但这里不能依赖 Win32 消息，只验证状态机与 Qt 可见状态。
#include "AppStorage.h"
#include "WindowsWindowSize.h"

#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QTemporaryDir>
#include <QWindow>

namespace {

bool expectPlacement(const char *action, const QSize &size, const QPoint &position, bool maximized) {
    QCoreApplication::processEvents();
    const auto placement = WindowsWindowSize::restore(QSize(1280, 720));
    if (placement.size != size || placement.position != std::optional(position) ||
        placement.maximized != maximized) {
        qCritical() << action << "restored the wrong placement:" << placement.size
                    << placement.position.value_or(QPoint()) << placement.maximized;
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid() || !AppStorage::initializePortable(directory.path()).isEmpty()) {
        qCritical() << "Could not isolate window placement settings";
        return 1;
    }
    if (QGuiApplication::primaryScreen() == nullptr) {
        qCritical() << "No screen for window placement regression";
        return 1;
    }

    QWindow window;
    window.setFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                    Qt::WindowMinMaxButtonsHint);
    const QRect workArea = window.screen()->availableGeometry();
    const QSize size = QSize(960, 600).boundedTo(workArea.size()).expandedTo(QSize(320, 540));
    const QPoint position = workArea.topLeft() + QPoint(48, 48);
    window.setGeometry(QRect(position, size));
    window.show();
    QCoreApplication::processEvents();
    WindowsWindowSize::track(&window);
    QCoreApplication::processEvents();

    // 未保存过最大化时，track() 不得替用户做全屏决定。
    if (window.windowState() != Qt::WindowNoState) {
        qCritical() << "Tracking a fresh window forced a window state";
        return 1;
    }
    window.hide();
    if (!expectPlacement("Normal window", size, position, false)) {
        return 1;
    }

    // 最大化后再隐藏：记录最大化，但普通尺寸仍是上次的普通几何。
    window.setGeometry(QRect(position, size));
    window.show();
    window.showMaximized();
    window.hide();
    if (!expectPlacement("Maximized window", size, position, true)) {
        return 1;
    }

    // 冷启动按已保存的最大化打开。
    QWindow reopened;
    reopened.setFlags(window.flags());
    const auto saved = WindowsWindowSize::restore(QSize(1280, 720));
    reopened.setGeometry(QRect(saved.position.value_or(workArea.topLeft()), saved.size));
    reopened.show();
    WindowsWindowSize::track(&reopened, saved.maximized);
    QCoreApplication::processEvents();
    if (reopened.windowState() != Qt::WindowMaximized) {
        qCritical() << "A saved maximized window did not reopen maximized";
        return 1;
    }

    // 恢复普通窗口后再次隐藏，不能把最大化时的尺寸写成普通尺寸。
    reopened.showNormal();
    QCoreApplication::processEvents();
    reopened.setGeometry(QRect(position, size));
    reopened.hide();
    if (!expectPlacement("Restored window", size, position, false)) {
        return 1;
    }
    return 0;
}
