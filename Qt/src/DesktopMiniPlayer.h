#pragma once

#include <QImage>
#include <QPointer>
#include <QRect>
#include <QTimer>
#include <QWidget>
#include <QWindow>

class Engine;
class MiniIconButton;

/** Windows 桌面 Mini 播放器：独立原生小窗直接绑定当前播放器与收藏状态。 */
class DesktopMiniPlayer : public QWidget {
    Q_OBJECT
  public:
    explicit DesktopMiniPlayer(QWindow *mainWindow, Engine *engine, QWidget *parent = nullptr);
    ~DesktopMiniPlayer() override;

    bool isActive() const {
        return m_active;
    }
    QWindow *mainWindow() const {
        return m_mainWindow;
    }

  public slots:
    bool enterMini();
    void leaveMini();

  signals:
    void activeChanged(bool active);

  protected:
    void paintEvent(QPaintEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

  private:
    void refresh();
    void connectMusic();
    void triggerPlay();
    void triggerPrevious();
    void triggerNext();
    void triggerLike();
    void onLibraryChanged();
    void setFeedback(const QString &text);
    void requestCover(const QString &url);
    bool canLikeCurrent() const;
    void setButtonGeometry();
    void restoreMainWindow();

    QPointer<QWindow> m_mainWindow;
    QPointer<Engine> m_engine;
    QWindow::Visibility m_savedVisibility = QWindow::Windowed;
    QRect m_savedGeometry;
    bool m_active = false;
    bool m_hasSavedState = false;
    bool m_savedQuitOnLastWindowClosed = true;

    MiniIconButton *m_backButton = nullptr;
    MiniIconButton *m_previousButton = nullptr;
    MiniIconButton *m_playButton = nullptr;
    MiniIconButton *m_nextButton = nullptr;
    MiniIconButton *m_likeButton = nullptr;

    QImage m_cover;
    QString m_coverKey;
    QString m_requestedCover;
    QString m_coverFailedFor;
    quint64 m_coverRequest = 0;
    QString m_trackKey;
    QString m_title;
    QString m_artist;
    QString m_status;
    QString m_feedback;
    QString m_likeTrackKey;
    bool m_likeInFlight = false;
    QTimer m_feedbackTimer;
    bool m_manualDrag = false;
    QPoint m_dragOffset;
};
