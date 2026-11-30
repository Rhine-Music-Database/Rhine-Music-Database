#pragma once
#include <QMenu>
#include <QObject>
#include <QSystemTrayIcon>

class QAction;
class Engine;
class QWindow;
#ifdef Q_OS_MACOS
class DesktopLyricsSettings;
#endif
#ifdef Q_OS_MACOS
class MacMenuBarController;
#endif

/** 管理桌面驻留入口 */
class DesktopTray : public QObject {
  public:
    explicit DesktopTray(QWindow *window, Engine *engine, QObject *parent = nullptr);
#ifdef Q_OS_MACOS
    void attachDesktopLyrics(DesktopLyricsSettings *settings);
#endif

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    bool residentAvailable() const;
    void restoreWindow();
    void quitApplication();
    QWindow *m_window;
    QMenu m_menu;
#ifdef Q_OS_MACOS
    MacMenuBarController *m_menuBar = nullptr;
#endif
    QAction *m_quit = nullptr;
#ifdef Q_OS_MACOS
    QAction *m_desktopLyrics = nullptr;
#endif
    bool m_quitting = false;
};
