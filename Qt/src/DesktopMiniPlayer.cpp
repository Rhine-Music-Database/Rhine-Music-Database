#include "DesktopMiniPlayer.h"

#include "Engine.h"
#include "LyricsController.h"
#include "MusicLibrary.h"
#include "MusicPlayer.h"
#include "PlaybackQueue.h"
#include "SettingsSchema.h"

#include <QAbstractButton>
#include <QCloseEvent>
#include <QEnterEvent>
#include <QEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStyleHints>

#include <cmath>

namespace {
constexpr int MiniWidth = 400;
constexpr int MiniHeight = 64;
constexpr int MiniSquareSize = 300;
constexpr int MiniWideWidth = 520;
constexpr int MiniWideHeight = 300;
constexpr qreal CompactRadius = 12.0;
constexpr qreal CardRadius = 18.0;
constexpr qreal CornerSize = 14.0;
constexpr qreal ResizeHysteresis = 18.0;
constexpr int FeedbackDurationMs = 4000;
constexpr int LyricPx = 12;
constexpr int LyricTimerIntervalMs = 30;
constexpr qreal LyricHoldMs = 360.0;
constexpr qreal LyricSpeed = 32.0;
constexpr qreal CompactSecondaryWidth = 126.0;
constexpr auto LikeGenerationProperty = "_rhineMiniLikeGeneration";
constexpr auto LikeChangedProperty = "_rhineMiniLikeChanged";
constexpr auto LikeCompletionProperty = "_rhineMiniLikeCompletion";
constexpr auto LikeCallProperty = "_rhineMiniLikeCall";

QFont lyricFont(const QFont &base) {
    QFont result = base;
    result.setPixelSize(LyricPx);
    result.setWeight(QFont::Medium);
    return result;
}

QString clockText(qint64 milliseconds) {
    const qint64 totalSeconds = qMax<qint64>(0, milliseconds) / 1000;
    return QStringLiteral("%1:%2")
        .arg(totalSeconds / 60, 2, 10, QLatin1Char('0'))
        .arg(totalSeconds % 60, 2, 10, QLatin1Char('0'));
}

bool feedbackIsError(const QString &text) {
    return text != QStringLiteral("正在同步喜爱…") && text != QStringLiteral("已设为喜爱") &&
           text != QStringLiteral("已设为喜爱，请在 Apple Music 中取消") && text != QStringLiteral("已加入喜欢的歌曲") &&
           text != QStringLiteral("已从喜欢的歌曲移除");
}

QString activeLyricText(const LyricsController &lyrics, const QJsonObject &track, double positionMs,
                        int &selectedLine) {
    selectedLine = -1;
    const QJsonObject document = lyrics.document();
    const QString timing = document.value(QStringLiteral("timing")).toString();
    if (lyrics.status != QLatin1String("ready") || !LyricsController::validDocument(document) ||
        (timing != QLatin1String("line") && timing != QLatin1String("word"))) {
        return {};
    }
    const QString owner = LyricsController::trackKey(track);
    if (owner.isEmpty() || document.value(QStringLiteral("trackKey")).toString() != owner ||
        (!lyrics.currentKey.isEmpty() && lyrics.currentKey != owner)) {
        return {};
    }
    const QJsonArray lines = document.value(QStringLiteral("lines")).toArray();
    const int lineCount = int(lines.size());
    const int active = LyricsController::activeLineIndex(document, positionMs, lyrics.offsetMs);
    const auto normalized = [&lines](int index) {
        return lines.at(index).toObject().value(QStringLiteral("text")).toString().simplified();
    };
    if (active >= 0) {
        for (int index = qMin(active, lineCount - 1); index >= 0; --index) {
            const QString text = normalized(index);
            if (!text.isEmpty()) {
                selectedLine = index;
                return text;
            }
        }
    }
    for (int index = qMax(0, active + 1); index < lineCount; ++index) {
        const QString text = normalized(index);
        if (!text.isEmpty()) {
            selectedLine = index;
            return text;
        }
    }
    return {};
}

struct Palette {
    DesktopMiniPlayer::Appearance appearance = DesktopMiniPlayer::Appearance::Glass;
    QColor surfaceTop, surfaceMid, surfaceBottom, surfaceGlow, surfaceShade, surfaceSheen;
    QColor rimTop, rimMid, rimBottom, lip, textureLight, textureDark;
    QColor title, secondary, status, error, track, progressStart, progressMid, progressEnd, time, timeMuted;
    QColor primaryTop, primaryMid, primaryBottom, primaryHoverTop, primaryHoverMid, primaryHoverBottom;
    QColor primaryDownTop, primaryDownMid, primaryDownBottom, primaryInk, primaryRimTop, primaryRimMid, primaryRimBottom;
    QColor primaryGloss, primaryShadow, primaryHalo, primaryFocus, primaryDisabledStroke, primaryDisabledFill, primaryDisabledInk;
    QColor icon, iconHover, iconDown, iconDisabled;
    QColor secondaryHoverFill, secondaryHoverEdge, secondaryDownFill, secondaryDownEdge;
    QColor secondaryFocusStroke, secondaryFocusFill, secondaryDisabledFill;
    QColor likeGlow, likeFilledTop, likeFilledMid, likeFilledBottom, likeFilledRim;
    QColor likeHoverFill, likeHoverEdge, likeDownFill, likeDownEdge, likeGlowHover, likeGlowDown;
    QColor likeInk, likeDisabledInk, likeDisabledFill, unknownInk, unknownFill, syncArc;
    QColor coverTop, coverMid, coverBottom, coverGlow, coverLine, coverNote, coverNoteShadow, coverLift, coverEdgeTop, coverEdgeBottom;
    QColor coverVeilLight, coverVeilDark;
};
const Palette &paletteFor(DesktopMiniPlayer::Appearance appearance);

const QImage &frostTexture(const QSize &size, DesktopMiniPlayer::Appearance appearance) {
    static QHash<qint64, QImage> textures;
    const qint64 key = (qint64(size.width()) << 40) | (qint64(size.height()) << 4) | int(appearance);
    const auto found = textures.constFind(key);
    if (found != textures.constEnd()) {
        return found.value();
    }
    const Palette &p = paletteFor(appearance);
    QImage texture(size, QImage::Format_ARGB32);
    texture.fill(Qt::transparent);
    quint32 state = 0x9e3779b9u ^ quint32(size.width() * 73856093u) ^ quint32(size.height() * 19349663u);
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            state = state * 1664525u + 1013904223u;
            const quint32 value = state >> 24;
            if (value < 12) {
                state = state * 1664525u + 1013904223u;
                if (appearance == DesktopMiniPlayer::Appearance::Glass) {
                    texture.setPixel(x, y, qRgba(204, 231, 255, 5 + int((state >> 24) % 10)));
                } else {
                    QColor c = p.textureLight;
                    c.setAlpha(qMax(0, c.alpha() - 5 + int((state >> 24) % 10)));
                    texture.setPixel(x, y, c.rgba());
                }
            } else if (value > 243) {
                state = state * 1664525u + 1013904223u;
                if (appearance == DesktopMiniPlayer::Appearance::Glass) {
                    texture.setPixel(x, y, qRgba(3, 11, 23, 6 + int((state >> 24) % 8)));
                } else {
                    QColor c = p.textureDark;
                    c.setAlpha(qMax(0, c.alpha() - 4 + int((state >> 24) % 8)));
                    texture.setPixel(x, y, c.rgba());
                }
            }
        }
    }
    return textures.insert(key, texture).value();
}

void paintGlassSurface(QPainter &painter, const QRectF &bounds, qreal radius) {
    const QRectF surface = bounds.adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath shape;
    shape.addRoundedRect(surface, radius, radius);

    painter.save();
    painter.setPen(Qt::NoPen);
    QLinearGradient base(surface.topLeft(), surface.bottomRight());
    base.setColorAt(0.0, QColor(20, 32, 49, 242));
    base.setColorAt(0.44, QColor(16, 28, 44, 244));
    base.setColorAt(1.0, QColor(23, 36, 54, 247));
    painter.fillPath(shape, base);

    painter.setClipPath(shape);
    const qreal glowRadius = qMax(surface.width() * 0.55, surface.height() * 0.92);
    QRadialGradient cold(QPointF(surface.left() + surface.width() * 0.16, surface.top() - surface.height() * 0.08),
                         glowRadius);
    cold.setColorAt(0.0, QColor(122, 192, 240, 36));
    cold.setColorAt(0.36, QColor(85, 153, 221, 18));
    cold.setColorAt(0.72, QColor(59, 112, 177, 5));
    cold.setColorAt(1.0, QColor(40, 88, 150, 0));
    painter.fillRect(surface, cold);

    const qreal shadeRadius = qMax(surface.width() * 0.58, surface.height() * 0.74);
    QRadialGradient depth(QPointF(surface.right(), surface.bottom()), shadeRadius);
    depth.setColorAt(0.0, QColor(2, 8, 18, 72));
    depth.setColorAt(0.55, QColor(4, 12, 24, 30));
    depth.setColorAt(1.0, QColor(4, 12, 24, 0));
    painter.fillRect(surface, depth);

    const qreal sheenHeight = qMin(surface.height() * 0.48, 44.0);
    QLinearGradient sheen(surface.topLeft(), QPointF(surface.left(), surface.top() + sheenHeight));
    sheen.setColorAt(0.0, QColor(220, 242, 255, 22));
    sheen.setColorAt(0.32, QColor(186, 227, 255, 9));
    sheen.setColorAt(1.0, QColor(186, 227, 255, 0));
    painter.fillRect(QRectF(surface.left(), surface.top(), surface.width(), sheenHeight), sheen);
    painter.drawImage(surface.topLeft(), frostTexture(surface.size().toSize(), DesktopMiniPlayer::Appearance::Glass));
    painter.restore();

    painter.save();
    QLinearGradient rim(surface.topLeft(), surface.bottomRight());
    rim.setColorAt(0.0, QColor(234, 248, 255, 130));
    rim.setColorAt(0.22, QColor(179, 219, 247, 68));
    rim.setColorAt(0.55, QColor(119, 157, 193, 40));
    rim.setColorAt(1.0, QColor(147, 184, 221, 66));
    QPen rimPen(QBrush(rim), 1.0);
    rimPen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(rimPen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape);

    const qreal lipInset = 1.2;
    const qreal lipLeft = surface.left() + radius * 1.08;
    const qreal lipRight = surface.right() - radius * 1.08;
    QLinearGradient lip(lipLeft, surface.top() + lipInset, lipRight, surface.top() + lipInset);
    lip.setColorAt(0.0, QColor(235, 250, 255, 0));
    lip.setColorAt(0.10, QColor(235, 250, 255, 55));
    lip.setColorAt(0.50, QColor(213, 239, 255, 46));
    lip.setColorAt(0.88, QColor(189, 227, 255, 28));
    lip.setColorAt(1.0, QColor(189, 227, 255, 0));
    painter.setPen(QPen(QBrush(lip), 1.15, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(lipLeft, surface.top() + lipInset), QPointF(lipRight, surface.top() + lipInset));
    painter.restore();
}

void paintRhineSurface(QPainter &painter, const QRectF &bounds, qreal radius, const Palette &p) {
    const QRectF surface = bounds.adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath shape;
    shape.addRoundedRect(surface, radius, radius);
    painter.save();
    painter.setPen(Qt::NoPen);
    QLinearGradient base(surface.topLeft(), surface.bottomRight());
    base.setColorAt(0.0, p.surfaceTop);
    base.setColorAt(0.48, p.surfaceMid);
    base.setColorAt(1.0, p.surfaceBottom);
    painter.fillPath(shape, base);
    painter.setClipPath(shape);
    QRadialGradient ambient(QPointF(surface.left() + surface.width() * 0.14, surface.top() - surface.height() * 0.10),
                            qMax(surface.width() * 0.55, surface.height() * 0.95));
    ambient.setColorAt(0.0, p.surfaceGlow);
    ambient.setColorAt(0.48, QColor(p.surfaceGlow.red(), p.surfaceGlow.green(), p.surfaceGlow.blue(), p.surfaceGlow.alpha() / 3));
    ambient.setColorAt(1.0, QColor(p.surfaceGlow.red(), p.surfaceGlow.green(), p.surfaceGlow.blue(), 0));
    painter.fillRect(surface, ambient);
    QRadialGradient shade(QPointF(surface.right(), surface.bottom()), qMax(surface.width() * 0.56, surface.height() * 0.74));
    shade.setColorAt(0.0, p.surfaceShade);
    shade.setColorAt(1.0, QColor(p.surfaceShade.red(), p.surfaceShade.green(), p.surfaceShade.blue(), 0));
    painter.fillRect(surface, shade);
    const qreal sheenHeight = qMin(surface.height() * 0.46, 42.0);
    QLinearGradient sheen(surface.topLeft(), QPointF(surface.left(), surface.top() + sheenHeight));
    sheen.setColorAt(0.0, p.surfaceSheen);
    sheen.setColorAt(1.0, QColor(p.surfaceSheen.red(), p.surfaceSheen.green(), p.surfaceSheen.blue(), 0));
    painter.fillRect(QRectF(surface.left(), surface.top(), surface.width(), sheenHeight), sheen);
    painter.drawImage(surface.topLeft(), frostTexture(surface.size().toSize(), p.appearance));
    painter.restore();

    painter.save();
    QLinearGradient rim(surface.topLeft(), surface.bottomRight());
    rim.setColorAt(0.0, p.rimTop);
    rim.setColorAt(0.30, p.rimMid);
    rim.setColorAt(0.70, p.rimMid);
    rim.setColorAt(1.0, p.rimBottom);
    painter.setPen(QPen(QBrush(rim), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape);
    const qreal lipInset = 1.0;
    const qreal lipLeft = surface.left() + radius + 2.0;
    const qreal lipRight = surface.right() - radius - 2.0;
    QLinearGradient lip(lipLeft, surface.top() + lipInset, lipRight, surface.top() + lipInset);
    lip.setColorAt(0.0, QColor(p.lip.red(), p.lip.green(), p.lip.blue(), 0));
    lip.setColorAt(0.16, p.lip);
    lip.setColorAt(0.84, QColor(p.lip.red(), p.lip.green(), p.lip.blue(), p.lip.alpha() * 2 / 3));
    lip.setColorAt(1.0, QColor(p.lip.red(), p.lip.green(), p.lip.blue(), 0));
    painter.setPen(QPen(QBrush(lip), 1.0, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(lipLeft, surface.top() + lipInset), QPointF(lipRight, surface.top() + lipInset));
    painter.restore();
}

void paintFrostCover(QPainter &painter, const QRectF &rect, qreal radius) {
    QPainterPath clip;
    clip.addRoundedRect(rect, radius, radius);
    painter.save();
    painter.setClipPath(clip);
    QLinearGradient sky(rect.topLeft(), rect.bottomRight());
    sky.setColorAt(0.0, QColor(75, 114, 153));
    sky.setColorAt(0.48, QColor(41, 75, 107));
    sky.setColorAt(1.0, QColor(22, 45, 73));
    painter.fillRect(rect, sky);
    QRadialGradient frost(QPointF(rect.left() + rect.width() * 0.24, rect.top() + rect.height() * 0.14),
                          rect.width() * 0.84);
    frost.setColorAt(0.0, QColor(213, 238, 255, 78));
    frost.setColorAt(0.46, QColor(126, 196, 246, 20));
    frost.setColorAt(1.0, QColor(80, 153, 222, 0));
    painter.fillRect(rect, frost);
    painter.save();
    painter.setBrush(Qt::NoBrush);
    const QPointF disc(rect.right() - rect.width() * 0.18, rect.bottom() + rect.height() * 0.02);
    for (int i = 0; i < 5; ++i) {
        const qreal ring = rect.width() * (0.24 + i * 0.086);
        painter.setPen(QPen(QColor(203, 232, 255, 24 - i * 3), 1.0));
        painter.drawEllipse(disc, ring, ring);
    }
    painter.restore();
    QLinearGradient ribbon(rect.left(), rect.top(), rect.right(), rect.bottom());
    ribbon.setColorAt(0.0, QColor(233, 247, 255, 0));
    ribbon.setColorAt(0.48, QColor(233, 247, 255, 18));
    ribbon.setColorAt(0.58, QColor(233, 247, 255, 7));
    ribbon.setColorAt(1.0, QColor(233, 247, 255, 0));
    painter.fillRect(rect, ribbon);
    const qreal scale = rect.width() / 100.0;
    const QPointF center = rect.center();
    QRadialGradient halo(center, rect.width() * 0.36);
    halo.setColorAt(0.0, QColor(205, 237, 255, 44));
    halo.setColorAt(0.56, QColor(156, 214, 252, 16));
    halo.setColorAt(1.0, QColor(120, 190, 245, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(halo);
    painter.drawEllipse(center, rect.width() * 0.36, rect.width() * 0.36);
    painter.save();
    painter.translate(center.x(), center.y() + scale);
    painter.scale(scale, scale);
    QLinearGradient noteInk(-18, -21, 18, 18);
    noteInk.setColorAt(0.0, QColor(244, 252, 255, 244));
    noteInk.setColorAt(0.55, QColor(209, 237, 255, 235));
    noteInk.setColorAt(1.0, QColor(165, 217, 253, 226));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(5, 16, 32, 54));
    for (int ix : {-10, 10}) {
        painter.save();
        painter.translate(ix, ix < 0 ? 15.2 : 6.2);
        painter.rotate(-18);
        painter.drawEllipse(QPointF(0, 0), 6.8, 4.9);
        painter.restore();
    }
    painter.setPen(QPen(QColor(209, 237, 255, 230), 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(QPointF(-3.9, 12.4), QPointF(-3.9, -10.8));
    painter.drawLine(QPointF(16.1, 3.4), QPointF(16.1, -19.8));
    painter.setPen(Qt::NoPen);
    painter.setBrush(noteInk);
    QPainterPath beam;
    beam.moveTo(-5.3, -11.4);
    beam.lineTo(17.5, -20.4);
    beam.lineTo(17.5, -16.0);
    beam.lineTo(-5.3, -7.0);
    beam.closeSubpath();
    painter.drawPath(beam);
    for (int ix : {-10, 10}) {
        painter.save();
        painter.translate(ix, ix < 0 ? 13 : 4);
        painter.rotate(-18);
        painter.drawEllipse(QPointF(0, 0), 6.6, 4.7);
        painter.restore();
    }
    painter.restore();
    QLinearGradient lift(rect.topLeft(), QPointF(rect.left(), rect.top() + rect.height() * 0.42));
    lift.setColorAt(0.0, QColor(225, 246, 255, 27));
    lift.setColorAt(1.0, QColor(225, 246, 255, 0));
    painter.fillRect(rect, lift);
    painter.restore();
    const QRectF border = rect.adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath outline;
    outline.addRoundedRect(border, radius - 0.5, radius - 0.5);
    QLinearGradient edge(border.topLeft(), border.bottomRight());
    edge.setColorAt(0.0, QColor(235, 249, 255, 110));
    edge.setColorAt(0.42, QColor(154, 211, 252, 48));
    edge.setColorAt(1.0, QColor(112, 159, 204, 70));
    painter.setPen(QPen(QBrush(edge), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(outline);
}

void paintRhineCover(QPainter &painter, const QRectF &rect, qreal radius, const Palette &p) {
    QPainterPath clip;
    clip.addRoundedRect(rect, radius, radius);
    painter.save();
    painter.setClipPath(clip);
    QLinearGradient base(rect.topLeft(), rect.bottomRight());
    base.setColorAt(0.0, p.coverTop);
    base.setColorAt(0.50, p.coverMid);
    base.setColorAt(1.0, p.coverBottom);
    painter.fillRect(rect, base);
    const QPointF light(rect.left() + rect.width() * 0.20, rect.top() + rect.height() * 0.18);
    QRadialGradient glow(light, rect.width() * 0.78);
    glow.setColorAt(0.0, p.coverGlow);
    glow.setColorAt(1.0, QColor(p.coverGlow.red(), p.coverGlow.green(), p.coverGlow.blue(), 0));
    painter.fillRect(rect, glow);
    painter.save();
    painter.setBrush(Qt::NoBrush);
    const QPointF disc(rect.right() - rect.width() * 0.06, rect.bottom() + rect.height() * 0.06);
    for (int i = 0; i < 5; ++i) {
        const qreal ring = rect.width() * (0.24 + i * 0.095);
        QColor line = p.coverLine;
        line.setAlpha(qMax(8, p.coverLine.alpha() - i * 9));
        painter.setPen(QPen(line, 1.0));
        painter.drawEllipse(disc, ring, ring);
    }
    painter.restore();
    const qreal scale = rect.width() / 100.0;
    const QPointF center = rect.center();
    painter.save();
    painter.translate(center.x(), center.y() + scale);
    painter.scale(scale, scale);
    painter.setPen(Qt::NoPen);
    painter.setBrush(p.coverNoteShadow);
    for (int ix : {-10, 10}) {
        painter.save();
        painter.translate(ix, ix < 0 ? 14 : 5);
        painter.rotate(-18);
        painter.drawEllipse(QPointF(0, 0), 6.8, 4.9);
        painter.restore();
    }
    painter.setPen(QPen(p.coverNote, 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(QPointF(-4.0, 11.4), QPointF(-4.0, -11.8));
    painter.drawLine(QPointF(16.0, 2.4), QPointF(16.0, -20.8));
    painter.setPen(Qt::NoPen);
    painter.setBrush(p.coverNote);
    QPainterPath beam;
    beam.moveTo(-5.4, -12.4);
    beam.lineTo(17.4, -21.4);
    beam.lineTo(17.4, -17.0);
    beam.lineTo(-5.4, -8.0);
    beam.closeSubpath();
    painter.drawPath(beam);
    for (int ix : {-10, 10}) {
        painter.save();
        painter.translate(ix, ix < 0 ? 12 : 3);
        painter.rotate(-18);
        painter.drawEllipse(QPointF(0, 0), 6.6, 4.7);
        painter.restore();
    }
    painter.restore();
    QLinearGradient lift(rect.topLeft(), QPointF(rect.left(), rect.top() + rect.height() * 0.44));
    lift.setColorAt(0.0, p.coverLift);
    lift.setColorAt(1.0, QColor(p.coverLift.red(), p.coverLift.green(), p.coverLift.blue(), 0));
    painter.fillRect(rect, lift);
    painter.restore();
    const QRectF border = rect.adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath outline;
    outline.addRoundedRect(border, radius - 0.5, radius - 0.5);
    QLinearGradient edge(border.topLeft(), border.bottomRight());
    edge.setColorAt(0.0, p.coverEdgeTop);
    edge.setColorAt(1.0, p.coverEdgeBottom);
    painter.setPen(QPen(QBrush(edge), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(outline);
}

const Palette &paletteFor(DesktopMiniPlayer::Appearance appearance) {
    auto rgb = [](int r, int g, int b, int a = 255) { return QColor(r, g, b, a); };
    static const Palette glass{
        .appearance = DesktopMiniPlayer::Appearance::Glass,
        .surfaceTop = rgb(20, 32, 49, 242), .surfaceMid = rgb(16, 28, 44, 244), .surfaceBottom = rgb(23, 36, 54, 247),
        .surfaceGlow = rgb(85, 153, 221, 18), .surfaceShade = rgb(4, 12, 24, 38), .surfaceSheen = rgb(220, 242, 255, 22),
        .rimTop = rgb(234, 248, 255, 130), .rimMid = rgb(179, 219, 247, 68), .rimBottom = rgb(147, 184, 221, 66),
        .lip = rgb(235, 250, 255, 55), .textureLight = rgb(203, 232, 255, 12), .textureDark = rgb(4, 12, 24, 20),
        .title = rgb(243, 249, 255), .secondary = rgb(169, 184, 202), .status = rgb(187, 225, 249), .error = rgb(255, 186, 176),
        .track = rgb(151, 181, 212, 44), .progressStart = rgb(242, 251, 255, 248), .progressMid = rgb(188, 233, 255, 247),
        .progressEnd = rgb(148, 215, 255, 246), .time = rgb(197, 217, 236, 224), .timeMuted = rgb(148, 173, 200, 220),
        .primaryTop = rgb(243, 252, 255), .primaryMid = rgb(218, 242, 255), .primaryBottom = rgb(186, 226, 252),
        .primaryHoverTop = rgb(251, 254, 255), .primaryHoverMid = rgb(229, 246, 255), .primaryHoverBottom = rgb(189, 230, 254),
        .primaryDownTop = rgb(218, 241, 255), .primaryDownMid = rgb(185, 226, 250), .primaryDownBottom = rgb(145, 204, 239),
        .primaryInk = rgb(10, 25, 43), .primaryRimTop = rgb(255, 255, 255, 230), .primaryRimMid = rgb(224, 245, 255, 150),
        .primaryRimBottom = rgb(125, 190, 235, 165), .primaryGloss = rgb(255, 255, 255, 104), .primaryShadow = rgb(0, 8, 18, 88),
        .primaryHalo = rgb(158, 221, 255, 46), .primaryFocus = rgb(225, 245, 255, 190),
        .primaryDisabledStroke = rgb(184, 214, 238, 96), .primaryDisabledFill = rgb(151, 185, 214, 25),
        .primaryDisabledInk = rgb(189, 213, 233, 112),
        .icon = rgb(233, 243, 252, 232), .iconHover = rgb(250, 253, 255), .iconDown = rgb(218, 232, 246, 224),
        .iconDisabled = rgb(193, 215, 233, 108),
        .secondaryHoverFill = rgb(195, 225, 250, 24), .secondaryHoverEdge = rgb(214, 238, 255, 43),
        .secondaryDownFill = rgb(7, 15, 28, 124), .secondaryDownEdge = rgb(167, 203, 235, 32),
        .secondaryFocusStroke = rgb(190, 226, 252, 135), .secondaryFocusFill = rgb(190, 226, 252, 12),
        .secondaryDisabledFill = rgb(149, 184, 213, 18),
        .likeGlow = rgb(255, 125, 158, 20), .likeFilledTop = rgb(255, 188, 205), .likeFilledMid = rgb(255, 148, 176),
        .likeFilledBottom = rgb(239, 111, 147), .likeFilledRim = rgb(255, 220, 231, 175),
        .likeHoverFill = rgb(255, 140, 170, 24), .likeHoverEdge = rgb(255, 179, 201, 48),
        .likeDownFill = rgb(111, 47, 72, 92), .likeDownEdge = rgb(255, 166, 190, 48),
        .likeGlowHover = rgb(255, 125, 158, 33), .likeGlowDown = rgb(255, 125, 158, 38),
        .likeInk = rgb(255, 188, 205), .likeDisabledInk = rgb(207, 177, 190, 130),
        .likeDisabledFill = rgb(173, 126, 147, 104), .unknownInk = rgb(174, 215, 245, 218),
        .unknownFill = rgb(194, 221, 244, 18), .syncArc = rgb(174, 225, 255, 238),
        .coverTop = rgb(75, 114, 153), .coverMid = rgb(41, 75, 107), .coverBottom = rgb(22, 45, 73),
        .coverGlow = rgb(126, 196, 246, 20), .coverLine = rgb(203, 232, 255, 24),
        .coverNote = rgb(244, 252, 255, 244), .coverNoteShadow = rgb(5, 16, 32, 54), .coverLift = rgb(225, 246, 255, 27),
        .coverEdgeTop = rgb(235, 249, 255, 110), .coverEdgeBottom = rgb(112, 159, 204, 70),
        .coverVeilLight = rgb(220, 242, 255, 10), .coverVeilDark = rgb(4, 12, 25, 22),
    };
    static const Palette RhineDark{
        .appearance = DesktopMiniPlayer::Appearance::RhineDark,
        .surfaceTop = rgb(46, 44, 36, 251), .surfaceMid = rgb(37, 38, 31, 253), .surfaceBottom = rgb(27, 32, 28, 255),
        .surfaceGlow = rgb(223, 192, 128, 26), .surfaceShade = rgb(5, 8, 6, 78), .surfaceSheen = rgb(255, 243, 212, 13),
        .rimTop = rgb(225, 208, 166, 155), .rimMid = rgb(130, 124, 98, 95), .rimBottom = rgb(184, 158, 103, 120), .lip = rgb(251, 233, 190, 78),
        .textureLight = rgb(250, 231, 186, 10), .textureDark = rgb(4, 6, 4, 19),
        .title = rgb(247, 241, 228), .secondary = rgb(198, 193, 175), .status = rgb(235, 213, 164), .error = rgb(255, 184, 165),
        .track = rgb(83, 80, 67, 150), .progressStart = rgb(247, 234, 204), .progressMid = rgb(231, 205, 145), .progressEnd = rgb(204, 171, 104),
        .time = rgb(221, 214, 193), .timeMuted = rgb(183, 178, 157),
        .primaryTop = rgb(252, 244, 223), .primaryMid = rgb(234, 218, 179), .primaryBottom = rgb(199, 179, 133),
        .primaryHoverTop = rgb(255, 249, 235), .primaryHoverMid = rgb(243, 230, 198), .primaryHoverBottom = rgb(215, 196, 154),
        .primaryDownTop = rgb(224, 207, 170), .primaryDownMid = rgb(200, 181, 141), .primaryDownBottom = rgb(171, 153, 113),
        .primaryInk = rgb(25, 36, 29), .primaryRimTop = rgb(255, 250, 232, 235), .primaryRimMid = rgb(215, 194, 145, 205),
        .primaryRimBottom = rgb(162, 136, 83, 205), .primaryGloss = QColor(255, 255, 255, 92), .primaryShadow = rgb(0, 0, 0, 92),
        .primaryHalo = rgb(232, 198, 125, 48), .primaryFocus = rgb(255, 225, 167, 235), .primaryDisabledStroke = rgb(173, 164, 138, 135),
        .primaryDisabledFill = rgb(145, 138, 112, 30), .primaryDisabledInk = rgb(181, 173, 149, 145),
        .icon = rgb(233, 226, 206), .iconHover = rgb(255, 248, 229), .iconDown = rgb(216, 207, 181), .iconDisabled = rgb(156, 151, 133, 148),
        .secondaryHoverFill = rgb(85, 79, 60, 155), .secondaryHoverEdge = rgb(215, 193, 139, 114), .secondaryDownFill = rgb(18, 21, 17, 205),
        .secondaryDownEdge = rgb(184, 161, 108, 132), .secondaryFocusStroke = rgb(241, 208, 142, 210), .secondaryFocusFill = rgb(235, 203, 135, 29),
        .secondaryDisabledFill = rgb(112, 108, 92, 23),
        .likeGlow = rgb(255, 142, 174, 34), .likeFilledTop = rgb(255, 190, 207), .likeFilledMid = rgb(242, 143, 171), .likeFilledBottom = rgb(210, 100, 137),
        .likeFilledRim = rgb(255, 224, 232, 205), .likeHoverFill = rgb(228, 119, 151, 54), .likeHoverEdge = rgb(255, 184, 203, 132),
        .likeDownFill = rgb(119, 48, 69, 185), .likeDownEdge = rgb(255, 187, 205, 160), .likeGlowHover = rgb(255, 142, 174, 40),
        .likeGlowDown = rgb(255, 142, 174, 45), .likeInk = rgb(244, 164, 185), .likeDisabledInk = rgb(190, 157, 167, 155), .likeDisabledFill = rgb(118, 85, 96, 112),
        .unknownInk = rgb(220, 208, 174), .unknownFill = rgb(222, 207, 171, 17), .syncArc = rgb(246, 211, 142, 235),
        .coverTop = rgb(101, 119, 94), .coverMid = rgb(54, 75, 62), .coverBottom = rgb(25, 43, 35), .coverGlow = rgb(224, 202, 148, 63),
        .coverLine = rgb(235, 220, 178, 43), .coverNote = rgb(250, 236, 204, 245), .coverNoteShadow = rgb(12, 20, 15, 80), .coverLift = rgb(255, 241, 206, 25),
        .coverEdgeTop = rgb(244, 230, 194, 135), .coverEdgeBottom = rgb(144, 133, 103, 90),
        .coverVeilLight = rgb(255, 243, 215, 10), .coverVeilDark = rgb(12, 15, 10, 29),
    };
    static const Palette RhineLight{
        .appearance = DesktopMiniPlayer::Appearance::RhineLight,
        .surfaceTop = rgb(248, 242, 229, 253), .surfaceMid = rgb(239, 230, 211, 254), .surfaceBottom = rgb(227, 215, 192, 255),
        .surfaceGlow = rgb(255, 252, 241, 105), .surfaceShade = rgb(111, 85, 50, 28), .surfaceSheen = rgb(255, 253, 245, 102),
        .rimTop = rgb(255, 253, 246, 255), .rimMid = rgb(215, 199, 169, 220), .rimBottom = rgb(184, 159, 121, 210), .lip = rgb(255, 254, 247, 166),
        .textureLight = rgb(255, 253, 244, 24), .textureDark = rgb(109, 84, 50, 13),
        .title = rgb(27, 42, 35), .secondary = rgb(69, 85, 75), .status = rgb(39, 84, 68), .error = rgb(155, 48, 43),
        .track = rgb(190, 177, 151, 170), .progressStart = rgb(28, 64, 53), .progressMid = rgb(39, 87, 72), .progressEnd = rgb(52, 109, 91),
        .time = rgb(54, 74, 64), .timeMuted = rgb(83, 102, 91),
        .primaryTop = rgb(55, 91, 75), .primaryMid = rgb(37, 69, 56), .primaryBottom = rgb(22, 48, 38),
        .primaryHoverTop = rgb(64, 107, 89), .primaryHoverMid = rgb(44, 85, 69), .primaryHoverBottom = rgb(26, 60, 47),
        .primaryDownTop = rgb(31, 60, 48), .primaryDownMid = rgb(22, 48, 38), .primaryDownBottom = rgb(14, 35, 27),
        .primaryInk = rgb(255, 245, 221), .primaryRimTop = rgb(140, 174, 158, 235), .primaryRimMid = rgb(77, 123, 103, 180),
        .primaryRimBottom = rgb(15, 42, 32, 215), .primaryGloss = QColor(255, 255, 255, 74), .primaryShadow = rgb(48, 37, 21, 70),
        .primaryHalo = rgb(73, 137, 110, 44), .primaryFocus = rgb(20, 59, 46, 245), .primaryDisabledStroke = rgb(127, 120, 103, 148),
        .primaryDisabledFill = rgb(177, 165, 140, 35), .primaryDisabledInk = rgb(117, 112, 99, 158),
        .icon = rgb(34, 58, 48), .iconHover = rgb(17, 42, 33), .iconDown = rgb(14, 31, 25), .iconDisabled = rgb(141, 137, 123, 175),
        .secondaryHoverFill = rgb(218, 222, 206, 196), .secondaryHoverEdge = rgb(114, 143, 129, 188), .secondaryDownFill = rgb(190, 202, 184, 220),
        .secondaryDownEdge = rgb(58, 95, 79, 194), .secondaryFocusStroke = rgb(23, 74, 58, 240), .secondaryFocusFill = rgb(45, 108, 88, 29),
        .secondaryDisabledFill = rgb(199, 187, 164, 115),
        .likeGlow = rgb(207, 72, 111, 33), .likeFilledTop = rgb(225, 96, 132), .likeFilledMid = rgb(196, 61, 98), .likeFilledBottom = rgb(157, 40, 77),
        .likeFilledRim = rgb(255, 228, 233, 230), .likeHoverFill = rgb(229, 162, 181, 133), .likeHoverEdge = rgb(174, 61, 95, 166),
        .likeDownFill = rgb(142, 36, 70, 186), .likeDownEdge = rgb(244, 194, 207, 205), .likeGlowHover = rgb(207, 72, 111, 43),
        .likeGlowDown = rgb(207, 72, 111, 46), .likeInk = rgb(158, 41, 79), .likeDisabledInk = rgb(178, 137, 150, 180), .likeDisabledFill = rgb(169, 118, 135, 100),
        .unknownInk = rgb(71, 91, 80), .unknownFill = rgb(55, 83, 70, 18), .syncArc = rgb(159, 51, 88, 235),
        .coverTop = rgb(123, 153, 136), .coverMid = rgb(91, 121, 104), .coverBottom = rgb(48, 73, 62), .coverGlow = rgb(255, 244, 212, 78),
        .coverLine = rgb(247, 235, 205, 82), .coverNote = rgb(255, 246, 223, 250), .coverNoteShadow = rgb(25, 46, 37, 72), .coverLift = rgb(255, 251, 237, 42),
        .coverEdgeTop = rgb(255, 250, 236, 205), .coverEdgeBottom = rgb(71, 99, 84, 155),
        .coverVeilLight = rgb(255, 252, 240, 28), .coverVeilDark = rgb(54, 42, 25, 14),
    };
    const Palette *palette = &glass;
    switch (appearance) {
    case DesktopMiniPlayer::Appearance::RhineDark:
        palette = &RhineDark;
        break;
    case DesktopMiniPlayer::Appearance::RhineLight:
        palette = &RhineLight;
        break;
    case DesktopMiniPlayer::Appearance::Glass:
    default:
        break;
    }
    const auto complete = [](const Palette &value) {
#define RHINE_COLOR_VALID(name) if (!value.name.isValid()) return false
        RHINE_COLOR_VALID(surfaceTop); RHINE_COLOR_VALID(surfaceMid); RHINE_COLOR_VALID(surfaceBottom);
        RHINE_COLOR_VALID(surfaceGlow); RHINE_COLOR_VALID(surfaceShade); RHINE_COLOR_VALID(surfaceSheen);
        RHINE_COLOR_VALID(rimTop); RHINE_COLOR_VALID(rimMid); RHINE_COLOR_VALID(rimBottom);
        RHINE_COLOR_VALID(lip); RHINE_COLOR_VALID(textureLight); RHINE_COLOR_VALID(textureDark);
        RHINE_COLOR_VALID(title); RHINE_COLOR_VALID(secondary); RHINE_COLOR_VALID(status); RHINE_COLOR_VALID(error);
        RHINE_COLOR_VALID(track); RHINE_COLOR_VALID(progressStart); RHINE_COLOR_VALID(progressMid); RHINE_COLOR_VALID(progressEnd);
        RHINE_COLOR_VALID(time); RHINE_COLOR_VALID(timeMuted);
        RHINE_COLOR_VALID(primaryTop); RHINE_COLOR_VALID(primaryMid); RHINE_COLOR_VALID(primaryBottom);
        RHINE_COLOR_VALID(primaryHoverTop); RHINE_COLOR_VALID(primaryHoverMid); RHINE_COLOR_VALID(primaryHoverBottom);
        RHINE_COLOR_VALID(primaryDownTop); RHINE_COLOR_VALID(primaryDownMid); RHINE_COLOR_VALID(primaryDownBottom);
        RHINE_COLOR_VALID(primaryInk); RHINE_COLOR_VALID(primaryRimTop); RHINE_COLOR_VALID(primaryRimMid);
        RHINE_COLOR_VALID(primaryRimBottom); RHINE_COLOR_VALID(primaryGloss); RHINE_COLOR_VALID(primaryShadow);
        RHINE_COLOR_VALID(primaryHalo); RHINE_COLOR_VALID(primaryFocus); RHINE_COLOR_VALID(primaryDisabledStroke);
        RHINE_COLOR_VALID(primaryDisabledFill); RHINE_COLOR_VALID(primaryDisabledInk);
        RHINE_COLOR_VALID(icon); RHINE_COLOR_VALID(iconHover); RHINE_COLOR_VALID(iconDown); RHINE_COLOR_VALID(iconDisabled);
        RHINE_COLOR_VALID(secondaryHoverFill); RHINE_COLOR_VALID(secondaryHoverEdge); RHINE_COLOR_VALID(secondaryDownFill);
        RHINE_COLOR_VALID(secondaryDownEdge); RHINE_COLOR_VALID(secondaryFocusStroke); RHINE_COLOR_VALID(secondaryFocusFill);
        RHINE_COLOR_VALID(secondaryDisabledFill);
        RHINE_COLOR_VALID(likeGlow); RHINE_COLOR_VALID(likeFilledTop); RHINE_COLOR_VALID(likeFilledMid);
        RHINE_COLOR_VALID(likeFilledBottom); RHINE_COLOR_VALID(likeFilledRim); RHINE_COLOR_VALID(likeHoverFill);
        RHINE_COLOR_VALID(likeHoverEdge); RHINE_COLOR_VALID(likeDownFill); RHINE_COLOR_VALID(likeDownEdge);
        RHINE_COLOR_VALID(likeGlowHover); RHINE_COLOR_VALID(likeGlowDown); RHINE_COLOR_VALID(likeInk);
        RHINE_COLOR_VALID(likeDisabledInk); RHINE_COLOR_VALID(likeDisabledFill); RHINE_COLOR_VALID(unknownInk);
        RHINE_COLOR_VALID(unknownFill); RHINE_COLOR_VALID(syncArc);
        RHINE_COLOR_VALID(coverTop); RHINE_COLOR_VALID(coverMid); RHINE_COLOR_VALID(coverBottom); RHINE_COLOR_VALID(coverGlow);
        RHINE_COLOR_VALID(coverLine); RHINE_COLOR_VALID(coverNote); RHINE_COLOR_VALID(coverNoteShadow);
        RHINE_COLOR_VALID(coverLift); RHINE_COLOR_VALID(coverEdgeTop); RHINE_COLOR_VALID(coverEdgeBottom);
        RHINE_COLOR_VALID(coverVeilLight); RHINE_COLOR_VALID(coverVeilDark);
#undef RHINE_COLOR_VALID
        return true;
    };
    if (!complete(*palette))
        qFatal("DesktopMiniPlayer palette has an invalid color token");
    return *palette;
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

    void setAppearance(DesktopMiniPlayer::Appearance appearance) {
        if (m_appearance != appearance) {
            m_appearance = appearance;
            update();
        }
    }

    void clearHover() {
        if (m_hovered) {
            m_hovered = false;
            update();
        }
    }

  protected:
    void enterEvent(QEnterEvent *event) override {
        m_hovered = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override {
        m_hovered = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const bool enabled = isEnabled();
        const bool down = enabled && isDown();
        const bool hovered = enabled && m_hovered;
        const QPointF center(width() / 2.0, height() / 2.0);
        if (m_appearance != DesktopMiniPlayer::Appearance::Glass) {
            paintRhine(painter, center, enabled, down, hovered, paletteFor(m_appearance));
        } else if (m_kind == Kind::Play) {
            paintPlay(painter, center, enabled, down, hovered);
        } else {
            paintSecondary(painter, center, enabled, down, hovered);
        }
    }

  private:
    void paintPlay(QPainter &painter, const QPointF &origin, bool enabled, bool down, bool hovered) const {
        const qreal baseRadius = qMin(width(), height()) / 2.0 - 1.0;
        QPointF center = origin;
        if (!enabled) {
            const qreal radius = baseRadius - 0.8;
            painter.setPen(QPen(QColor(184, 214, 238, 96), 1.0, Qt::DashLine, Qt::RoundCap));
            painter.setBrush(QColor(151, 185, 214, 25));
            painter.drawEllipse(center, radius, radius);
            if (hasFocus()) {
                painter.setPen(QPen(QColor(199, 231, 255, 150), 1.2));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(center, baseRadius - 0.1, baseRadius - 0.1);
            }
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(189, 213, 233, 112));
            paintPlayGlyph(painter, center, radius, false);
            return;
        }

        qreal radius = baseRadius;
        if (down) {
            radius -= 1.2;
            center.ry() += 0.5;
        }
        QRadialGradient halo(center, baseRadius + 2.2);
        halo.setColorAt(0.0, QColor(158, 221, 255, hovered ? 46 : 32));
        halo.setColorAt(baseRadius / (baseRadius + 2.2), QColor(158, 221, 255, hovered ? 38 : 26));
        halo.setColorAt(1.0, QColor(158, 221, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(center, baseRadius + 2.2, baseRadius + 2.2);

        painter.setBrush(QColor(0, 8, 18, 88));
        painter.drawEllipse(center + QPointF(0, 1.15), radius + 0.4, radius + 0.4);

        QLinearGradient face(center.x() - radius * 0.42, center.y() - radius, center.x() + radius * 0.34,
                             center.y() + radius);
        if (down) {
            face.setColorAt(0.0, QColor(218, 241, 255));
            face.setColorAt(0.52, QColor(185, 226, 250));
            face.setColorAt(1.0, QColor(145, 204, 239));
        } else if (hovered) {
            face.setColorAt(0.0, QColor(251, 254, 255));
            face.setColorAt(0.48, QColor(229, 246, 255));
            face.setColorAt(1.0, QColor(189, 230, 254));
        } else {
            face.setColorAt(0.0, QColor(243, 252, 255));
            face.setColorAt(0.48, QColor(218, 242, 255));
            face.setColorAt(1.0, QColor(186, 226, 252));
        }
        painter.setBrush(face);
        QLinearGradient rim(center.x() - radius * 0.4, center.y() - radius, center.x() + radius * 0.2,
                            center.y() + radius);
        rim.setColorAt(0.0, QColor(255, 255, 255, 230));
        rim.setColorAt(0.48, QColor(224, 245, 255, 150));
        rim.setColorAt(1.0, QColor(125, 190, 235, 165));
        painter.setPen(QPen(QBrush(rim), 1.0));
        painter.drawEllipse(center, radius, radius);

        painter.save();
        QPainterPath clip;
        clip.addEllipse(center, radius - 0.6, radius - 0.6);
        painter.setClipPath(clip);
        QRadialGradient gloss(QPointF(center.x() - radius * 0.34, center.y() - radius * 0.72), radius * 0.96);
        gloss.setColorAt(0.0, QColor(255, 255, 255, hovered ? 122 : 104));
        gloss.setColorAt(0.52, QColor(255, 255, 255, 15));
        gloss.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.fillRect(QRectF(center.x() - radius, center.y() - radius, radius * 2, radius * 2), gloss);
        painter.restore();

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(10, 25, 43));
        paintPlayGlyph(painter, center, radius - 0.4, true);
        if (hasFocus()) {
            painter.setPen(QPen(QColor(225, 245, 255, 190), 1.2));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(center, radius + 0.25, radius + 0.25);
        }
    }

    void paintPlayGlyph(QPainter &painter, const QPointF &center, qreal radius, bool playing) const {
        if (playing) {
            const qreal barWidth = radius * 0.24;
            const qreal barHeight = radius * 0.70;
            const qreal gap = radius * 0.22;
            const qreal rounding = barWidth * 0.38;
            painter.drawRoundedRect(QRectF(center.x() - gap / 2.0 - barWidth, center.y() - barHeight / 2.0, barWidth, barHeight),
                                    rounding, rounding);
            painter.drawRoundedRect(QRectF(center.x() + gap / 2.0, center.y() - barHeight / 2.0, barWidth, barHeight),
                                    rounding, rounding);
            return;
        }
        QPainterPath triangle;
        triangle.moveTo(center.x() - radius * 0.27, center.y() - radius * 0.41);
        triangle.lineTo(center.x() + radius * 0.43, center.y());
        triangle.lineTo(center.x() - radius * 0.27, center.y() + radius * 0.41);
        triangle.closeSubpath();
        painter.setPen(QPen(QColor(10, 25, 43), radius * 0.075, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(triangle);
    }

    void paintSecondary(QPainter &painter, const QPointF &origin, bool enabled, bool down, bool hovered) const {
        const qreal radius = qMin(width(), height()) / 2.0 - 1.5;
        const bool liked = m_kind == Kind::Like && m_liked && m_likedKnown;
        QPointF center = origin;
        if (enabled && liked && (hovered || down || !m_syncing)) {
            QRadialGradient glow(center, radius + 2.4);
            glow.setColorAt(0.0, QColor(255, 125, 158, down ? 38 : (hovered ? 33 : 20)));
            glow.setColorAt(0.82, QColor(255, 125, 158, down ? 24 : 12));
            glow.setColorAt(1.0, QColor(255, 125, 158, 0));
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawEllipse(center, radius + 2.4, radius + 2.4);
        }
        if (enabled && (hovered || down)) {
            QColor fill;
            QColor edge;
            if (liked) {
                fill = down ? QColor(111, 47, 72, 92) : QColor(255, 140, 170, 24);
                edge = down ? QColor(255, 166, 190, 48) : QColor(255, 179, 201, 48);
            } else {
                fill = down ? QColor(7, 15, 28, 124) : QColor(195, 225, 250, 24);
                edge = down ? QColor(167, 203, 235, 32) : QColor(214, 238, 255, 43);
            }
            painter.setPen(QPen(edge, 1.0));
            painter.setBrush(fill);
            painter.drawEllipse(center, radius, radius);
        } else if (enabled && hasFocus()) {
            painter.setPen(QPen(QColor(190, 226, 252, 135), 1.0));
            painter.setBrush(QColor(190, 226, 252, 12));
            painter.drawEllipse(center, radius - 0.3, radius - 0.3);
        } else if (!enabled) {
            painter.setPen(QPen(QColor(184, 214, 238, 86), 1.0, Qt::DashLine, Qt::RoundCap));
            painter.setBrush(QColor(149, 184, 213, 18));
            painter.drawEllipse(center, radius - 0.4, radius - 0.4);
        }

        QColor ink;
        if (!enabled) {
            ink = QColor(193, 215, 233, 108);
        } else if (down) {
            ink = QColor(218, 232, 246, 224);
        } else if (hovered) {
            ink = QColor(250, 253, 255, 255);
        } else {
            ink = QColor(233, 243, 252, 232);
        }
        if (m_kind == Kind::Like && !m_likedKnown && enabled) {
            ink = hovered ? QColor(190, 228, 255, 245) : QColor(174, 215, 245, 218);
        }
        const qreal scale = qBound(0.91, qMin(width(), height()) / 36.0, 1.12);
        painter.save();
        painter.translate(center);
        if (down) {
            painter.scale(0.94, 0.94);
        }
        painter.scale(scale, scale);
        if (m_kind == Kind::Previous || m_kind == Kind::Next) {
            paintTransport(painter, ink, m_kind == Kind::Next);
        } else if (m_kind == Kind::Back) {
            paintBack(painter, ink);
        } else {
            paintHeart(painter, ink, enabled, !m_likedKnown);
            if (m_syncing) {
                painter.setPen(QPen(QColor(174, 225, 255, 238), 1.45, Qt::SolidLine, Qt::RoundCap));
                painter.setBrush(Qt::NoBrush);
                painter.drawArc(QRectF(5.8, -12.4, 7.2, 7.2), 28 * 16, 245 * 16);
            }
        }
        painter.restore();

        if (enabled && hasFocus()) {
            painter.setPen(QPen(QColor(212, 239, 255, 175), 1.05));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(center, radius - 0.1, radius - 0.1);
        }
    }

    void paintRhine(QPainter &painter, const QPointF &origin, bool enabled, bool down, bool hovered, const Palette &p) const {
        if (m_kind == Kind::Play) {
            const qreal baseRadius = qMin(width(), height()) / 2.0 - 1.0;
            if (!enabled) {
                const qreal radius = baseRadius - 0.8;
                painter.setPen(QPen(p.primaryDisabledStroke, 1.0, Qt::DashLine, Qt::RoundCap));
                painter.setBrush(p.primaryDisabledFill);
                painter.drawEllipse(origin, radius, radius);
                if (hasFocus()) {
                    painter.setPen(QPen(p.primaryFocus, 1.2));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawEllipse(origin, baseRadius - 0.1, baseRadius - 0.1);
                }
                painter.setPen(Qt::NoPen);
                painter.setBrush(p.primaryDisabledInk);
                QPainterPath triangle;
                triangle.moveTo(origin.x() - radius * 0.27, origin.y() - radius * 0.41);
                triangle.lineTo(origin.x() + radius * 0.43, origin.y());
                triangle.lineTo(origin.x() - radius * 0.27, origin.y() + radius * 0.41);
                triangle.closeSubpath();
                painter.drawPath(triangle);
                return;
            }
            qreal radius = baseRadius;
            QPointF center = origin;
            if (down) {
                radius -= 1.2;
                center.ry() += 0.5;
            }
            QColor halo = p.primaryHalo;
            halo.setAlpha(qMin(255, halo.alpha() + (hovered ? 9 : 0)));
            QRadialGradient glow(center, baseRadius + 2.2);
            glow.setColorAt(0.0, halo);
            glow.setColorAt(1.0, QColor(halo.red(), halo.green(), halo.blue(), 0));
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawEllipse(center, baseRadius + 2.2, baseRadius + 2.2);
            painter.setBrush(p.primaryShadow);
            painter.drawEllipse(center + QPointF(0, 1.15), radius + 0.4, radius + 0.4);
            QLinearGradient face(center.x() - radius * 0.42, center.y() - radius, center.x() + radius * 0.34, center.y() + radius);
            face.setColorAt(0.0, down ? p.primaryDownTop : (hovered ? p.primaryHoverTop : p.primaryTop));
            face.setColorAt(0.48, down ? p.primaryDownMid : (hovered ? p.primaryHoverMid : p.primaryMid));
            face.setColorAt(1.0, down ? p.primaryDownBottom : (hovered ? p.primaryHoverBottom : p.primaryBottom));
            painter.setBrush(face);
            QLinearGradient rim(center.x() - radius * 0.4, center.y() - radius, center.x() + radius * 0.2, center.y() + radius);
            rim.setColorAt(0.0, p.primaryRimTop);
            rim.setColorAt(0.48, p.primaryRimMid);
            rim.setColorAt(1.0, p.primaryRimBottom);
            painter.setPen(QPen(QBrush(rim), 1.0));
            painter.drawEllipse(center, radius, radius);
            painter.save();
            QPainterPath clip;
            clip.addEllipse(center, radius - 0.6, radius - 0.6);
            painter.setClipPath(clip);
            QColor glossColor = p.primaryGloss;
            if (hovered) {
                glossColor.setAlpha(qMin(255, glossColor.alpha() + 24));
            }
            QRadialGradient gloss(QPointF(center.x() - radius * 0.34, center.y() - radius * 0.72), radius * 0.96);
            gloss.setColorAt(0.0, glossColor);
            gloss.setColorAt(0.52, QColor(glossColor.red(), glossColor.green(), glossColor.blue(), glossColor.alpha() / 4));
            gloss.setColorAt(1.0, QColor(glossColor.red(), glossColor.green(), glossColor.blue(), 0));
            painter.fillRect(QRectF(center.x() - radius, center.y() - radius, radius * 2, radius * 2), gloss);
            painter.restore();
            painter.setPen(Qt::NoPen);
            painter.setBrush(p.primaryInk);
            if (m_playing) {
                const qreal barWidth = radius * 0.24;
                const qreal barHeight = radius * 0.70;
                const qreal gap = radius * 0.22;
                const qreal rounding = barWidth * 0.38;
                painter.drawRoundedRect(QRectF(center.x() - gap / 2.0 - barWidth, center.y() - barHeight / 2.0, barWidth, barHeight), rounding, rounding);
                painter.drawRoundedRect(QRectF(center.x() + gap / 2.0, center.y() - barHeight / 2.0, barWidth, barHeight), rounding, rounding);
            } else {
                QPainterPath triangle;
                triangle.moveTo(center.x() - radius * 0.27, center.y() - radius * 0.41);
                triangle.lineTo(center.x() + radius * 0.43, center.y());
                triangle.lineTo(center.x() - radius * 0.27, center.y() + radius * 0.41);
                triangle.closeSubpath();
                painter.setPen(QPen(p.primaryInk, radius * 0.075, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawPath(triangle);
            }
            if (hasFocus()) {
                painter.setPen(QPen(p.primaryFocus, 1.2));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(center, radius + 0.25, radius + 0.25);
            }
            return;
        }

        const qreal radius = qMin(width(), height()) / 2.0 - 1.5;
        const bool liked = m_kind == Kind::Like && m_liked && m_likedKnown;
        QPointF center = origin;
        if (enabled && liked && (hovered || down || !m_syncing)) {
            const QColor glowColor = down ? p.likeGlowDown : (hovered ? p.likeGlowHover : p.likeGlow);
            QRadialGradient glow(center, radius + 2.4);
            glow.setColorAt(0.0, glowColor);
            glow.setColorAt(0.8, QColor(glowColor.red(), glowColor.green(), glowColor.blue(), qMax(12, glowColor.alpha() / 2)));
            glow.setColorAt(1.0, QColor(glowColor.red(), glowColor.green(), glowColor.blue(), 0));
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawEllipse(center, radius + 2.4, radius + 2.4);
        }
        if (enabled && (hovered || down)) {
            const QColor fill = down ? (liked ? p.likeDownFill : p.secondaryDownFill)
                                     : (liked ? p.likeHoverFill : p.secondaryHoverFill);
            const QColor edge = down ? (liked ? p.likeDownEdge : p.secondaryDownEdge)
                                     : (liked ? p.likeHoverEdge : p.secondaryHoverEdge);
            painter.setPen(QPen(edge, 1.0));
            painter.setBrush(fill);
            painter.drawEllipse(center, radius, radius);
        } else if (enabled && hasFocus()) {
            painter.setPen(QPen(p.secondaryFocusStroke, 1.0));
            painter.setBrush(p.secondaryFocusFill);
            painter.drawEllipse(center, radius - 0.3, radius - 0.3);
        } else if (!enabled) {
            painter.setPen(QPen(p.iconDisabled, 1.0, Qt::DashLine, Qt::RoundCap));
            painter.setBrush(p.secondaryDisabledFill);
            painter.drawEllipse(center, radius - 0.4, radius - 0.4);
        }
        QColor ink = !enabled ? p.iconDisabled : (down ? p.iconDown : (hovered ? p.iconHover : p.icon));
        if (m_kind == Kind::Like && enabled) {
            if (m_likedKnown) {
                ink = m_liked ? p.likeInk : ink;
            } else {
                ink = p.unknownInk;
            }
        }
        const qreal scale = qBound(0.91, qMin(width(), height()) / 36.0, 1.12);
        painter.save();
        painter.translate(center);
        if (down) {
            painter.scale(0.94, 0.94);
        }
        painter.scale(scale, scale);
        if (m_kind == Kind::Previous || m_kind == Kind::Next) {
            paintTransport(painter, ink, m_kind == Kind::Next);
        } else if (m_kind == Kind::Back) {
            paintBack(painter, ink);
        } else {
            paintRhineHeart(painter, ink, enabled, !m_likedKnown, p);
            if (m_syncing) {
                painter.setPen(QPen(p.syncArc, 1.45, Qt::SolidLine, Qt::RoundCap));
                painter.setBrush(Qt::NoBrush);
                painter.drawArc(QRectF(5.8, -12.4, 7.2, 7.2), 28 * 16, 245 * 16);
            }
        }
        painter.restore();
        if (enabled && hasFocus()) {
            painter.setPen(QPen(p.secondaryFocusStroke, 1.05));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(center, radius - 0.1, radius - 0.1);
        }
    }

    void paintRhineHeart(QPainter &painter, const QColor &ink, bool enabled, bool unknown, const Palette &p) const {
        QPainterPath heart;
        heart.moveTo(0.0, 7.0);
        heart.cubicTo(-10.0, 1.0, -8.4, -8.3, -3.2, -5.8);
        heart.cubicTo(-1.25, -5.0, -0.15, -3.65, 0.0, -2.55);
        heart.cubicTo(0.15, -3.65, 1.25, -5.0, 3.2, -5.8);
        heart.cubicTo(8.4, -8.3, 10.0, 1.0, 0.0, 7.0);
        heart.closeSubpath();
        if (!enabled) {
            if (m_liked && m_likedKnown) {
                painter.setPen(QPen(p.likeDisabledInk, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.setBrush(p.likeDisabledFill);
            } else {
                painter.setPen(QPen(ink, 1.55, unknown ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.setBrush(unknown ? p.unknownFill : Qt::NoBrush);
            }
            painter.drawPath(heart);
            return;
        }
        if (unknown) {
            painter.setPen(QPen(ink, 1.65, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(p.unknownFill);
            painter.drawPath(heart);
            return;
        }
        if (m_liked) {
            QLinearGradient fill(-6.0, -7.0, 4.0, 7.5);
            fill.setColorAt(0.0, p.likeFilledTop);
            fill.setColorAt(0.46, p.likeFilledMid);
            fill.setColorAt(1.0, p.likeFilledBottom);
            painter.setPen(QPen(p.likeFilledRim, 0.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(fill);
            painter.drawPath(heart);
            return;
        }
        painter.setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(p.unknownFill);
        painter.drawPath(heart);
    }

    void paintTransport(QPainter &painter, const QColor &ink, bool forward) const {
        painter.save();
        painter.scale(forward ? -1.0 : 1.0, 1.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRoundedRect(QRectF(-6.7, -6.4, 2.0, 12.8), 0.95, 0.95);
        QPainterPath triangle;
        triangle.moveTo(5.6, -6.35);
        triangle.lineTo(-3.6, 0.0);
        triangle.lineTo(5.6, 6.35);
        triangle.closeSubpath();
        painter.setPen(QPen(ink, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(triangle);
        painter.restore();
    }

    void paintBack(QPainter &painter, const QColor &ink) const {
        painter.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        QPainterPath arrow;
        arrow.moveTo(0.2, -5.2);
        arrow.lineTo(-5.2, 0.2);
        arrow.lineTo(0.2, 5.2);
        painter.drawPath(arrow);
        painter.drawLine(QPointF(-5.0, 0.2), QPointF(5.5, 0.2));
    }

    void paintHeart(QPainter &painter, const QColor &ink, bool enabled, bool unknown) const {
        QPainterPath heart;
        heart.moveTo(0.0, 7.0);
        heart.cubicTo(-10.0, 1.0, -8.4, -8.3, -3.2, -5.8);
        heart.cubicTo(-1.25, -5.0, -0.15, -3.65, 0.0, -2.55);
        heart.cubicTo(0.15, -3.65, 1.25, -5.0, 3.2, -5.8);
        heart.cubicTo(8.4, -8.3, 10.0, 1.0, 0.0, 7.0);
        heart.closeSubpath();
        if (!enabled) {
            if (m_liked && m_likedKnown) {
                painter.setPen(QPen(QColor(207, 177, 190, 130), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.setBrush(QColor(173, 126, 147, 104));
            } else {
                painter.setPen(QPen(ink, 1.55, unknown ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.setBrush(unknown ? QColor(194, 221, 244, 18) : Qt::NoBrush);
            }
            painter.drawPath(heart);
            return;
        }
        if (unknown) {
            painter.setPen(QPen(ink, 1.65, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(QColor(196, 225, 250, 15));
            painter.drawPath(heart);
            return;
        }
        if (m_liked) {
            QLinearGradient fill(-6.0, -7.0, 4.0, 7.5);
            fill.setColorAt(0.0, QColor(255, 188, 205));
            fill.setColorAt(0.46, QColor(255, 148, 176));
            fill.setColorAt(1.0, QColor(239, 111, 147));
            painter.setPen(QPen(QColor(255, 220, 231, 175), 0.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(fill);
            painter.drawPath(heart);
            return;
        }
        painter.setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(QColor(226, 241, 253, 14));
        painter.drawPath(heart);
    }

    Kind m_kind;
    DesktopMiniPlayer::Appearance m_appearance = DesktopMiniPlayer::Appearance::Glass;
    bool m_playing = false;
    bool m_liked = false;
    bool m_likedKnown = false;
    bool m_syncing = false;
    bool m_hovered = false;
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
    setMouseTracking(true);
    setFixedSize(MiniWidth, MiniHeight);
    setToolTip(QStringLiteral("拖动空白处移动 · 拖动四角切换形态 · Esc 返回完整播放器"));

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
        m_feedbackError = false;
        if (m_active) {
            refresh();
        }
    });
    m_lyricTimer.setObjectName(QStringLiteral("miniLyricMarqueeTimer"));
    m_lyricTimer.setInterval(LyricTimerIntervalMs);
    m_lyricTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_lyricTimer, &QTimer::timeout, this, &DesktopMiniPlayer::advanceMarquee);
    connectMusic();
    if (m_engine) {
        connect(&m_engine->host, &Host::preferenceChanged, this, [this](const QString &key, const QString &) {
            if (key == QStringLiteral("theme") || key == QStringLiteral("case-appearance")) {
                refreshAppearance();
            }
        });
    }
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] { refreshAppearance(); });
    refreshAppearance();
    refresh();
}

void DesktopMiniPlayer::refreshAppearance() {
    Appearance next = Appearance::Glass;
    if (m_engine) {
        const QString theme = m_engine->host.preference(QStringLiteral("theme")).trimmed().toLower();
        const QString caseAppearance = m_engine->host.preference(QStringLiteral("case-appearance")).trimmed().toLower();
        if (!SettingsSchema::isGlassCaseAppearance(caseAppearance)) {
            const bool dark = theme == QStringLiteral("dark") ||
                              (theme != QStringLiteral("light") && m_engine->host.systemDark());
            next = dark ? Appearance::RhineDark : Appearance::RhineLight;
        }
    }
    applyAppearance(next);
}

void DesktopMiniPlayer::applyAppearance(Appearance appearance) {
    if (m_appearance == appearance) {
        return;
    }
    m_appearance = appearance;
    for (MiniIconButton *button : {m_backButton, m_previousButton, m_playButton, m_nextButton, m_likeButton}) {
        if (button) {
            button->setAppearance(appearance);
        }
    }
    update();
}

DesktopMiniPlayer::~DesktopMiniPlayer() {
    if (m_active && m_engine) {
        m_engine->setMiniPlayerActive(false);
    }
}

QSize DesktopMiniPlayer::shapeSize(Shape shape) {
    switch (shape) {
    case Shape::Square:
        return QSize(MiniSquareSize, MiniSquareSize);
    case Shape::Wide:
        return QSize(MiniWideWidth, MiniWideHeight);
    case Shape::Compact:
    default:
        return QSize(MiniWidth, MiniHeight);
    }
}

void DesktopMiniPlayer::setButtonGeometry() {
    switch (m_shape) {
    case Shape::Square:
        m_backButton->setGeometry(18, 245, 36, 36);
        m_previousButton->setGeometry(70, 243, 40, 40);
        m_playButton->setGeometry(126, 239, 48, 48);
        m_nextButton->setGeometry(190, 243, 40, 40);
        m_likeButton->setGeometry(246, 245, 36, 36);
        break;
    case Shape::Wide:
        m_backButton->setGeometry(260, 242, 40, 40);
        m_previousButton->setGeometry(305, 242, 40, 40);
        m_playButton->setGeometry(350, 236, 52, 52);
        m_nextButton->setGeometry(407, 242, 40, 40);
        m_likeButton->setGeometry(452, 242, 40, 40);
        break;
    case Shape::Compact:
    default:
        m_backButton->setGeometry(352, 15, 36, 34);
        m_previousButton->setGeometry(200, 15, 34, 34);
        m_playButton->setGeometry(237, 13, 38, 38);
        m_nextButton->setGeometry(278, 15, 34, 34);
        m_likeButton->setGeometry(315, 15, 34, 34);
        break;
    }
    m_likeButton->raise();
}

DesktopMiniPlayer::ResizeCorner DesktopMiniPlayer::resizeCornerAt(const QPointF &position) const {
    if (position.x() < 0 || position.y() < 0 || position.x() >= width() || position.y() >= height()) {
        return ResizeCorner::None;
    }
    const bool left = position.x() < CornerSize;
    const bool right = position.x() >= width() - CornerSize;
    const bool top = position.y() < CornerSize;
    const bool bottom = position.y() >= height() - CornerSize;
    if (left && top) {
        return ResizeCorner::TopLeft;
    }
    if (right && top) {
        return ResizeCorner::TopRight;
    }
    if (left && bottom) {
        return ResizeCorner::BottomLeft;
    }
    if (right && bottom) {
        return ResizeCorner::BottomRight;
    }
    return ResizeCorner::None;
}

void DesktopMiniPlayer::setResizeCursor(ResizeCorner corner) {
    switch (corner) {
    case ResizeCorner::TopLeft:
    case ResizeCorner::BottomRight:
        setCursor(Qt::SizeFDiagCursor);
        break;
    case ResizeCorner::TopRight:
    case ResizeCorner::BottomLeft:
        setCursor(Qt::SizeBDiagCursor);
        break;
    case ResizeCorner::None:
    default:
        unsetCursor();
        break;
    }
}

void DesktopMiniPlayer::updateResizeCursor(const QPointF &position) {
    setResizeCursor(resizeCornerAt(position));
}

void DesktopMiniPlayer::clearButtonHover() {
    if (!m_backButton) {
        return;
    }
    for (MiniIconButton *button : {m_backButton, m_previousButton, m_playButton, m_nextButton, m_likeButton}) {
        button->clearHover();
    }
}

QRectF DesktopMiniPlayer::anchoredGeometry(Shape shape, ResizeCorner corner) const {
    const QSize target = shapeSize(shape);
    QPointF topLeft;
    switch (corner) {
    case ResizeCorner::TopLeft:
        topLeft = m_resizeAnchor - QPointF(target.width(), target.height());
        break;
    case ResizeCorner::TopRight:
        topLeft = QPointF(m_resizeAnchor.x(), m_resizeAnchor.y() - target.height());
        break;
    case ResizeCorner::BottomLeft:
        topLeft = QPointF(m_resizeAnchor.x() - target.width(), m_resizeAnchor.y());
        break;
    case ResizeCorner::BottomRight:
        topLeft = m_resizeAnchor;
        break;
    case ResizeCorner::None:
    default:
        topLeft = QPointF(m_resizeAnchor.x() - target.width() / 2.0, m_resizeAnchor.y() - target.height() / 2.0);
        break;
    }
    return QRectF(QPointF(qRound(topLeft.x()), qRound(topLeft.y())), QSizeF(target));
}

QPoint DesktopMiniPlayer::constrainedPosition(const QPoint &topLeft, const QSize &size,
                                              const QPointF &reference) const {
    QScreen *screen = QGuiApplication::screenAt(reference.toPoint());
    if (!screen) {
        screen = QGuiApplication::screenAt(topLeft + QPoint(size.width() / 2, size.height() / 2));
    }
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return topLeft;
    }
    const QRect area = screen->availableGeometry();
    if (!area.isValid() || area.width() <= 0 || area.height() <= 0) {
        return topLeft;
    }
    const int x = qBound(area.left(), topLeft.x(), area.left() + qMax(0, area.width() - size.width()));
    const int y = qBound(area.top(), topLeft.y(), area.top() + qMax(0, area.height() - size.height()));
    return QPoint(x, y);
}

void DesktopMiniPlayer::updateResize(const QPointF &cursor) {
    if (!m_resizing || m_resizeCorner == ResizeCorner::None) {
        return;
    }
    Shape chosen = m_shape;
    qreal best = 1.0e12;
    for (Shape candidate : {Shape::Compact, Shape::Square, Shape::Wide}) {
        const QRectF geometry = anchoredGeometry(candidate, m_resizeCorner);
        QPointF movingCorner;
        switch (m_resizeCorner) {
        case ResizeCorner::TopLeft:
            movingCorner = geometry.topLeft();
            break;
        case ResizeCorner::TopRight:
            movingCorner = QPointF(geometry.right(), geometry.top());
            break;
        case ResizeCorner::BottomLeft:
            movingCorner = QPointF(geometry.left(), geometry.bottom());
            break;
        case ResizeCorner::BottomRight:
        default:
            movingCorner = geometry.bottomRight();
            break;
        }
        const qreal distance = std::hypot(cursor.x() - movingCorner.x(), cursor.y() - movingCorner.y());
        const qreal score = distance - (candidate == m_shape ? ResizeHysteresis : 0.0);
        if (score < best) {
            best = score;
            chosen = candidate;
        }
    }
    if (chosen == m_shape) {
        return;
    }
    m_shape = chosen;
    const QSize target = shapeSize(chosen);
    const QRectF geometry = anchoredGeometry(chosen, m_resizeCorner);
    const QPoint position = constrainedPosition(geometry.topLeft().toPoint(), target, cursor);
    setFixedSize(target);
    move(position);
    setButtonGeometry();
    m_lastTopLeft = position;
    m_hasPlacement = true;
    refresh();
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
        setFeedback(message, feedbackIsError(message));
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
                    setFeedback(music.status, feedbackIsError(music.status));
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
    refreshAppearance();
    m_savedVisibility = m_mainWindow->visibility();
    m_savedGeometry = m_mainWindow->geometry();
    m_hasSavedState = true;

    // 先显示 Mini 再隐藏主窗，避免托盘不可用的测试/会话中最后一个窗口关闭触发退出。
    m_savedQuitOnLastWindowClosed = QGuiApplication::quitOnLastWindowClosed();
    QGuiApplication::setQuitOnLastWindowClosed(false);
    m_active = true;
    m_manualDrag = false;
    m_resizing = false;
    m_resizeCorner = ResizeCorner::None;
    clearButtonHover();
    setResizeCursor(ResizeCorner::None);
    const QSize target = shapeSize(m_shape);
    if (m_hasPlacement) {
        const QPointF reference(m_lastTopLeft.x() + target.width() / 2.0, m_lastTopLeft.y() + target.height() / 2.0);
        const QPoint placed = constrainedPosition(m_lastTopLeft, target, reference);
        move(placed);
        m_lastTopLeft = placed;
    } else {
        QScreen *screen = QGuiApplication::screenAt(m_savedGeometry.center());
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        if (screen) {
            const QRect area = screen->availableGeometry();
            const int x = qMax(area.left() + 12, area.left() + area.width() - target.width() - 24);
            const int y = qMax(area.top() + 12, area.top() + area.height() - target.height() - 24);
            const QPoint placed = constrainedPosition(QPoint(x, y), target, QPointF(m_savedGeometry.center()));
            move(placed);
            m_lastTopLeft = placed;
        } else {
            m_lastTopLeft = pos();
        }
        m_hasPlacement = true;
    }
    refresh();
    emit activeChanged(true);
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
    m_resizing = false;
    m_resizeCorner = ResizeCorner::None;
    clearButtonHover();
    setResizeCursor(ResizeCorner::None);
    m_lastTopLeft = pos();
    m_hasPlacement = true;
    ++m_coverRequest;
    m_requestedCover.clear();
    m_feedbackTimer.stop();
    m_feedback.clear();
    m_feedbackError = false;
    setProperty(LikeGenerationProperty, property(LikeGenerationProperty).toULongLong() + 1);
    setProperty(LikeChangedProperty, false);
    setProperty(LikeCompletionProperty, false);
    setProperty(LikeCallProperty, false);
    m_likeInFlight = false;
    m_likeTrackKey.clear();
    resetLyrics();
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
        const ResizeCorner corner = resizeCornerAt(event->position());
        if (corner != ResizeCorner::None) {
            m_resizing = true;
            m_resizeCorner = corner;
            m_manualDrag = false;
            const QPoint origin = mapToGlobal(QPoint(0, 0));
            switch (corner) {
            case ResizeCorner::TopLeft:
                m_resizeAnchor = QPointF(origin + QPoint(width(), height()));
                break;
            case ResizeCorner::TopRight:
                m_resizeAnchor = QPointF(origin + QPoint(0, height()));
                break;
            case ResizeCorner::BottomLeft:
                m_resizeAnchor = QPointF(origin + QPoint(width(), 0));
                break;
            case ResizeCorner::BottomRight:
            default:
                m_resizeAnchor = QPointF(origin);
                break;
            }
            clearButtonHover();
            setResizeCursor(corner);
            event->accept();
            return;
        }
        setResizeCursor(ResizeCorner::None);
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
    if (m_resizing) {
        updateResize(event->globalPosition());
        event->accept();
        return;
    }
    if (m_manualDrag) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        m_lastTopLeft = pos();
        m_hasPlacement = true;
        event->accept();
        return;
    }
    updateResizeCursor(event->position());
    QWidget::mouseMoveEvent(event);
}

void DesktopMiniPlayer::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_resizing) {
        m_resizing = false;
        m_resizeCorner = ResizeCorner::None;
        m_lastTopLeft = pos();
        m_hasPlacement = true;
        updateResizeCursor(event->position());
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && m_manualDrag) {
        m_manualDrag = false;
        m_lastTopLeft = pos();
        m_hasPlacement = true;
        updateResizeCursor(event->position());
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void DesktopMiniPlayer::leaveEvent(QEvent *event) {
    if (!m_resizing && !m_manualDrag) {
        setResizeCursor(ResizeCorner::None);
    }
    QWidget::leaveEvent(event);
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
        resetLyrics();
        m_feedback.clear();
        m_feedbackTimer.stop();
        m_feedbackError = false;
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

    QString lyricText;
    int lyricLine = -1;
    qreal lyricOverflow = 0.0;
    if (m_shape == Shape::Compact && hasTrack) {
        lyricText = activeLyricText(player.lyrics, current, player.state.value(QStringLiteral("position")).toDouble(),
                                    lyricLine);
        if (!lyricText.isEmpty()) {
            lyricOverflow = qMax<qreal>(
                0.0, QFontMetricsF(lyricFont(font())).horizontalAdvance(lyricText) - CompactSecondaryWidth);
        }
    }
    if (lyricLine != m_lyricLine || lyricText != m_lyricText) {
        m_lyricLine = lyricLine;
        m_lyricText = lyricText;
        m_lyricElapsedMs = 0.0;
        m_lyricShift = 0.0;
        m_lyricTimer.stop();
        m_lyricClock.invalidate();
    }
    m_lyricOverflow = lyricOverflow;
    if (m_lyricOverflow <= 0.0) {
        m_lyricElapsedMs = 0.0;
        m_lyricShift = 0.0;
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
    } else if (player.loading) {
        m_status = QStringLiteral("加载中…");
    } else if (player.failed) {
        m_status = QStringLiteral("播放失败");
    }

    const bool playingNow = hasTrack && !player.loading && !player.failed &&
                            player.state.value(QStringLiteral("playing")).toBool() &&
                            !player.state.value(QStringLiteral("buffering")).toBool();
    updateMarquee(playingNow);

    QString accessible = m_title + QStringLiteral("，") + m_artist + QStringLiteral("，") +
                         clockText(position) + QStringLiteral(" / ") + clockText(duration);
    if (!m_status.isEmpty()) {
        accessible += QStringLiteral("，") + m_status;
    }
    if (m_status.isEmpty() && !m_lyricText.isEmpty()) {
        accessible += QStringLiteral("，歌词：") + m_lyricText;
    }
    setAccessibleDescription(accessible);
    if (hasTrack) {
        setWindowTitle(m_title + QStringLiteral(" — Rhine Mini 播放器"));
    } else {
        setWindowTitle(QStringLiteral("Rhine Mini 播放器"));
    }
    QString tooltip = m_title + QStringLiteral(" — ") + m_artist + QStringLiteral("\n") + clockText(position) +
                      QStringLiteral(" / ") + clockText(duration);
    if (!m_status.isEmpty()) {
        tooltip += QStringLiteral(" · ") + m_status;
    }
    if (m_status.isEmpty() && !m_lyricText.isEmpty()) {
        tooltip += QStringLiteral("\n歌词：") + m_lyricText;
    }
    tooltip += QStringLiteral("\n拖动空白处移动 · 拖动四角切换形态 · Esc 返回完整播放器");
    setToolTip(tooltip);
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

void DesktopMiniPlayer::setFeedback(const QString &text, bool error) {
    m_feedback = text;
    m_feedbackError = !text.isEmpty() && error;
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
                setFeedback(music.status, feedbackIsError(music.status));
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
    m_feedbackError = false;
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
            setFeedback(music.status, feedbackIsError(music.status));
        } else {
            refresh();
        }
    });
}

void DesktopMiniPlayer::resetLyrics() {
    m_lyricTimer.stop();
    m_lyricClock.invalidate();
    m_lyricText.clear();
    m_lyricLine = -1;
    m_lyricOverflow = 0.0;
    m_lyricElapsedMs = 0.0;
    m_lyricShift = 0.0;
}

qreal DesktopMiniPlayer::marqueeShift() const {
    if (m_lyricOverflow <= 0.0) {
        return 0.0;
    }
    const qreal scrollMs = m_lyricOverflow / LyricSpeed * 1000.0;
    const qreal cycleMs = 2.0 * LyricHoldMs + scrollMs;
    qreal elapsed = std::fmod(m_lyricElapsedMs, cycleMs);
    if (elapsed <= LyricHoldMs) {
        return 0.0;
    }
    elapsed -= LyricHoldMs;
    if (elapsed < scrollMs) {
        return m_lyricOverflow * elapsed / scrollMs;
    }
    return m_lyricOverflow;
}

void DesktopMiniPlayer::updateMarquee(bool playing) {
    const bool animate = m_active && m_shape == Shape::Compact && m_status.isEmpty() && playing &&
                         !m_lyricText.isEmpty() && m_lyricOverflow > 0.0;
    if (!animate) {
        m_lyricTimer.stop();
        m_lyricClock.invalidate();
        return;
    }
    if (!m_lyricTimer.isActive()) {
        m_lyricClock.start();
        m_lyricTimer.start();
    }
}

void DesktopMiniPlayer::advanceMarquee() {
    if (!m_lyricClock.isValid()) {
        m_lyricClock.start();
        return;
    }
    const qint64 elapsedNs = m_lyricClock.restart();
    m_lyricElapsedMs += qreal(elapsedNs) / 1000000.0;
    const qreal cycleMs = 2.0 * LyricHoldMs + m_lyricOverflow / LyricSpeed * 1000.0;
    if (cycleMs > 0.0) {
        m_lyricElapsedMs = std::fmod(m_lyricElapsedMs, cycleMs);
    }
    m_lyricShift = marqueeShift();
    update();
}

void DesktopMiniPlayer::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    setFocus(Qt::OtherFocusReason);
}

void DesktopMiniPlayer::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    const bool glass = m_appearance == Appearance::Glass;
    const Palette &p = paletteFor(m_appearance);
    const QRectF bounds = QRectF(rect());
    const qreal surfaceRadius = m_shape == Shape::Compact ? CompactRadius : CardRadius;
    if (glass) {
        paintGlassSurface(painter, bounds, surfaceRadius);
    } else {
        paintRhineSurface(painter, bounds, surfaceRadius, p);
    }

    QRectF coverRect;
    qreal coverRadius = 9.0;
    QRectF titleRect;
    QRectF secondaryRect;
    QRectF trackRect;
    QRectF timeRect;
    int titlePx = 14;
    int secondaryPx = 11;
    bool centered = false;
    bool showTime = false;
    switch (m_shape) {
    case Shape::Square:
        coverRect = QRectF(75, 18, 150, 150);
        coverRadius = 14;
        titleRect = QRectF(24, 172, 252, 23);
        secondaryRect = QRectF(24, 198, 252, 17);
        titlePx = 17;
        secondaryPx = 12;
        centered = true;
        trackRect = QRectF(28, 227.5, 244, 2.5);
        break;
    case Shape::Wide:
        coverRect = QRectF(24, 32, 208, 208);
        coverRadius = 16;
        titleRect = QRectF(260, 34, 232, 29);
        secondaryRect = QRectF(260, 66, 232, 18);
        titlePx = 20;
        secondaryPx = 13;
        trackRect = QRectF(260, 146, 232, 2.5);
        timeRect = QRectF(260, 155, 232, 18);
        showTime = true;
        break;
    case Shape::Compact:
    default:
        coverRect = QRectF(12, 10, 44, 44);
        coverRadius = 9;
        titleRect = QRectF(68, 12, 126, 21);
        secondaryRect = QRectF(68, 33, 126, 16);
        trackRect = QRectF(24, 58, 352, 2.5);
        break;
    }

    if (!m_cover.isNull()) {
        QPainterPath coverClip;
        coverClip.addRoundedRect(coverRect, coverRadius, coverRadius);
        painter.save();
        painter.setClipPath(coverClip);
        const QSize scaled = m_cover.size().scaled(coverRect.size().toSize(), Qt::KeepAspectRatioByExpanding);
        const QRect source((m_cover.width() - scaled.width()) / 2, (m_cover.height() - scaled.height()) / 2,
                           scaled.width(), scaled.height());
        painter.drawImage(coverRect, m_cover, source);
        QLinearGradient veil(coverRect.topLeft(), coverRect.bottomRight());
        veil.setColorAt(0.0, glass ? QColor(220, 242, 255, 10) : p.coverVeilLight);
        veil.setColorAt(1.0, glass ? QColor(4, 12, 25, 22) : p.coverVeilDark);
        painter.fillRect(coverRect, veil);
        painter.restore();
        const QRectF border = coverRect.adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath outline;
        outline.addRoundedRect(border, coverRadius - 0.5, coverRadius - 0.5);
        QLinearGradient edge(border.topLeft(), border.bottomRight());
        edge.setColorAt(0.0, glass ? QColor(239, 250, 255, 112) : p.coverEdgeTop);
        edge.setColorAt(0.5, glass ? QColor(167, 213, 246, 44) : p.coverVeilLight);
        edge.setColorAt(1.0, glass ? QColor(110, 155, 199, 62) : p.coverEdgeBottom);
        painter.setPen(QPen(QBrush(edge), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(outline);
    } else if (glass) {
        paintFrostCover(painter, coverRect, coverRadius);
    } else {
        paintRhineCover(painter, coverRect, coverRadius, p);
    }

    qint64 positionMs = 0;
    qint64 durationMs = 0;
    if (m_engine && m_engine->app && !m_engine->app->music.player.current.isEmpty()) {
        const auto &state = m_engine->app->music.player.state;
        positionMs = qint64(state.value(QStringLiteral("position")).toDouble());
        durationMs = qint64(state.value(QStringLiteral("duration")).toDouble());
    }
    const qreal progress = durationMs > 0 ? qBound(0.0, double(positionMs) / double(durationMs), 1.0) : 0.0;

    const Qt::Alignment horizontal = centered ? Qt::AlignHCenter : Qt::AlignLeft;
    QFont titleFont = font();
    titleFont.setPixelSize(titlePx);
    titleFont.setWeight(QFont::DemiBold);
    painter.setFont(titleFont);
    painter.setPen(glass ? QColor(243, 249, 255) : p.title);
    const QString title = QFontMetrics(titleFont).elidedText(m_title, Qt::ElideRight, qRound(titleRect.width()));
    painter.drawText(titleRect, horizontal | Qt::AlignVCenter | Qt::TextSingleLine, title);

    QFont secondaryFont = font();
    secondaryFont.setPixelSize(secondaryPx);
    const bool showingStatus = !m_status.isEmpty();
    const bool showingLyric = !showingStatus && !m_lyricText.isEmpty();
    if (showingLyric) {
        secondaryFont = lyricFont(font());
    } else if (showingStatus) {
        secondaryFont.setWeight(QFont::Medium);
    }
    painter.setFont(secondaryFont);
    if (showingLyric) {
        painter.setPen(glass ? p.status : p.title);
    } else if (!showingStatus) {
        painter.setPen(glass ? QColor(169, 184, 202) : p.secondary);
    } else if (m_status == QStringLiteral("播放失败") || (!m_feedback.isEmpty() && m_feedbackError)) {
        painter.setPen(glass ? QColor(255, 186, 176) : p.error);
    } else {
        painter.setPen(glass ? QColor(187, 225, 249) : p.status);
    }
    if (showingLyric) {
        painter.save();
        painter.setClipRect(secondaryRect);
        painter.drawText(secondaryRect.translated(-m_lyricShift, 0.0),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, m_lyricText);
        painter.restore();
    } else {
        const QString secondary = showingStatus ? m_status : m_artist;
        const QString secondaryText =
            QFontMetrics(secondaryFont).elidedText(secondary, Qt::ElideRight, qRound(secondaryRect.width()));
        painter.drawText(secondaryRect, horizontal | Qt::AlignVCenter | Qt::TextSingleLine, secondaryText);
    }

    const qreal trackRadius = trackRect.height() / 2.0;
    painter.setPen(Qt::NoPen);
    painter.setBrush(glass ? QColor(151, 181, 212, 44) : p.track);
    painter.drawRoundedRect(trackRect, trackRadius, trackRadius);
    if (progress > 0.0) {
        const qreal fillWidth = qMax(trackRect.height(), trackRect.width() * progress);
        const QRectF fillRect(trackRect.left(), trackRect.top(), fillWidth, trackRect.height());
        QLinearGradient lit(trackRect.left(), trackRect.top(), trackRect.right(), trackRect.top());
        lit.setColorAt(0.0, glass ? QColor(242, 251, 255, 248) : p.progressStart);
        lit.setColorAt(0.62, glass ? QColor(188, 233, 255, 247) : p.progressMid);
        lit.setColorAt(1.0, glass ? QColor(148, 215, 255, 246) : p.progressEnd);
        painter.setBrush(lit);
        painter.drawRoundedRect(fillRect, trackRadius, trackRadius);
    }

    if (showTime) {
        QFont timeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        timeFont.setPixelSize(11);
        timeFont.setWeight(QFont::Medium);
        painter.setFont(timeFont);
        painter.setPen(glass ? QColor(197, 217, 236, 224) : p.time);
        painter.drawText(timeRect, Qt::AlignLeft | Qt::AlignVCenter, clockText(positionMs));
        painter.setPen(glass ? QColor(148, 173, 200, 220) : p.timeMuted);
        painter.drawText(timeRect, Qt::AlignRight | Qt::AlignVCenter, clockText(durationMs));
    }
}
