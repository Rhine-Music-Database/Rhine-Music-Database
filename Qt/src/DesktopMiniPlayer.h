#pragma once

#include <QElapsedTimer>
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
    enum class Appearance { Glass, RhineDark, RhineLight };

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
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

  private:
    enum class Shape { Compact, Square, Wide };
    enum class ResizeCorner { None, TopLeft, TopRight, BottomLeft, BottomRight };

    static QSize shapeSize(Shape shape);
    ResizeCorner resizeCornerAt(const QPointF &position) const;
    void setResizeCursor(ResizeCorner corner);
    void updateResizeCursor(const QPointF &position);
    void clearButtonHover();
    QRectF anchoredGeometry(Shape shape, ResizeCorner corner) const;
    QPoint constrainedPosition(const QPoint &topLeft, const QSize &size,
                               const QPointF &reference) const;
    void updateResize(const QPointF &cursor);

    void refreshAppearance();
    void applyAppearance(Appearance appearance);
    void refresh();
    void connectMusic();
    void triggerPlay();
    void triggerPrevious();
    void triggerNext();
    void triggerLike();
    void onLibraryChanged();
    void setFeedback(const QString &text, bool error = false);
    void requestCover(const QString &url);
    bool canLikeCurrent() const;
    void setButtonGeometry();
    void restoreMainWindow();
    void resetLyrics();
    void updateMarquee(bool playing);
    void advanceMarquee();
    qreal marqueeShift() const;

    QPointer<QWindow> m_mainWindow;
    QPointer<Engine> m_engine;
    Shape m_shape = Shape::Compact;
    Appearance m_appearance = Appearance::Glass;
    ResizeCorner m_resizeCorner = ResizeCorner::None;
    QPointF m_resizeAnchor;
    QPoint m_lastTopLeft;
    bool m_hasPlacement = false;
    bool m_resizing = false;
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
    bool m_feedbackError = false;
    QString m_likeTrackKey;
    bool m_likeInFlight = false;
    QTimer m_feedbackTimer;
    QString m_lyricText;
    int m_lyricLine = -1;
    qreal m_lyricOverflow = 0.0;
    qreal m_lyricElapsedMs = 0.0;
    qreal m_lyricShift = 0.0;
    QTimer m_lyricTimer;
    QElapsedTimer m_lyricClock;
    bool m_manualDrag = false;
    QPoint m_dragOffset;
};
