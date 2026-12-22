#include "DesktopMiniPlayer.h"

#include "Engine.h"
#include "MusicLibrary.h"
#include "MusicPlayer.h"
#include "PlaybackQueue.h"

#include <QAbstractButton>
#include <QCloseEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>

namespace {
constexpr int MiniWidth = 432;
constexpr int MiniHeight = 164;
constexpr int FeedbackDurationMs = 4000;
constexpr auto LikeGenerationProperty = "_rhineMiniLikeGeneration";
constexpr auto LikeChangedProperty = "_rhineMiniLikeChanged";
constexpr auto LikeCompletionProperty = "_rhineMiniLikeCompletion";
constexpr auto LikeCallProperty = "_rhineMiniLikeCall";

QString clockText(qint64 milliseconds) {
    const qint64 totalSeconds = qMax<qint64>(0, milliseconds) / 1000;
    return QStringLiteral("%1:%2")
        .arg(totalSeconds / 60, 2, 10, QLatin1Char('0'))
        .arg(totalSeconds % 60, 2, 10, QLatin1Char('0'));
}
} // namespace

class MiniIconButton final : public QAbstractButton {
  public:
    enum class Kind { Back, Previous, Play, Next, Like };

    explicit MiniIconButton(Kind kind, QWidget *parent) : QAbstractButton(parent), m_kind(kind) {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
    }

    void setVisualState(bool playing, bool liked, bool likedKnown, bool syncing) {
        if (m_playing == playing && m_liked == liked && m_likedKnown == likedKnown && m_syncing == syncing) {
            return;
        }
        m_playing = playing;
        m_liked = liked;
        m_likedKnown = likedKnown;
        m_syncing = syncing;
        update();
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool hot = underMouse() || hasFocus();
        QColor fill = QColor(37, 40, 45);
        QColor edge = QColor(56, 61, 69);
        QColor ink(242, 240, 232);
        if (m_kind == Kind::Play) {
            fill = isDown() ? QColor(211, 207, 197) : QColor(242, 239, 228);
            edge = fill.darker(112);
            ink = QColor(24, 26, 30);
        } else if (m_kind == Kind::Like && m_liked) {
            fill = QColor(79, 36, 48);
            edge = QColor(143, 64, 86);
            ink = QColor(255, 128, 154);
        } else if (hot) {
            fill = QColor(52, 57, 65);
            edge = QColor(89, 97, 109);
        }
        if (isDown() && m_kind != Kind::Play) {
            fill = fill.darker(120);
        }
        if (!isEnabled()) {
            painter.setOpacity(0.34);
        }
        painter.setPen(QPen(edge, 1));
        painter.setBrush(fill);
        const qreal radius = m_kind == Kind::Play ? 21 : (m_kind == Kind::Back ? 9 : 17);
        painter.drawRoundedRect(bounds, radius, radius);

        painter.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        const QPointF center = bounds.center();
        if (m_kind == Kind::Back) {
            QFont labelFont = font();
            labelFont.setPixelSize(11);
            labelFont.setWeight(QFont::Medium);
            painter.setFont(labelFont);
            const QRectF arrowArea(bounds.left() + 8, bounds.top(), 16, bounds.height());
            QPainterPath arrow;
            arrow.moveTo(arrowArea.center().x() + 3, arrowArea.center().y() - 4);
            arrow.lineTo(arrowArea.center().x() - 1, arrowArea.center().y());
            arrow.lineTo(arrowArea.center().x() + 3, arrowArea.center().y() + 4);
            painter.drawPath(arrow);
            QRectF textArea = bounds.adjusted(25, 0, -5, 0);
            painter.drawText(textArea, Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("返回"));
            return;
        }
        if (m_kind == Kind::Play) {
            if (m_playing) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.drawRoundedRect(QRectF(center.x() - 6.5, center.y() - 7, 4.4, 14), 1.7, 1.7);
                painter.drawRoundedRect(QRectF(center.x() + 2.1, center.y() - 7, 4.4, 14), 1.7, 1.7);
            } else {
                QPainterPath triangle;
                triangle.moveTo(center.x() - 4.5, center.y() - 7);
                triangle.lineTo(center.x() + 6.5, center.y());
                triangle.lineTo(center.x() - 4.5, center.y() + 7);
                triangle.closeSubpath();
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.drawPath(triangle);
            }
            return;
        }
        if (m_kind == Kind::Previous || m_kind == Kind::Next) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(ink);
            QPainterPath triangle;
            if (m_kind == Kind::Previous) {
                painter.drawRoundedRect(QRectF(center.x() - 7, center.y() - 6, 2.2, 12), 1, 1);
                triangle.moveTo(center.x() + 6, center.y() - 6.5);
                triangle.lineTo(center.x() - 3.2, center.y());
                triangle.lineTo(center.x() + 6, center.y() + 6.5);
            } else {
                painter.drawRoundedRect(QRectF(center.x() + 4.8, center.y() - 6, 2.2, 12), 1, 1);
                triangle.moveTo(center.x() - 6, center.y() - 6.5);
                triangle.lineTo(center.x() + 3.2, center.y());
                triangle.lineTo(center.x() - 6, center.y() + 6.5);
            }
            triangle.closeSubpath();
            painter.drawPath(triangle);
            return;
        }
        // 心形：未知状态使用较淡的轮廓，不让轮廓暗示已收藏。
        if (!m_likedKnown) {
            painter.setOpacity(painter.opacity() * 0.55);
            painter.setPen(QPen(ink, 1.7, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
        }
        QPainterPath heart;
        const qreal x = center.x();
        const qreal y = center.y();
        heart.moveTo(x, y + 7);
        heart.cubicTo(x - 10, y + 1, x - 8, y - 8, x - 3, y - 5.8);
        heart.cubicTo(x - 1, y - 5.2, x, y - 3.8, x, y - 2.8);
        heart.cubicTo(x, y - 3.8, x + 1, y - 5.2, x + 3, y - 5.8);
        heart.cubicTo(x + 8, y - 8, x + 10, y + 1, x, y + 7);
        if (m_liked && m_likedKnown) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(ink);
        }
        painter.drawPath(heart);
    }

  private:
    Kind m_kind;
    bool m_playing = false;
    bool m_liked = false;
    bool m_likedKnown = false;
    bool m_syncing = false;
};

DesktopMiniPlayer::DesktopMiniPlayer(QWindow *mainWindow, Engine *engine, QWidget *parent)
    : QWidget(parent), m_mainWindow(mainWindow), m_engine(engine) {
    setObjectName(QStringLiteral("desktopMiniPlayer"));
    setWindowTitle(QStringLiteral("Rhine Mini 播放器"));
    setAccessibleName(QStringLiteral("Rhine Mini 播放器"));
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_TranslucentBackground);
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(MiniWidth, MiniHeight);
    setToolTip(QStringLiteral("拖动空白处移动 · Esc 返回完整播放器"));

    m_backButton = new MiniIconButton(MiniIconButton::Kind::Back, this);
    m_backButton->setObjectName(QStringLiteral("miniBackButton"));
    m_backButton->setAccessibleName(QStringLiteral("返回完整播放器"));
    m_backButton->setToolTip(QStringLiteral("返回完整播放器 (Esc)"));

    m_previousButton = new MiniIconButton(MiniIconButton::Kind::Previous, this);
    m_previousButton->setObjectName(QStringLiteral("miniPreviousButton"));
    m_previousButton->setAccessibleName(QStringLiteral("上一首"));
    m_previousButton->setToolTip(QStringLiteral("上一首"));

    m_playButton = new MiniIconButton(MiniIconButton::Kind::Play, this);
    m_playButton->setObjectName(QStringLiteral("miniPlayButton"));
    m_playButton->setAccessibleName(QStringLiteral("播放"));
    m_playButton->setToolTip(QStringLiteral("播放"));

    m_nextButton = new MiniIconButton(MiniIconButton::Kind::Next, this);
    m_nextButton->setObjectName(QStringLiteral("miniNextButton"));
    m_nextButton->setAccessibleName(QStringLiteral("下一首"));
    m_nextButton->setToolTip(QStringLiteral("下一首"));

    m_likeButton = new MiniIconButton(MiniIconButton::Kind::Like, this);
    m_likeButton->setObjectName(QStringLiteral("miniLikeButton"));
    m_likeButton->setAccessibleName(QStringLiteral("喜欢歌曲"));
    m_likeButton->setToolTip(QStringLiteral("喜欢歌曲"));

    setButtonGeometry();
    connect(m_backButton, &QAbstractButton::clicked, this, &DesktopMiniPlayer::leaveMini);
    connect(m_previousButton, &QAbstractButton::clicked, this, &DesktopMiniPlayer::triggerPrevious);
    connect(m_playButton, &QAbstractButton::clicked, this, &DesktopMiniPlayer::triggerPlay);
    connect(m_nextButton, &QAbstractButton::clicked, this, &DesktopMiniPlayer::triggerNext);
    connect(m_likeButton, &QAbstractButton::clicked, this, &DesktopMiniPlayer::triggerLike);

    m_feedbackTimer.setSingleShot(true);
    m_feedbackTimer.setInterval(FeedbackDurationMs);
    connect(&m_feedbackTimer, &QTimer::timeout, this, [this] {
        m_feedback.clear();
        if (m_active) {
            refresh();
        }
    });
    connectMusic();
    refresh();
}

DesktopMiniPlayer::~DesktopMiniPlayer() {
    if (m_active && m_engine) {
        m_engine->setMiniPlayerActive(false);
    }
}

void DesktopMiniPlayer::setButtonGeometry() {
    m_backButton->setGeometry(362, 12, 56, 28);
    m_previousButton->setGeometry(146, 102, 38, 44);
    m_playButton->setGeometry(190, 100, 48, 48);
    m_nextButton->setGeometry(246, 102, 38, 44);
    m_likeButton->setGeometry(302, 102, 38, 44);
    m_likeButton->raise();
}

void DesktopMiniPlayer::connectMusic() {
    if (!m_engine || !m_engine->app) {
        return;
    }
    auto &music = m_engine->app->music;
    connect(&music.player, &MusicPlayer::changed, this, [this] {
        if (m_active) {
            refresh();
        }
    });
    connect(&music, &MusicLibrary::invalidated, this, &DesktopMiniPlayer::onLibraryChanged);
    connect(&music, &MusicLibrary::favoriteFeedback, this, [this](const QString &message) {
        if (!m_active || message.isEmpty() || !m_engine || !m_engine->app || !m_likeInFlight ||
            m_likeTrackKey != m_trackKey) {
            return;
        }
        auto &music = m_engine->app->music;
        const bool synchronous = property(LikeCallProperty).toBool();
        if (!synchronous) {
            if (music.writeLoading || !property(LikeCompletionProperty).toBool()) {
                return;
            }
            if (message == QStringLiteral("已设为喜爱")) {
                const auto liked = music.songLiked(music.player.current);
                if (!liked.has_value() || !*liked) {
                    return;
                }
            } else if (message != music.status) {
                return;
            }
        }
        setFeedback(message);
        if (!synchronous) {
            const quint64 generation = property(LikeGenerationProperty).toULongLong();
            QTimer::singleShot(0, this, [this, generation] {
                if (!m_active || !m_likeInFlight || generation != property(LikeGenerationProperty).toULongLong() ||
                    m_likeTrackKey != m_trackKey || !m_engine || !m_engine->app) {
                    return;
                }
                auto &music = m_engine->app->music;
                if (music.writeLoading) {
                    return;
                }
                const bool changed = property(LikeChangedProperty).toBool();
                const bool hasFeedback = !m_feedback.isEmpty();
                m_likeInFlight = false;
                setProperty(LikeChangedProperty, false);
                setProperty(LikeCompletionProperty, false);
                if (!hasFeedback && changed) {
                    setFeedback(music.status);
                } else {
                    refresh();
                }
            });
        }
    });
}

bool DesktopMiniPlayer::enterMini() {
    if (m_active || !m_mainWindow || !m_engine || !m_engine->app) {
        return false;
    }
    m_savedVisibility = m_mainWindow->visibility();
    m_savedGeometry = m_mainWindow->geometry();
    m_hasSavedState = true;

    // 先显示 Mini 再隐藏主窗，避免托盘不可用的测试/会话中最后一个窗口关闭触发退出。
    m_savedQuitOnLastWindowClosed = QGuiApplication::quitOnLastWindowClosed();
    QGuiApplication::setQuitOnLastWindowClosed(false);
    m_active = true;
    m_manualDrag = false;
    refresh();
    emit activeChanged(true);

    QScreen *screen = QGuiApplication::screenAt(m_savedGeometry.center());
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen) {
        const QRect area = screen->availableGeometry();
        const int x = qMax(area.left() + 12, area.left() + area.width() - width() - 24);
        const int y = qMax(area.top() + 12, area.top() + area.height() - height() - 24);
        move(x, y);
    }
    show();
    raise();
    activateWindow();

    m_mainWindow->hide();
    m_engine->setVisible(false);
    m_engine->setMiniPlayerActive(true);
    return true;
}

void DesktopMiniPlayer::restoreMainWindow() {
    if (!m_mainWindow) {
        return;
    }
    if (!m_hasSavedState) {
        m_mainWindow->show();
        return;
    }
    switch (m_savedVisibility) {
    case QWindow::Maximized:
        m_mainWindow->showMaximized();
        break;
    case QWindow::FullScreen:
        m_mainWindow->showFullScreen();
        break;
    default:
        // 最小化时标题栏不可用；若由托盘/接口进入，则恢复到可用的普通窗口。
        m_mainWindow->showNormal();
        m_mainWindow->setGeometry(m_savedGeometry);
        break;
    }
    m_hasSavedState = false;
}

void DesktopMiniPlayer::leaveMini() {
    if (!m_active) {
        return;
    }
    m_active = false;
    m_manualDrag = false;
    ++m_coverRequest;
    m_requestedCover.clear();
    m_feedbackTimer.stop();
    m_feedback.clear();
    setProperty(LikeGenerationProperty, property(LikeGenerationProperty).toULongLong() + 1);
    setProperty(LikeChangedProperty, false);
    setProperty(LikeCompletionProperty, false);
    setProperty(LikeCallProperty, false);
    m_likeInFlight = false;
    m_likeTrackKey.clear();
    hide();

    restoreMainWindow();
    if (m_engine) {
        m_engine->setVisible(true);
        m_engine->setMiniPlayerActive(false);
    }
    if (m_mainWindow) {
        m_mainWindow->raise();
        m_mainWindow->requestActivate();
    }
    QGuiApplication::setQuitOnLastWindowClosed(m_savedQuitOnLastWindowClosed);
    emit activeChanged(false);
}

void DesktopMiniPlayer::closeEvent(QCloseEvent *event) {
    event->ignore();
    if (m_active) {
        leaveMini();
    }
}

void DesktopMiniPlayer::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        leaveMini();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space || event->key() == Qt::Key_MediaTogglePlayPause) {
        triggerPlay();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_MediaPrevious) {
        triggerPrevious();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_MediaNext) {
        triggerNext();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void DesktopMiniPlayer::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        if (windowHandle() && windowHandle()->startSystemMove()) {
            event->accept();
            return;
        }
        m_manualDrag = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void DesktopMiniPlayer::mouseMoveEvent(QMouseEvent *event) {
    if (m_manualDrag) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void DesktopMiniPlayer::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_manualDrag) {
        m_manualDrag = false;
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void DesktopMiniPlayer::requestCover(const QString &url) {
    if (!m_engine || url.isEmpty() || m_requestedCover == url || m_coverFailedFor == url) {
        return;
    }
    m_requestedCover = url;
    const quint64 serial = ++m_coverRequest;
    QPointer<DesktopMiniPlayer> self(this);
    m_engine->host.loadCover(
        url,
        [self, serial, url](QString key) {
            if (!self || self->m_coverRequest != serial) {
                return;
            }
            self->m_requestedCover.clear();
            self->m_coverKey = key;
            self->m_cover = (!key.isEmpty() && self->m_engine) ? self->m_engine->host.image(key) : QImage();
            self->m_coverFailedFor = self->m_cover.isNull() ? url : QString();
            if (self->m_active) {
                self->update();
            }
        },
        128);
}

void DesktopMiniPlayer::refresh() {
    if (!m_engine || !m_engine->app) {
        return;
    }
    auto &music = m_engine->app->music;
    auto &player = music.player;
    const QJsonObject &current = player.current;
    const bool hasTrack = !current.isEmpty();
    const QString trackKey = hasTrack
        ? current.value(QStringLiteral("provider")).toString() + '\n' + current.value(QStringLiteral("id")).toString() + '\n' +
              current.value(QStringLiteral("key")).toString()
        : QString();
    if (trackKey != m_trackKey) {
        m_trackKey = trackKey;
        m_feedback.clear();
        m_feedbackTimer.stop();
        m_likeInFlight = false;
        m_likeTrackKey.clear();
        setProperty(LikeGenerationProperty, property(LikeGenerationProperty).toULongLong() + 1);
        setProperty(LikeChangedProperty, false);
        setProperty(LikeCompletionProperty, false);
        setProperty(LikeCallProperty, false);
        m_requestedCover.clear();
        m_coverFailedFor.clear();
        m_coverKey.clear();
        m_cover = QImage();
        ++m_coverRequest;
    }

    m_title = hasTrack ? current.value(QStringLiteral("title")).toString() : QString();
    if (hasTrack && m_title.isEmpty()) {
        m_title = QStringLiteral("未知曲目");
    } else if (!hasTrack) {
        m_title = QStringLiteral("未在播放");
    }
    m_artist = hasTrack ? current.value(QStringLiteral("artist")).toString() : QString();
    if (hasTrack && m_artist.isEmpty()) {
        m_artist = QStringLiteral("未知歌手");
    } else if (!hasTrack) {
        m_artist = QStringLiteral("选择一首歌曲开始播放");
    }

    const QString coverUrl = hasTrack ? current.value(QStringLiteral("cover")).toString() : QString();
    const QString preparedKey = hasTrack ? player.coverImage : QString();
    if (!preparedKey.isEmpty() && preparedKey != m_coverKey) {
        QImage prepared = m_engine->host.image(preparedKey);
        if (!prepared.isNull()) {
            m_coverKey = preparedKey;
            m_cover = prepared;
        }
    }
    if (m_cover.isNull() && !coverUrl.isEmpty()) {
        requestCover(coverUrl);
    }

    const qint64 position = hasTrack ? qint64(player.state.value(QStringLiteral("position")).toDouble()) : 0;
    const qint64 duration = hasTrack ? qint64(player.state.value(QStringLiteral("duration")).toDouble()) : 0;
    const bool playingIntent = hasTrack && player.playIntent();
    const bool syncing = music.writeLoading;
    const bool canLike = canLikeCurrent();
    const std::optional<bool> liked = hasTrack ? music.songLiked(current) : std::nullopt;
    const bool likedKnown = liked.has_value();

    m_previousButton->setEnabled(hasTrack);
    m_nextButton->setEnabled(hasTrack);
    m_playButton->setEnabled(hasTrack);
    m_likeButton->setEnabled(canLike);
    m_playButton->setAccessibleName(playingIntent ? QStringLiteral("暂停") : QStringLiteral("播放"));
    m_playButton->setToolTip(!hasTrack ? QStringLiteral("暂无歌曲")
                                       : (playingIntent ? QStringLiteral("暂停") : QStringLiteral("播放")));
    m_previousButton->setToolTip(hasTrack ? QStringLiteral("上一首") : QStringLiteral("暂无歌曲"));
    m_nextButton->setToolTip(hasTrack ? QStringLiteral("下一首") : QStringLiteral("暂无歌曲"));

    QString likeTip;
    if (!hasTrack) {
        likeTip = QStringLiteral("暂无歌曲");
    } else if (current.value(QStringLiteral("kind")).toString() != QLatin1String("song")) {
        likeTip = QStringLiteral("当前项目不可喜欢");
    } else if (!canLike && syncing) {
        likeTip = QStringLiteral("正在同步喜欢状态");
    } else if (!canLike) {
        likeTip = QStringLiteral("当前账号或服务不可喜欢歌曲");
    } else if (!likedKnown) {
        likeTip = QStringLiteral("喜欢状态未知，点击后由音乐服务确认");
    } else if (*liked) {
        likeTip = QStringLiteral("取消喜欢");
    } else {
        likeTip = QStringLiteral("喜欢歌曲");
    }
    m_likeButton->setToolTip(likeTip);
    m_likeButton->setAccessibleName(likeTip);
    m_likeButton->setAccessibleDescription(likedKnown
        ? (*liked ? QStringLiteral("已喜欢") : QStringLiteral("未喜欢"))
        : QStringLiteral("喜欢状态未知"));
    m_playButton->setVisualState(playingIntent, false, false, false);
    m_likeButton->setVisualState(false, likedKnown && *liked, likedKnown, syncing);

    m_status.clear();
    if (syncing) {
        m_status = QStringLiteral("同步中…");
    } else if (!m_feedback.isEmpty()) {
        m_status = m_feedback;
    } else if (!hasTrack) {
        m_status = QStringLiteral("未在播放");
    } else if (player.loading) {
        m_status = QStringLiteral("加载中…");
    } else if (player.failed) {
        m_status = QStringLiteral("播放失败");
    }

    QString accessible = m_title + QStringLiteral("，") + m_artist + QStringLiteral("，") +
                         clockText(position) + QStringLiteral(" / ") + clockText(duration);
    if (!m_status.isEmpty()) {
        accessible += QStringLiteral("，") + m_status;
    }
    setAccessibleDescription(accessible);
    if (hasTrack) {
        setWindowTitle(m_title + QStringLiteral(" — Rhine Mini 播放器"));
    } else {
        setWindowTitle(QStringLiteral("Rhine Mini 播放器"));
    }
    update();
}

bool DesktopMiniPlayer::canLikeCurrent() const {
    if (!m_engine || !m_engine->app) {
        return false;
    }
    auto &music = m_engine->app->music;
    const QJsonObject &current = music.player.current;
    if (current.isEmpty() || current.value(QStringLiteral("kind")).toString() != QLatin1String("song") ||
        music.writeLoading || !music.canMutate(QStringLiteral("/like")) ||
        current.value(QStringLiteral("provider")).toString() != music.provider) {
        return false;
    }
    return music.isSiren() || !music.uid.isEmpty() ||
           (music.isLocal() && current.value(QStringLiteral("kind")).toString() == QLatin1String("song"));
}

void DesktopMiniPlayer::setFeedback(const QString &text) {
    m_feedback = text;
    if (m_feedback.isEmpty()) {
        m_feedbackTimer.stop();
    } else {
        m_feedbackTimer.start();
    }
    if (m_active) {
        refresh();
    }
}

void DesktopMiniPlayer::onLibraryChanged() {
    if (!m_active || !m_engine || !m_engine->app) {
        return;
    }
    auto &music = m_engine->app->music;
    if (m_likeInFlight && m_likeTrackKey == m_trackKey && !music.writeLoading) {
        setProperty(LikeChangedProperty, true);
        setProperty(LikeCompletionProperty, true);
        const quint64 generation = property(LikeGenerationProperty).toULongLong();
        QTimer::singleShot(0, this, [this, generation] {
            if (!m_active || !m_likeInFlight || generation != property(LikeGenerationProperty).toULongLong() ||
                m_likeTrackKey != m_trackKey || !m_engine || !m_engine->app) {
                return;
            }
            auto &music = m_engine->app->music;
            if (music.writeLoading) {
                return;
            }
            const bool changed = property(LikeChangedProperty).toBool();
            const bool hasFeedback = !m_feedback.isEmpty();
            m_likeInFlight = false;
            setProperty(LikeChangedProperty, false);
            setProperty(LikeCompletionProperty, false);
            if (!hasFeedback && changed) {
                setFeedback(music.status);
            } else {
                refresh();
            }
        });
    }
    refresh();
}

void DesktopMiniPlayer::triggerPlay() {
    if (!m_engine || !m_engine->app) {
        return;
    }
    auto &player = m_engine->app->music.player;
    if (player.current.isEmpty()) {
        return;
    }
    player.toggle();
}

void DesktopMiniPlayer::triggerPrevious() {
    if (!m_engine || !m_engine->app) {
        return;
    }
    auto &player = m_engine->app->music.player;
    if (player.current.isEmpty()) {
        return;
    }
    player.next(-1);
}

void DesktopMiniPlayer::triggerNext() {
    if (!m_engine || !m_engine->app) {
        return;
    }
    auto &player = m_engine->app->music.player;
    if (player.current.isEmpty()) {
        return;
    }
    player.next(1);
}

void DesktopMiniPlayer::triggerLike() {
    if (!m_engine || !m_engine->app || m_likeInFlight || !canLikeCurrent()) {
        return;
    }
    auto &music = m_engine->app->music;
    const quint64 generation = property(LikeGenerationProperty).toULongLong() + 1;
    setProperty(LikeGenerationProperty, generation);
    setProperty(LikeChangedProperty, false);
    setProperty(LikeCompletionProperty, false);
    setProperty(LikeCallProperty, true);
    m_feedback.clear();
    m_feedbackTimer.stop();
    m_likeInFlight = true;
    m_likeTrackKey = m_trackKey;
    music.like(music.player.current);
    setProperty(LikeCallProperty, false);
    QTimer::singleShot(0, this, [this, generation] {
        if (!m_active || !m_likeInFlight || generation != property(LikeGenerationProperty).toULongLong() ||
            m_likeTrackKey != m_trackKey || !m_engine || !m_engine->app) {
            return;
        }
        auto &music = m_engine->app->music;
        if (music.writeLoading) {
            return;
        }
        const bool changed = property(LikeChangedProperty).toBool();
        const bool hasFeedback = !m_feedback.isEmpty();
        m_likeInFlight = false;
        setProperty(LikeChangedProperty, false);
        setProperty(LikeCompletionProperty, false);
        if (!hasFeedback && changed) {
            setFeedback(music.status);
        } else {
            refresh();
        }
    });
}

void DesktopMiniPlayer::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);

    const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath background;
    background.addRoundedRect(outer, 16, 16);
    QLinearGradient shade(outer.topLeft(), outer.bottomRight());
    shade.setColorAt(0, QColor(33, 35, 41));
    shade.setColorAt(1, QColor(22, 24, 28));
    painter.fillPath(background, shade);
    painter.setPen(QPen(QColor(72, 77, 88), 1));
    painter.drawPath(background);

    const QRectF coverRect(14, 18, 116, 116);
    QPainterPath clip;
    clip.addRoundedRect(coverRect, 11, 11);
    painter.save();
    painter.setClipPath(clip);
    if (!m_cover.isNull()) {
        const QSize scaled = m_cover.size().scaled(coverRect.size().toSize(), Qt::KeepAspectRatioByExpanding);
        const QRect source((m_cover.width() - scaled.width()) / 2, (m_cover.height() - scaled.height()) / 2,
                           scaled.width(), scaled.height());
        painter.drawImage(coverRect, m_cover, source);
    } else {
        QLinearGradient placeholder(coverRect.topLeft(), coverRect.bottomRight());
        placeholder.setColorAt(0, QColor(63, 72, 89));
        placeholder.setColorAt(1, QColor(37, 43, 55));
        painter.fillRect(coverRect, placeholder);
        const QPointF c = coverRect.center();
        painter.setPen(QPen(QColor(189, 199, 217, 150), 1.4));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(c, 30, 30);
        painter.drawEllipse(c, 21, 21);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(226, 231, 240, 185));
        painter.drawEllipse(c, 4.5, 4.5);
        QPainterPath note;
        note.moveTo(c.x() + 10, c.y() - 15);
        note.lineTo(c.x() + 10, c.y() + 6);
        note.cubicTo(c.x() + 8, c.y() + 2, c.x() + 1, c.y() + 4, c.x() + 3, c.y() + 9);
        note.cubicTo(c.x() + 5, c.y() + 13, c.x() + 11, c.y() + 10, c.x() + 10, c.y() + 5);
        painter.setPen(QPen(QColor(226, 231, 240, 185), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(note);
    }
    painter.restore();
    painter.setPen(QPen(QColor(255, 255, 255, 24), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(coverRect.adjusted(0.5, 0.5, -0.5, -0.5), 11, 11);

    const QRectF titleRect(146, 16, 208, 24);
    QFont titleFont = font();
    titleFont.setPixelSize(15);
    titleFont.setWeight(QFont::DemiBold);
    painter.setFont(titleFont);
    painter.setPen(QColor(245, 243, 236));
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(titleFont).elidedText(m_title, Qt::ElideRight, int(titleRect.width())));

    const QRectF artistRect(146, 44, 272, 19);
    QFont artistFont = font();
    artistFont.setPixelSize(12);
    painter.setFont(artistFont);
    painter.setPen(QColor(173, 179, 192));
    painter.drawText(artistRect, Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(artistFont).elidedText(m_artist, Qt::ElideRight, int(artistRect.width())));

    const QRectF trackRect(146, 75, 272, 4);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(61, 66, 76));
    painter.drawRoundedRect(trackRect, 2, 2);
    const double progress = [this] {
        if (!m_engine || !m_engine->app) {
            return 0.;
        }
        auto &player = m_engine->app->music.player;
        if (player.current.isEmpty()) {
            return 0.;
        }
        const double duration = player.state.value(QStringLiteral("duration")).toDouble();
        if (duration <= 0) {
            return 0.;
        }
        const double position = player.state.value(QStringLiteral("position")).toDouble();
        return qBound(0., position / duration, 1.);
    }();
    if (progress > 0) {
        painter.setBrush(QColor(238, 232, 215));
        painter.drawRoundedRect(QRectF(trackRect.left(), trackRect.top(), trackRect.width() * progress, trackRect.height()), 2, 2);
    }

    QFont timeFont = font();
    timeFont.setPixelSize(10);
    painter.setFont(timeFont);
    painter.setPen(QColor(146, 153, 166));
    qint64 positionMs = 0;
    qint64 durationMs = 0;
    if (m_engine && m_engine->app && !m_engine->app->music.player.current.isEmpty()) {
        const auto &state = m_engine->app->music.player.state;
        positionMs = qint64(state.value(QStringLiteral("position")).toDouble());
        durationMs = qint64(state.value(QStringLiteral("duration")).toDouble());
    }
    const QRectF timeRect(146, 84, 272, 14);
    painter.drawText(timeRect, Qt::AlignLeft | Qt::AlignVCenter, clockText(positionMs));
    painter.drawText(timeRect, Qt::AlignRight | Qt::AlignVCenter, clockText(durationMs));

    if (!m_status.isEmpty()) {
        QFont statusFont = font();
        statusFont.setPixelSize(10);
        painter.setFont(statusFont);
        painter.setPen(QColor(166, 173, 186));
        const QRectF statusRect(349, 102, 69, 44);
        const QString status = QFontMetrics(statusFont).elidedText(m_status, Qt::ElideRight, int(statusRect.width()));
        painter.drawText(statusRect, Qt::AlignRight | Qt::AlignVCenter, status);
    }
}
