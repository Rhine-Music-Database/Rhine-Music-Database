#pragma once
#include <QAbstractNativeEventFilter>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <array>
#include <memory>
#include <optional>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shobjidl.h>

class Engine;
class QWindow;

// Windows 任务栏控制
class WindowsTaskbar : public QObject, public QAbstractNativeEventFilter {
  public:
    explicit WindowsTaskbar(Engine *engine, QWindow *window = nullptr);
    ~WindowsTaskbar() override;
    void bindWindow(QWindow *window);
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    friend bool runWindowsTaskbarChecks(Engine &engine);
    void updateButtons();
    void resetToolbar();
    void initializeToolbar();
    void initializePreview();
    void releasePreview();
    void updatePreview();
    void updateTitle();
    void updateTaskbarTooltip();
    QImage previewImage(QSize bounds) const;
    bool handlePreviewEvent(const MSG &event, qintptr *result);
    HWND toolbarHandle() const;
    Engine *m_engine;
    QPointer<QWindow> m_window;
    HWND m_handle = nullptr;
    std::optional<QString> m_windowCaption;
    std::unique_ptr<QWindow> m_previewWindow;
    HWND m_previewHandle = nullptr;
    std::optional<QString> m_previewCaption;
    QString m_previewCoverKey;
    QImage m_previewCover;
    QString m_previewStateKey;
    QString m_previewTitle;
    QString m_previewArtist;
    qint64 m_previewPositionMs = 0;
    qint64 m_previewDurationMs = 0;
    bool m_previewPlaying = false;
    std::optional<QString> m_taskbarTooltip;
    HWND m_taskbarTooltipHandle = nullptr;
    quint64 m_previewRefreshCount = 0;
    quint64 m_tooltipRefreshCount = 0;
    ITaskbarList3 *m_taskbar = nullptr;
    UINT m_createdMessage = 0;
    QSet<quintptr> m_readyWindows;
    bool m_comInitialized = false;
    bool m_buttonsAdded = false;
    bool m_showTrackTitle = false;
    int m_lastState = -1;
    std::array<HICON, 6> m_icons{};
};
