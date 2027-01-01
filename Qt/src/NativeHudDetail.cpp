#include "AppBrand.h"
#include "NativeHud.h"
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebMusic.h"
#endif
#include "CollectionDetailCard.h"
#include "DiscoverArtwork.h"
#include "MusicData.h"
#include "PlatformFeatures.h"
#include "PlayerBar.h"
#include "ProviderRegistry.h"
#include "SongDetailCard.h"
#include <QPointer>
#include <QRegularExpression>
#include <QTextBoundaryFinder>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace {
QString displayTrackTitle(const QJsonObject &track) {
    const auto title = track["title"].toString();
    const auto translation = track["translatedTitle"].toString().simplified();
    if (translation.isEmpty() || title.trimmed() == translation) {
        return title;
    }
    const auto suffix = QStringLiteral("（") + translation + QStringLiteral("）");
    if (title.trimmed().endsWith(suffix) || title.trimmed().endsWith("(" + translation + ")")) {
        return title;
    }
    return title + suffix;
}

struct SongWiki {
    QString source;
    QString text;
};

SongWiki overviewWiki(const QString &wiki) {
    static const QRegularExpression field(QStringLiteral(R"(^\s*(来源|影视节目)\s*[:：]\s*(.*)$)"));
    QStringList lines;
    QString source;
    for (const auto &line : wiki.split('\n')) {
        const auto match = field.match(line);
        const auto name = match.capturedView(1);
        if (name == u"来源") {
            source = match.captured(2).trimmed();
        } else if (name == u"影视节目") {
            lines.append(QStringLiteral("相关节目：") + match.captured(2).trimmed());
        } else {
            lines.append(line);
        }
    }
    return {source, lines.join('\n').trimmed()};
}

QString localBitDepth(int value) {
    return value > 0 ? QStringLiteral("%1 bit").arg(value) : QStringLiteral("未知");
}

QString localSampleRate(int value) {
    if (value <= 0) {
        return QStringLiteral("未知");
    }
    auto text = QString::number(value / 1000., 'f', 3);
    while (text.endsWith('0')) {
        text.chop(1);
    }
    if (text.endsWith('.')) {
        text.chop(1);
    }
    return text + QStringLiteral(" kHz");
}

QString localBitrate(const QJsonValue &value) {
    const auto bitrate = qRound64(value.toDouble());
    return bitrate > 0 ? QStringLiteral("%1 kbps").arg(bitrate) : QStringLiteral("未知");
}

QString localChannels(int value) {
    if (value == 1) {
        return QStringLiteral("单声道");
    }
    if (value == 2) {
        return QStringLiteral("立体声");
    }
    return value > 0 ? QStringLiteral("%1 声道").arg(value) : QStringLiteral("未知");
}

QString localFileSize(qint64 bytes) {
    if (bytes <= 0) {
        return QStringLiteral("未知");
    }
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    const QStringList units{QStringLiteral("KB"), QStringLiteral("MB"), QStringLiteral("GB"), QStringLiteral("TB")};
    auto value = bytes / 1024.;
    qsizetype unit = 0;
    while (value >= 1024. && unit + 1 < units.size()) {
        value /= 1024.;
        ++unit;
    }
    return QString::number(value, 'f', 1) + QLatin1Char(' ') + units.at(unit);
}

QString localTotalDuration(qint64 milliseconds) {
    if (milliseconds <= 0) {
        return QStringLiteral("未知");
    }
    const auto seconds = (milliseconds + 500) / 1000;
    if (seconds >= 3600) {
        return QStringLiteral("%1:%2:%3")
            .arg(seconds / 3600).arg(seconds / 60 % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(seconds / 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

QString localNumberWithTotal(const QJsonObject &track, const QString &numberKey, const QString &totalKey) {
    const auto number = track[numberKey].toString().trimmed();
    const auto total = track[totalKey].toInt();
    if (!number.isEmpty() && total > 0) {
        return number + QStringLiteral(" / ") + QString::number(total);
    }
    if (!number.isEmpty()) {
        return number;
    }
    return total > 0 ? QStringLiteral("共 %1").arg(total) : QString();
}

/**
 * 竖屏歌曲操作面板只有 4 行空间，这里生成按重要性排序的本地文件摘要。
 * 未知项直接省略而不是写“未知”，版权放最后，被截断时损失最小。
 */
QString localCompactSummary(const QJsonObject &track) {
    QStringList technical;
    const auto format = track["format"].toString().trimmed().toUpper();
    if (!format.isEmpty()) {
        technical.append(format);
    }
    if (track["bitDepth"].toInt() > 0) {
        technical.append(localBitDepth(track["bitDepth"].toInt()));
    }
    if (track["sampleRate"].toInt() > 0) {
        technical.append(localSampleRate(track["sampleRate"].toInt()));
    }
    if (qRound64(track["bitrate"].toDouble()) > 0) {
        technical.append(localBitrate(track["bitrate"]));
    }
    if (track["channels"].toInt() > 0) {
        technical.append(localChannels(track["channels"].toInt()));
    }

    QStringList archive;
    const auto fileSize = track["fileSize"].toVariant().toLongLong();
    if (fileSize > 0) {
        archive.append(localFileSize(fileSize));
    }
    const auto date = track["date"].toString().trimmed();
    if (!date.isEmpty()) {
        archive.append(date);
    }

    QStringList position;
    const auto trackPosition = localNumberWithTotal(track, "trackNumber", "trackTotal");
    if (!trackPosition.isEmpty()) {
        position.append(QStringLiteral("曲目 ") + trackPosition);
    }
    const auto discPosition = localNumberWithTotal(track, "discNumber", "discTotal");
    if (!discPosition.isEmpty()) {
        position.append(QStringLiteral("碟号 ") + discPosition);
    }

    QStringList lines;
    const QList<QStringList> groups{technical, archive, position};
    for (const auto &group : groups) {
        if (!group.isEmpty()) {
            lines.append(group.join(QStringLiteral(" · ")));
        }
    }
    const auto copyright = track["copyright"].toString().trimmed();
    if (!copyright.isEmpty()) {
        lines.append(QStringLiteral("版权 ") + copyright);
    }
    // 标签全部缺失时退回文件路径，避免整块留空。
    if (lines.isEmpty()) {
        lines.append(track["path"].toString());
    }
    return lines.join('\n');
}
}

HudUi::Canvas NativeHud::componentCanvas() {
    return {
        [this](double x, double y, double width, double height, QJsonArray color) {
            fill(x, y, width, height, color);
        },
        [this](QString value, double x, double y, double size, QString weight, QJsonArray color) {
            text(value, x, y, size, weight, 0, color);
        },
        [this](QString value, double x, double y, double size, double width, QString weight) {
            limited(value, x, y, size, width, weight);
        },
        [this](QString value, double size, double width, QString weight) {
            return fit(value, size, width, weight);
        },
        [this](double x, double y, double width, double height, QString action, QString label) {
            hit(x, y, width, height, action, label);
        },
        [this](QString key, double x, double y, double width, double height) {
            image(key, x, y, width, height);
        },
        [this](const SongDetailCard::Action &action, double x, double y, double size, double width) {
            songDetailLink(action, x, y, size, width);
        },
        [this](QRectF rect, double radius, QJsonArray color) {
            op({"fill-path", HudUi::roundedRectPath(rect, radius), color});
        },
        [this](QRectF rect, QString value, double size, QString weight, QJsonArray color) {
            controlLabel(rect, value, size, weight, color);
        },
        [this](QRectF rect, bool liked) {
            if (!m_contentSink) {
                if (m_music->favoritePending(m_music->current)) {
                    PlayerBar::appendFavoriteProgress(commands, rect.center(), 24., ink(), reduced ? -1. : lastTime);
                } else {
                    PlayerBar::appendFavoriteIcon(commands, rect.center(), liked, ink());
                }
            }
        },
        [this](QString value, double size, QString weight) { return m_glyphs->width(value, size, weight); }};
}

void NativeHud::songDetailLink(const SongDetailCard::Action &action, double x, double y, double size,
                               double width) {
    const bool clickable = !action.route.isEmpty();
    const auto label = fit(action.label, size, width - (clickable ? 21 : 0));
    text(label, x, y, size);
    if (clickable) {
        const auto labelWidth = m_glyphs->width(label, size, "regular");
        const auto iconX = x + labelWidth + 8;
        const auto iconY = y + (size * textScale() - 10) / 2 + 1;
        save();
        translate(iconX, iconY);
        op({"path", "M 5 1 L 1 1 L 1 9 L 9 9 L 9 5 M 6 0 L 10 0 L 10 4 M 10 0 L 5 5", 1.1, ink()});
        restore();
        hit(x - 4, y - 5, labelWidth + 25, std::max(30., size * textScale() + 10), action.route,
            action.label);
    }
}

void NativeHud::songDetailText(const QString &value, const QRectF &viewport, bool copy, bool muted) {
    constexpr double size = 16;
    const auto stride = 29 * textScale();
    const auto lines = m_glyphs->wrap(value, viewport.width() - 16, size);
    m_songTextViewport = viewport;
    m_songTextHeight = lines.size() * stride;
    m_songTextScroll = HudScroll::clampOffset(m_songTextScroll, m_songTextHeight, viewport.height());
    const auto visible =
        HudScroll::visibleRange(m_songTextScroll, viewport.height(), stride, lines.size(), 0);
    save();
    clip(viewport.x(), viewport.y(), viewport.width(), viewport.height());
    auto color = ink();
    if (muted) {
        color[3] = .5;
    }
    for (int row = visible.first; row <= visible.last; ++row) {
        text(lines.at(row), viewport.x(), viewport.y() + row * stride - m_songTextScroll, size,
             "regular", 0, color);
    }
    restore();
    if (copy && !lines.isEmpty()) {
        hit(viewport.x(), viewport.y(), viewport.width(), std::min(viewport.height(), m_songTextHeight),
            "detail:copy", "点击复制完整内容");
    }
    drawRail(HudRail::SongText, {viewport.right() - 2, viewport.y(), 2, viewport.height()},
             m_songTextHeight - viewport.height(), m_songTextScroll);
}

QString NativeHud::songOverviewScope(const QJsonObject &track) const {
    // 同一首歌重新选中时，旧请求仍属于上一次选择。
    return PlaybackQueue::identity(track) + ":" + QString::number(m_host->epoch) + ":" +
           QString::number(m_music->selectionGeneration());
}

void NativeHud::loadSongCommentPreview(const QJsonObject &track) {
    if (!m_music->commentsAvailable() || !m_music->comments.hotExcerpt(track).isEmpty()) {
        return;
    }
    if (!m_songCommentPreview) {
        m_songCommentPreview = new CommentsController(m_host, this, false);
        connect(m_songCommentPreview, &CommentsController::changed, m_host, &Host::invalidated);
    }
    m_songCommentPreview->load(track);
}

void NativeHud::loadSongOverviewVideo(const QJsonObject &track, const QJsonObject &candidate,
                                      const MusicApi::Valid &valid) {
    const auto loadPoster = [this, valid](const QJsonObject &video) {
        const auto id = video["id"].toString();
        const auto cover = video["cover"].toString();
        if (id.isEmpty()) {
            m_songOverviewNeedsAlbum = true;
            m_host->invalidate();
            return;
        }
        m_songOverviewVideo = id;
        m_host->invalidate();
        if (cover.isEmpty()) {
            return;
        }
        m_host->loadCover(cover, [this, valid](QString key) {
            if (!valid()) {
                return;
            }
            m_songOverviewPoster = key;
            m_host->invalidate();
        }, 512);
    };
    const auto id = candidate["id"].toString();
    if (!id.isEmpty() && !candidate["cover"].toString().isEmpty()) {
        loadPoster(candidate);
        return;
    }
    auto request = track;
    if (!id.isEmpty()) {
        request["videoID"] = id;
    }
    // 旧插件在可播放 MV 的回包中提供封面。此处只保留封面和版本，点开窗口后才加载视频。
    m_songOverviewApi.call("mv", {request}, [loadPoster, candidate](MusicReply reply) {
        auto video = reply.ok() ? reply.value.toObject() : QJsonObject{};
        if (video["id"].toString().isEmpty()) {
            video["id"] = candidate["id"];
        }
        loadPoster(video);
    }, valid);
}

void NativeHud::prepareSongOverview(const QJsonObject &track) {
    if (!modal.isEmpty() || track["id"].toString().isEmpty()) {
        return;
    }
    const auto scope = songOverviewScope(track);
    if (m_music->isLocal()) {
        if (scope != m_songOverviewScope) {
            m_songOverviewScope = scope;
            m_songOverviewVideo.clear();
            m_songOverviewPoster.clear();
            m_songOverviewNeedsAlbum = false;
            m_songOverviewAlbumRequested = false;
            if (m_songCommentPreview) {
                m_songCommentPreview->clear();
            }
        }
        if (!m_music->albumLoaded && !m_music->trackLoad && !track["album"].toString().trimmed().isEmpty()) {
            QTimer::singleShot(0, this, [this, scope] {
                if (m_music->isLocal() && songOverviewScope(m_music->current) == scope) {
                    m_music->sameAlbum();
                }
            });
        }
        return;
    }
    if (m_host->offline && !m_host->fixture) {
        return;
    }
    if (scope == m_songOverviewScope) {
        return;
    }
    m_songOverviewScope = scope;
    m_songOverviewVideo.clear();
    m_songOverviewPoster.clear();
    m_songOverviewNeedsAlbum = false;
    m_songOverviewAlbumRequested = false;
    if (m_songCommentPreview) {
        m_songCommentPreview->clear();
    }
    const auto valid = [owner = QPointer(this), scope] {
        return owner && owner->m_songOverviewScope == scope &&
               owner->songOverviewScope(owner->m_music->current) == scope;
    };
    QTimer::singleShot(0, this, [this, track, valid] {
        if (!valid()) {
            return;
        }
        loadSongCommentPreview(track);
        const auto provider = track["provider"].toString();
        const auto descriptor = ProviderRegistry::instance().descriptor(provider);
        const auto operations = descriptor["operations"].toObject();
        if (!PlatformFeatures::MusicVideo || !descriptor["capabilities"].toObject()["mv"].toBool() ||
            !operations["mv"].toBool()) {
            m_songOverviewNeedsAlbum = true;
            m_host->invalidate();
            return;
        }
        m_songOverviewApi.provider = provider;
        const auto associated = track["mvID"].toString();
        const QJsonObject direct = associated.isEmpty() || associated == "0"
                                       ? QJsonObject{} : QJsonObject{{"id", associated}};
        if (!operations["mvVersions"].toBool()) {
            loadSongOverviewVideo(track, direct, valid);
            return;
        }
        m_songOverviewApi.call("mvVersions", {track}, [this, track, valid, direct](MusicReply reply) {
            const auto versions = reply.value.toObject()["versions"].toArray();
            for (const auto &entry : versions) {
                const auto candidate = entry.toObject();
                if (!candidate["id"].toString().isEmpty()) {
                    loadSongOverviewVideo(track, candidate, valid);
                    return;
                }
            }
            if (!direct.isEmpty() || !reply.ok()) {
                loadSongOverviewVideo(track, direct, valid);
            } else {
                m_songOverviewNeedsAlbum = true;
                m_host->invalidate();
            }
        }, valid);
    });
}

void NativeHud::songOverviewBody(const QJsonObject &track, const QRectF &viewport) {
    prepareSongOverview(track);
    if (m_music->isLocal()) {
        localFileInfoBody(track, viewport);
        return;
    }
    const bool current = m_songOverviewScope == songOverviewScope(track);
    const bool hasVideo = current && !m_songOverviewVideo.isEmpty();
    const auto poster = current ? m_host->image(m_songOverviewPoster) : QImage{};
    auto &music = *m_music;
    if (current && m_songOverviewNeedsAlbum && !m_songOverviewAlbumRequested && !music.detailLoading &&
        !music.trackLoad && !music.albumLoaded && !track["albumID"].toString().isEmpty()) {
        m_songOverviewAlbumRequested = true;
        const auto scope = m_songOverviewScope;
        QTimer::singleShot(0, this, [this, scope] {
            if (songOverviewScope(m_music->current) == scope) {
                m_music->sameAlbum();
            }
        });
    }

    const auto x = viewport.x();
    const auto y = viewport.y();
    const auto width = viewport.width();
    const auto scale = textScale();
    constexpr double commentSize = 19;
    const auto wrapComment = [this, width](const QString &value) {
        return m_glyphs->wrap(value, width, commentSize, "bold");
    };
    const auto fitsComment = [&](const QString &value) {
        const auto lines = wrapComment(value);
        return lines.size() <= 2 && std::all_of(lines.cbegin(), lines.cend(), [&](const QString &line) {
            return m_glyphs->width(line, commentSize, "bold") <= width;
        });
    };
    auto comment = current ? music.comments.hotExcerpt(track, fitsComment) : QString{};
    if (current && comment.isEmpty() && m_songCommentPreview) {
        comment = m_songCommentPreview->hotExcerpt(track, fitsComment);
    }
    const auto commentLines = comment.isEmpty() ? QStringList{} : wrapComment(comment);
    const auto commentHeight = commentLines.isEmpty() ? 0. : (34 + commentLines.size() * 28) * scale;
    const auto topHeight = std::max(0., viewport.height() - commentHeight);

    const auto wiki = overviewWiki(track["wiki"].toString()).text;
    const bool hasWiki = !wiki.isEmpty() && !wiki.startsWith(QStringLiteral("百科暂时无法读取："));
    const auto identity = PlaybackQueue::identity(track);
    QList<qsizetype> albumTracks;
    if (!hasVideo && music.albumLoaded) {
        for (qsizetype row = 0; row < music.tracks.size() && albumTracks.size() < 5; ++row) {
            const auto song = music.tracks.at(row).toObject();
            if (song["kind"] == "song" && PlaybackQueue::identity(song) != identity) {
                albumTracks.append(row);
            }
        }
    }
    const auto headingHeight = 26 * scale;
    const bool hasSide = hasVideo || !albumTracks.isEmpty();
    if (topHeight > headingHeight && (hasWiki || hasSide)) {
        constexpr double gap = 24.;
        const auto leftWidth = hasWiki && hasSide ? std::min(360., width * .4) : width;
        if (hasWiki) {
            const auto wikiX = hasSide ? x + leftWidth + gap : x;
            songDetailText(wiki, {wikiX, y, viewport.right() - wikiX, topHeight}, true);
            if (hasSide) {
                auto divider = ink();
                divider[3] = glassDesign() ? .16 : .18;
                fill(wikiX - gap / 2, y, 1, topHeight - 8, divider);
            }
        }
        if (hasVideo) {
            text("关联 MV ↗", x, y, 14, "demibold");
            const auto posterWidth = std::min(leftWidth, 480.);
            auto hitHeight = headingHeight;
            if (!poster.isNull()) {
                const auto posterHeight = std::min(posterWidth * 9 / 16, topHeight - headingHeight);
                auto size = QSizeF(poster.size());
                size.scale(QSizeF(posterWidth, posterHeight), Qt::KeepAspectRatio);
                const auto posterY = y + headingHeight + (posterHeight - size.height()) / 2;
                artworkImage(m_songOverviewPoster, {x, posterY, size.width(), size.height()});
                hitHeight += posterHeight;
            }
            hit(x, y, posterWidth, hitHeight, "song-overview:mv", "打开关联 MV");
        } else if (!albumTracks.isEmpty()) {
            text("同专辑歌曲 ↗", x, y, 14, "demibold");
            hit(x, y, leftWidth, headingHeight, "tab:history", "查看同专辑歌曲");
            const auto rowHeight = 29 * scale;
            const auto count = std::min(albumTracks.size(), qsizetype((topHeight - headingHeight) / rowHeight));
            for (qsizetype row = 0; row < count; ++row) {
                const auto index = albumTracks.at(row);
                const auto title = displayTrackTitle(music.tracks.at(index).toObject());
                const auto rowY = y + headingHeight + row * rowHeight;
                limited(title, x, rowY, 16, leftWidth);
                hit(x, rowY, leftWidth, rowHeight, "music:album-track:" + QString::number(index), title);
            }
        }
    } else if (!hasWiki && !hasSide && topHeight > 0) {
        const auto message = music.detailLoading || (current && music.trackLoad)
                                 ? QStringLiteral("正在读取歌曲相关信息…")
                                 : QStringLiteral("哎呀，这首歌的相关信息有点少呢。");
        songDetailText(message, {x, y, width, topHeight}, false, true);
    }

    if (!commentLines.isEmpty()) {
        const auto commentY = y + topHeight;
        rule(x, commentY, width, glassDesign() ? .16 : .22);
        text("热门评论 ↗", x, commentY + 8 * scale, 16, "bold");
        for (qsizetype row = 0; row < commentLines.size(); ++row) {
            text(commentLines.at(row), x, commentY + (32 + row * 28) * scale, commentSize, "bold");
        }
        hit(x, commentY, width, commentHeight, "song-overview:comments", "查看热门评论");
    }
}

void NativeHud::localFileInfoBody(const QJsonObject &track, const QRectF &viewport) {
    auto foreground = ink();
    auto muted = foreground;
    muted[3] = .66;
    const QList<QPair<QString, QString>> technical{
        {QStringLiteral("位深"), localBitDepth(track["bitDepth"].toInt())},
        {QStringLiteral("采样率"), localSampleRate(track["sampleRate"].toInt())},
        {QStringLiteral("比特率"), localBitrate(track["bitrate"])},
        {QStringLiteral("声道"), localChannels(track["channels"].toInt())},
    };
    const auto format = track["format"].toString().trimmed().toUpper();
    const auto date = track["date"].toString().trimmed();
    const QList<QPair<QString, QString>> file{
        {QStringLiteral("格式"), format.isEmpty() ? QStringLiteral("未知") : format},
        {QStringLiteral("文件大小"), localFileSize(track["fileSize"].toVariant().toLongLong())},
        {QStringLiteral("发行时间"), date.isEmpty() ? QStringLiteral("未知") : date},
    };
    const double x = viewport.x();
    const double width = viewport.width();
    const double right = viewport.right();
    const double top = viewport.y() + 2;
    constexpr double gap = 18;
    const double columnWidth = (width - gap * 3) / 4;
    for (qsizetype index = 0; index < technical.size(); ++index) {
        const double columnX = x + index * (columnWidth + gap);
        text(technical.at(index).first, columnX, top, 12, "regular", 0, muted);
        text(technical.at(index).second, columnX, top + 23, 17, "demibold", 0, foreground);
    }
    const double secondRow = top + 54;
    const double fileColumnWidth = (width - gap * 2) / 3;
    for (qsizetype index = 0; index < file.size(); ++index) {
        const double columnX = x + index * (fileColumnWidth + gap);
        text(file.at(index).first, columnX, secondRow, 12, "regular", 0, muted);
        text(file.at(index).second, columnX, secondRow + 23, 17, "demibold", 0, foreground);
    }

    double copyrightLabelY = top + 111;
    const QList<QPair<QString, QString>> auxiliary{
        {QStringLiteral("曲目"), localNumberWithTotal(track, "trackNumber", "trackTotal")},
        {QStringLiteral("碟号"), localNumberWithTotal(track, "discNumber", "discTotal")},
        {QStringLiteral("发行者"), track["publisher"].toString().trimmed()},
    };
    if (std::any_of(auxiliary.cbegin(), auxiliary.cend(), [](const auto &field) { return !field.second.isEmpty(); })) {
        const double auxY = top + 111;
        double auxX = x;
        for (const auto &field : auxiliary) {
            if (field.second.isEmpty()) {
                continue;
            }
            const double labelWidth = m_glyphs->width(field.first, 11, "regular");
            if (right - auxX - labelWidth - 7 < 28) {
                break;
            }
            text(field.first, auxX, auxY, 11, "regular", 0, muted);
            const double valueX = auxX + labelWidth + 7;
            const double available = right - valueX;
            if (field.first == QStringLiteral("发行者")) {
                limited(field.second, valueX, auxY, 14, available, "regular");
                auxX = right;
            } else {
                const double valueWidth = m_glyphs->width(field.second, 14, "regular");
                if (valueWidth + 22 > available) {
                    limited(field.second, valueX, auxY, 14, available, "regular");
                    auxX = right;
                } else {
                    text(field.second, valueX, auxY, 14, "regular", 0, foreground);
                    auxX = valueX + valueWidth + 22;
                }
            }
        }
        copyrightLabelY = top + 142;
    }

    const auto copyright = track["copyright"].toString().trimmed();
    const auto value = copyright.isEmpty() ? QStringLiteral("未知") : copyright;
    text(QStringLiteral("版权"), x, copyrightLabelY, 12, "regular", 0, muted);
    const double firstLine = copyrightLabelY + 24;
    constexpr double stride = 23;
    const int availableLines = std::max(1, int((viewport.bottom() - firstLine) / stride) + 1);
    auto lines = m_glyphs->wrap(value, width, 15, "regular");
    if (lines.size() > availableLines) {
        lines = lines.mid(0, availableLines);
    }
    for (qsizetype row = 0; row < lines.size(); ++row) {
        text(lines.at(row), x, firstLine + row * stride, 15, "regular", 0, foreground);
    }
}

void NativeHud::songAlbumPanel(double x, double width, const HudUi::Context &ui) {
    auto &music = *m_music;
    const auto &item = music.current;
    const bool local = music.isLocal();
    const bool loadingAlbum = music.trackLoad && !music.albumLoaded;
    const bool awaitingAlbum = local && !music.albumLoaded;
    constexpr double divider = 555;
    constexpr double rowHeight = SongAlbumTrackRowHeight;
    constexpr double listTop = 612;
    constexpr double listBottom = 945;
    const double coverSize = std::min(212., width * 0.37);
    const QRectF coverBounds(x + width - coverSize, 282, coverSize, coverSize);
    const double textWidth = coverBounds.left() - x - 24;
    const auto album = item["album"].toString();
    limited(album.isEmpty() ? QStringLiteral("专辑信息") : album, x, 282, 30, textWidth, "bold");
    if (!m_songAlbumArtwork) {
        m_songAlbumArtwork = new DiscoverArtwork(m_host, this);
    }
    auto coverUrl = item["albumCover"].toString();
    if (coverUrl.isEmpty()) {
        coverUrl = item["cover"].toString();
    }
    const auto coverScope = music.provider + ":" + QString::number(music.accountGeneration()) + ":" +
                            item["albumID"].toString();
    m_songAlbumArtwork->show(coverScope, {coverUrl});
    const auto coverKey = m_songAlbumArtwork->image(coverUrl);
    const auto cover = m_host->image(coverKey);
    auto mat = ink();
    mat[3] = 0.08;
    fill(coverBounds.x(), coverBounds.y(), coverSize, coverSize, mat);
    if (!cover.isNull()) {
        auto size = QSizeF(cover.size());
        size.scale(coverBounds.size(), Qt::KeepAspectRatio);
        auto imageBounds = QRectF(QPointF(), size);
        imageBounds.moveCenter(coverBounds.center());
        image(coverKey, imageBounds.x(), imageBounds.y(), size.width(), size.height());
    } else if (coverUrl.isEmpty() && !loadingAlbum && !awaitingAlbum) {
        centeredText("暂无封面", coverBounds.center().x(), coverBounds.center().y(), 12, "regular", true);
    }
    songDetailLink({"在资料库打开", "music:open-album"}, coverBounds.left(), coverBounds.bottom() + 12,
                   std::min(14., 17. / textScale()), coverSize);
    const auto artist = item["artist"].toString();
    const auto date = (local ? item["albumDate"].toString() : QString()).isEmpty()
                          ? item["date"].toString() : item["albumDate"].toString();
    QStringList metadata;
    if (!artist.isEmpty()) {
        metadata.append(artist);
    }
    if (!date.isEmpty()) {
        metadata.append(date);
    }
    limited(metadata.join("  ·  "), x, 334, 15, textWidth);
    double descriptionLabelY = 370;
    double descriptionTop = 400;
    auto foreground = ink();
    auto muted = foreground;
    muted[3] = .66;
    if (local) {
        auto copyright = item["albumCopyright"].toString().trimmed();
        if (copyright.isEmpty()) {
            copyright = QStringLiteral("未知");
        }
        const double labelWidth = m_glyphs->width(QStringLiteral("版权"), 12, "regular");
        const double valueX = x + labelWidth + 10;
        const double valueWidth = std::max(40., textWidth - labelWidth - 10);
        const double minimumDescriptionHeight = 2.2 * 29 * textScale();
        const int maxCopyrightLines = std::max(1, 1 + int((132 - minimumDescriptionHeight) / 20));
        auto copyrightLines = m_glyphs->wrap(copyright, valueWidth, 14, "regular");
        const bool truncated = copyrightLines.size() > maxCopyrightLines;
        if (truncated) {
            copyrightLines = copyrightLines.mid(0, maxCopyrightLines);
        }
        text(QStringLiteral("版权"), x, 357, 12, "regular", 0, muted);
        for (qsizetype row = 0; row < copyrightLines.size(); ++row) {
            auto line = copyrightLines.at(row);
            if (truncated && row == copyrightLines.size() - 1) {
                line = fit(line + QStringLiteral("…"), 14, valueWidth, "regular");
            }
            text(line, valueX, 357 + row * 20, 14, "regular", 0, foreground);
        }
        descriptionLabelY = 382 + std::max<qsizetype>(0, copyrightLines.size() - 1) * 20;
        descriptionTop = 410 + std::max<qsizetype>(0, copyrightLines.size() - 1) * 20;
    }
    text("专辑简介", x, descriptionLabelY, 14, "demibold");
    auto description = local ? item["albumDescription"].toString() : item["description"].toString();
    if (local && item["albumDescriptionSource"].toString() == QStringLiteral("comment") && !description.isEmpty()) {
        description.prepend(QStringLiteral("（摘自歌曲备注）\n"));
    }
    const auto placeholder = loadingAlbum || awaitingAlbum ? QStringLiteral("正在读取专辑信息…")
                                                          : QStringLiteral("暂无专辑简介");
    const double descriptionHeight = divider - descriptionTop - 13;
    songDetailText(description.isEmpty() ? placeholder : description,
                   {x, descriptionTop, textWidth, descriptionHeight}, false);
    rule(x, divider, width, 0.22);
    const auto trackCount = std::max(music.trackIDs.size(), music.tracks.size());
    QString header = QStringLiteral("同专辑曲目");
    if (trackCount > 0) {
        header += QStringLiteral("  ·  %1 首").arg(trackCount);
        if (local) {
            header += QStringLiteral("  ·  总时长 %1").arg(localTotalDuration(item["albumDuration"].toVariant().toLongLong()));
        }
    }
    limited(header, x, 574, 14, width, "demibold");
    if (music.tracks.isEmpty()) {
        if (!loadingAlbum && !awaitingAlbum && !music.albumLoaded) {
            button("重新读取专辑", x, listTop, 160, 40, "tab:history", 15);
        } else {
            text(loadingAlbum || awaitingAlbum ? "正在读取曲目…" : "暂无曲目信息", x, listTop, 16);
        }
    }
    const QRectF viewport(x, listTop, width, listBottom - listTop);
    m_songTrackViewport = viewport;
    const double contentHeight = music.tracks.size() * rowHeight;
    m_songTrackScroll = HudScroll::clampOffset(m_songTrackScroll, contentHeight, viewport.height());
    const auto visible =
        HudScroll::visibleRange(m_songTrackScroll, viewport.height(), rowHeight, music.tracks.size(), 0);
    const auto firstHit = hits.size();
    save();
    clip(x, listTop, width, viewport.height());
    const auto current = PlaybackQueue::identity(item);
    const auto keyword = music.keyword.trimmed();
    const QJsonArray matchColor{0.835, 0.639, 0.282, 1};
    constexpr double numberInset = 9.;
    constexpr double numberSize = 11.;
    const auto numberWidth = m_glyphs->width(MusicData::pad(int(music.tracks.size())), numberSize);
    const auto titleX = x + std::max(35., numberInset + numberWidth + 8.);
    const auto titleRight = x + width - 85.;
    const auto titleSize = std::min(16., 21. / textScale());
    for (int row = visible.first; row <= visible.last; ++row) {
        const auto song = music.tracks.at(row).toObject();
        const auto y = listTop + row * rowHeight - m_songTrackScroll;
        const auto title = displayTrackTitle(song);
        const auto performer = song["artist"].toString();
        ui.components.listRow(ui, {x, y, width - 12, rowHeight}, PlaybackQueue::identity(song) == current);
        text(MusicData::pad(row + 1), x + numberInset, y + 11, numberSize);
        const auto titleWidth = searchTitle(title, keyword, titleX, y + 8, titleSize,
                                            titleRight - titleX, "bold", matchColor);
        const auto performerX = titleX + titleWidth + 7.;
        if (!performer.isEmpty() && titleRight - performerX >= 36.) {
            limited("/ " + performer, performerX, y + 8, titleSize, titleRight - performerX);
        }
        text(MusicData::time(song), x + width - 65, y + 11, 12);
        hit(x, y, width - 12, rowHeight - 1, "music:album-track:" + QString::number(row), title);
    }
    restore();
    HudScroll::clipHits(hits, firstHit, viewport);
    drawRail(HudRail::Album, {viewport.right() - 2, listTop, 2, viewport.height()},
             contentHeight - viewport.height(), m_songTrackScroll);
}

/** 竖屏详情的正文：本地曲目只给 4 行摘要，其余来源沿用 body()。 */
QString NativeHud::mobileBody() const {
    if (m_music->isLocal()) {
        return localCompactSummary(m_music->current);
    }
    return body();
}

QString NativeHud::body() const {
    const auto item = m_music->current;
    if (m_music->isLocal()) {
        const auto format = item["format"].toString().trimmed().toUpper();
        const auto date = item["date"].toString().trimmed();
        const auto copyright = item["copyright"].toString().trimmed();
        QStringList lines{
            QStringLiteral("文件信息"),
            QStringLiteral("位深：") + localBitDepth(item["bitDepth"].toInt()),
            QStringLiteral("采样率：") + localSampleRate(item["sampleRate"].toInt()),
            QStringLiteral("比特率：") + localBitrate(item["bitrate"]),
            QStringLiteral("声道：") + localChannels(item["channels"].toInt()),
            QStringLiteral("格式：") + (format.isEmpty() ? QStringLiteral("未知") : format),
            QStringLiteral("文件大小：") + localFileSize(item["fileSize"].toVariant().toLongLong()),
            QStringLiteral("发行时间：") + (date.isEmpty() ? QStringLiteral("未知") : date),
            QStringLiteral("版权：") + (copyright.isEmpty() ? QStringLiteral("未知") : copyright),
        };
        const auto publisher = item["publisher"].toString().trimmed();
        if (!publisher.isEmpty()) {
            lines.append(QStringLiteral("发行者：") + publisher);
        }
        const auto track = localNumberWithTotal(item, "trackNumber", "trackTotal");
        if (!track.isEmpty()) {
            lines.append(QStringLiteral("曲目：") + track);
        }
        const auto disc = localNumberWithTotal(item, "discNumber", "discTotal");
        if (!disc.isEmpty()) {
            lines.append(QStringLiteral("碟号：") + disc);
        }
        lines.append(item["path"].toString());
        return lines.join('\n');
    }
    if (item.isEmpty()) {
        return {};
    }
    if (item["kind"] == "song") {
        if (tab == "overview") {
            const auto wiki = item["wiki"].toString();
            if (!wiki.isEmpty()) {
                return PlatformFeatures::PagedSongDetail && !m_responsive.compact()
                           ? overviewWiki(wiki).text : wiki;
            }
            return m_music->detailLoading ? "正在读取歌曲百科…" : "暂无歌曲百科";
        }
        auto date = item["date"].toString();
        auto description = item["description"].toString();
        if (date.isEmpty()) {
            date = "暂无";
        }
        if (description.isEmpty()) {
            description = "暂无专辑介绍";
        }
        return "专辑：" + item["album"].toString() + "\n歌手：" + item["artist"].toString() + "\n发行日期：" +
               date + "\n" + description;
    }
    if (tab == "overview") {
        const auto description = item["description"].toString();
        return description.isEmpty() ? "暂无简介" : description;
    }
    return "编号：" + item["id"].toString() + "\n名称：" + item["title"].toString() + "\n" +
           item["artist"].toString() + "\n已载入 " + QString::number(m_music->tracks.size()) + " 首";
}

QString NativeHud::detailIdLabel(const QString &raw) {
    if (!m_showSongId) {
        m_detailIdRaw.clear();
        m_detailIdCharacters.clear();
        m_detailIdStart = 0.;
        m_detailIdDrawn = false;
        return {};
    }
    if (raw.isEmpty()) {
        return {};
    }
    if (raw != m_detailIdRaw) {
        m_detailIdRaw = raw;
        m_detailIdStart = lastTime;
        const QStringView digits = QStringView(raw).sliced(raw.startsWith("0x", Qt::CaseInsensitive) ? 2 : 0);
        const bool hex = !digits.isEmpty() && std::all_of(digits.begin(), digits.end(), [](QChar c) {
            return (c >= u'0' && c <= u'9') || (c >= u'A' && c <= u'F') || (c >= u'a' && c <= u'f');
        });
        m_detailIdCharacters.clear();
        QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, raw);
        qsizetype start = 0;
        while (m_detailIdCharacters.size() < 10) {
            const auto end = boundaries.toNextBoundary();
            if (end < 0) {
                break;
            }
            const auto character = raw.mid(start, end - start);
            m_detailIdCharacters.append(hex ? character.toUpper() : character);
            start = end;
        }
    }
    m_detailIdDrawn = true;
    const double elapsed = std::max(0., lastTime - m_detailIdStart);
    if (reduced || elapsed >= DetailIdStep * m_detailIdCharacters.size()) {
        return m_detailIdCharacters.join(QString());
    }
    constexpr QLatin1StringView noise("7@A4#B9%2D5&3F8?");
    const int settled = int(elapsed / DetailIdStep);
    const int tick = int(elapsed / .035);
    QString label;
    for (int i = 0; i < m_detailIdCharacters.size(); ++i) {
        if (i < settled) {
            label += m_detailIdCharacters[i];
        } else {
            label += noise[(tick * 3 + i * 7) % noise.size()];
        }
    }
    return label;
}

void NativeHud::detail(double width, double opacity) {
    auto &music = *m_music;
    const auto item = music.current;
    if (item.isEmpty()) {
        archive(width);
        return;
    }
    if (item["kind"] != "song") {
        container(width, opacity);
        return;
    }
    if (commentsMode && (!music.commentsAvailable())) {
        commentsMode = false;
        if (tab == "comments") {
            tab = "overview";
        }
    }
    if (commentsMode && CommentsController::trackKey(item) != commentsTrackKey) {
        commentsMode = false;
        if (tab == "comments") {
            tab = "overview";
        }
    }
    const auto x = width * 0.56;
    const auto usable = width - x - 59;
    const bool albumAvailable = !item["albumID"].toString().isEmpty() && !music.detailLoading &&
                                (!music.isLocal() || !item["album"].toString().trimmed().isEmpty());
    constexpr double gap = 12;
    const auto buttonWidth = (usable - gap * 2) / 3;
    const auto bounds = detailBounds(width);
    const auto design = frame["glassCase"].toBool() ? HudUi::Design::Glass : HudUi::Design::Rhine;
    const bool paged = !m_responsive.compact();
    const HudUi::Context ui{m_components, {design, dark, textScale()}};
    const auto &theme = ui.components;
    const auto rehearsal = canRehearse() ? HudUi::Action{"逆向分析", "player:rehearsal"} : HudUi::Action{};
    const bool useGlass = !lyricsMode && modal.isEmpty() && !bounds.isEmpty();
    const bool appleGlass = useGlass && m_glassBackend == GlassBackend::Apple;
    const bool frosted = useGlass && m_glassBackend == GlassBackend::Frosted;
    QJsonArray underlay;
    double pageOffset = 0;
    qsizetype pageFirstHit = 0;
    QRectF pageViewport;
    const auto finishPage = [&] {
        if (paged) {
            if (pageOffset != 0) {
                for (auto index = pageFirstHit; index < hits.size(); ++index) {
                    auto target = hits.at(index).toObject();
                    target["x"] = target["x"].toDouble() + pageOffset;
                    hits.replace(index, target);
                }
                HudScroll::clipHits(hits, pageFirstHit, pageViewport);
                for (const auto id : {HudRail::Album, HudRail::Comments, HudRail::SongText,
                                      HudRail::Lyrics, HudRail::LyricsPlain}) {
                    if (m_rails[id].valid) {
                        m_rails[id].track.translate(pageOffset, 0);
                        m_rails[id].thumb.translate(pageOffset, 0);
                    }
                }
            }
            restore();
        }
        restore();
        if (appleGlass) {
            movePageToGlass(bounds, std::move(underlay));
            glassPageSurface.cornerRadius = theme.panelRadius;
        }
    };
    if (!m_responsive.compact()) {
        save();
        alpha(opacity);
        if (frosted) {
            paintFrostedPage(bounds, theme.panelRadius);
        } else if (!lyricsMode && !appleGlass) {
            if (theme.panelRadius > 0) {
                ui.canvas.rounded(bounds, theme.panelRadius, ui.colors.surface);
            } else {
                fill(bounds.x(), bounds.y(), bounds.width(), bounds.height(), ui.colors.surface);
            }
        }
        if (music.archiveCanReturnToPlaybackSource()) {
            control("← 返回正在播放的列表", 59, 211, 310, "archive:return-playing");
        }
        // 播放栏顶部会随窗口高度和字号上移，底部这一组跟着让位，避免压住页脚的会话标识。
        const double footerTop = footerCaptionTop();
        const double footerShift = std::min(0., footerTop - 12. - 979.);
        if (const auto id = detailIdLabel(item["id"].toString()); !id.isEmpty()) {
            text(id, 60, 845 + footerShift, 37);
        }
        if (glassDesign()) {
            auto secondary = ink();
            secondary[3] = .62;
            text("MUSIC DATABASE", 60, 893 + footerShift, 10, "regular", 0, secondary);
            text("DRAG TO INSPECT", 60, 917 + footerShift, 10, "regular", 0, secondary);
            const QString coverLabel = QStringLiteral("查看封面 ↗");
            const double coverWidth =
                std::clamp(m_glyphs->width(coverLabel, 13, "demibold") + 40., 136., 260.);
            const QRectF coverRect(60, 942 + footerShift, coverWidth, 36);
            auto tint = ink();
            tint[3] = .10;
            fillCapsule(coverRect, tint);
            controlLabel(coverRect, coverLabel, 13, "demibold", ink());
            hit(coverRect.x(), coverRect.y(), coverRect.width(), coverRect.height(), "viewer", coverLabel);
        } else {
            text("MUSIC DATABASE", 60, 893 + footerShift, 10);
            text("DRAG TO INSPECT", 60, 917 + footerShift, 10);
            button("查看封面 ↗", 60, 944 + footerShift, 260, 35, "viewer", 14);
        }
        if (lyricsMode) {
            lyricsPanel(x, usable, SongDetailCard::paintRehearsal(ui, rehearsal, x + usable - 72, 280));
            restore();
            return;
        }
        if (appleGlass) {
            restore();
            underlay.swap(commands);
            save();
            alpha(opacity);
        }
        if (paged) {
            const auto identity = PlaybackQueue::identity(item);
            const bool changedSong = identity != m_songDetailKey;
            if (changedSong && !m_songDetailKey.isEmpty() && !commentsMode) {
                tab = "overview";
            }
            if (changedSong) {
                m_songDetailKey = identity;
                m_songTextScroll = 0;
                m_songTrackScroll = 0;
            }
            const int page = commentsMode ? 1 : tab == "history" ? 2 : 0;
            if (page != m_songDetailPage) {
                m_songPageDirection = page > m_songDetailPage ? 1 : -1;
                m_previousSongPage = m_songDetailPage;
                m_songDetailPage = page;
                m_songPageStart = !changedSong && !reduced ? lastTime : -1.;
            }
            if (changedSong) {
                m_songPageStart = -1;
            }
            const auto percent = reduced || m_songPageStart < 0
                                     ? 1.
                                     : std::clamp((lastTime - m_songPageStart) / SongPageDuration, 0., 1.);
            const auto remaining = (1 - percent) * (1 - percent) * (1 - percent);
            pageOffset = m_songPageDirection * 14 * remaining;
            if (changedSong || page != 0 || design != HudUi::Design::Glass || !modal.isEmpty()) {
                m_songActionsExpanded = false;
            }
            HudUi::Tabs tabs{
                {{"歌曲档案", "TRACK RECORD", "tab:overview", 0}}, page, m_previousSongPage, remaining};
            if (music.commentsAvailable()) {
                tabs.items.append({"评论", "COMMENTS", "tab:comments", 1});
            }
            if (albumAvailable) {
                tabs.items.append({"专辑", "ALBUM", "tab:history", 2});
            }
            theme.tabs(ui, {bounds.x(), 220, bounds.width(), 43}, tabs);
            pageViewport = {bounds.x(), 263, bounds.width(), bounds.bottom() - 263};
            pageFirstHit = hits.size();
            save();
            clip(pageViewport.x(), pageViewport.y(), pageViewport.width(), pageViewport.height());
            translate(pageOffset, 0);
            alpha(1 - .55 * remaining);
            m_songTextViewport = {};
            m_songTrackViewport = {};
        }
        if (commentsMode) {
            commentsPanel(x, usable);
            finishPage();
            return;
        }
        if (paged && tab == "history") {
            songAlbumPanel(x, usable, ui);
            finishPage();
            return;
        }
    }
    // 控制器只整理真实数据与可用动作，独立卡片组件只负责绘制。
    SongDetailCard::Model card;
    card.x = x;
    card.width = usable;
    card.dark = dark;
    card.local = music.isLocal();
    card.showSongId = m_showSongId;
    card.id = item["id"].toString();
    card.title = paged ? displayTrackTitle(item) : item["title"].toString();
    card.textScale = textScale();
    const bool canLike = music.canMutate("/like");
    const auto titleSize = paged ? std::min(theme.titleSize, 40. / card.textScale) : 32.;
    const auto titleWidth = usable - (paged && canLike ? theme.favoriteInset : 0.);
    const auto titleLines =
        m_responsive.compact() ? QStringList{} : m_glyphs->wrap(card.title, titleWidth, titleSize, "bold");
    card.titleLines = titleLines.mid(0, 2);
    if (titleLines.size() > 2) {
        card.titleLines[1] += "…";
    }
    card.artist = item["artist"].toString();
    card.album = item["album"].toString();
    card.duration = MusicData::time(item);
    if (paged && !card.local) {
        card.overviewTitle = overviewWiki(item["wiki"].toString()).source;
    }
    const auto &player = music.player;
    const bool isCurrent = PlaybackQueue::identity(item) == PlaybackQueue::identity(player.current) &&
                           !player.loading && !player.failed;
    auto quality = isCurrent ? player.actualQuality : QString();
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    if (music.provider == WebMusic::Id && !isCurrent) {
        quality = "system";
    }
#endif
    if (music.isLocal()) {
        quality = MusicPlayer::localQuality(item);
    }
    const auto qualityInfo = ProviderRegistry::instance().qualityDescription(music.provider, quality);
    auto badgeId = qualityInfo["badge"].toString();
    if (badgeId.isEmpty() && (quality == "sq" || quality == "hq" || quality == "hires")) {
        badgeId = quality;
    }
    card.badgeKey = badgeId.isEmpty() ? QString() : "quality:" + music.provider + ":" + badgeId;
    const auto badge = quality.isEmpty() || card.badgeKey.isEmpty() ? QImage() : m_host->image(card.badgeKey);
    if (!badge.isNull()) {
        card.badgeWidth = std::min(22.0 * badge.width() / badge.height(), (usable - gap) / 2 - 12);
    }
    if (!quality.isEmpty()) {
        auto title = qualityInfo["title"].toString();
        if (title.isEmpty()) {
            title = ProviderRegistry::instance().qualityLabel(
                music.provider, quality,
                quality == "standard" ? QStringLiteral("标准") : QStringLiteral("高品质"));
        }
        if (isCurrent && music.isAppleMusic() && !player.state["audioVariant"].toString().isEmpty()) {
            title = player.state["audioVariant"].toString();
        }
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        else if (music.provider == WebMusic::Id) {
            const auto label = WebMusic::catalogQuality(item);
            if (!label.isEmpty()) {
                title = label;
            }
        }
#endif
        card.quality = title;
        card.qualityTextWidth = m_glyphs->widthAtSize(title, 15 * textScale(), QStringLiteral("regular"));
    }
    card.cached = isCurrent && !music.isLocal() && player.cachedPlayback;
    auto &actions = card.actions;
    actions.play = {"▶ 播放歌曲", "music:play"};
    actions.expanded = m_songActionsExpanded;
    auto &liked = actions.liked;
    const auto playlist = openedPlaylistContext();
    const bool hasPlaylistFeedback = m_playlistFeedbackKey == music.uid + ":" + PlaybackQueue::identity(item);
    if (canLike) {
        liked = music.songLiked(item).value_or(false);
        QString label = liked ? "♥ 已喜欢" : "♡ 喜欢";
        if (!music.isLocal() && !music.uid.isEmpty() && music.supportsOperation("subscriptionStatus")) {
            const auto state = music.subscriptionStates.value(item["key"].toString(), "unknown");
            if (state == "subscribed") {
                liked = true;
                label = "♥ 已喜欢";
            } else if (state == "not-subscribed") {
                liked = false;
                label = "♡ 喜欢";
            }
        }
        actions.favorite = {label, "music:like"};
        if (!music.isLocal()) {
            QString addLabel = playlist && playlist->contained ? "＋ 加入其他歌单" : "＋ 加入歌单";
            if (hasPlaylistFeedback) {
                addLabel = m_playlistFeedback.value("add", addLabel);
            }
            actions.playlist = {addLabel, "music:add-to-playlist"};
        }
    }
    actions.extra = {{"＋ 加入队列", "music:enqueue"}, {"▷ 下一首播放", "music:play-next"}};
    const auto artists = item["artists"].toArray();
    const bool hasArtist = !artists.isEmpty();
    const bool hasAlbum = !item["albumID"].toString().isEmpty();
    if (hasArtist) {
        actions.artist = {hasAlbum ? "歌手作品" : "↗ 歌手作品", "music:artist:0"};
    }
    if (hasAlbum) {
        actions.album = {"打开专辑", "music:open-album"};
    }
    if (paged) {
        for (int index = 0; index < artists.size(); ++index) {
            if (!artists.at(index).toObject()["id"].toString().isEmpty()) {
                card.artistLink = {card.artist, "music:artist:" + QString::number(index)};
                break;
            }
        }
        if (albumAvailable && !card.album.isEmpty()) {
            card.albumLink = {card.album, "tab:history"};
        }
    }
    if (m_responsive.compact()) {
        m_responsive.setSong(card);
        return;
    }
    actions.rehearsal = rehearsal;
    const auto bodyTop = SongDetailCard::paintOverview(card, ui);
    songOverviewBody(item, {x, bodyTop, usable, 898 - bodyTop});
    rule(x, 898, usable, 0.18);
    if (PlatformFeatures::OfficialPlayback && !music.isLocal()) {
        const auto official = ProviderRegistry::instance().text(music.provider, "officialEntry");
        button(official.isEmpty() ? music.providerName() + " ↗" : official, x, 910, buttonWidth, 44,
               "music:official", 13);
    }
    if (ProviderRegistry::instance().capability(music.provider, "preview", false)) {
        button("试听片段", x + buttonWidth + gap, 910, buttonWidth, 44, "music:preview", 13);
    }
    if (playlist && playlist->contained) {
        auto label = QStringLiteral("从歌单移除");
        if (hasPlaylistFeedback) {
            label = m_playlistFeedback.value("remove", label);
        }
        button(fit(label, 13, buttonWidth - 12), x + (buttonWidth + gap) * 2, 910, buttonWidth, 44,
               "music:remove-track", 13);
    }
    finishPage();
}

void NativeHud::loadDetailAfterScroll() {
    auto &music = *m_music;
    const auto layout = containerLayout(width);
    const bool albums =
        music.directory && music.directory->item["kind"] == "artist" && artistTab == "albums";
    int count = music.tracks.size();
    if (music.directory) {
        count = albums ? music.directory->albums.size() : music.directory->songs.size();
    }
    if (trackOffset + layout.rowCount < count) {
        return;
    }
    if (albums) {
        music.loadArtistAlbums();
    } else if (music.directory) {
        music.loadDirectoryPage();
    } else {
        music.loadTrackPage(trackOffset);
    }
}

/** 歌词内容、注音或宽度变化时排版；播放进度只更新可见行和滚动。 */
void NativeHud::lyricsPanel(double x, double width, double actionInset) {
    m_lyricsPlainActive = false;
    const auto fontScale = lyricsFontScale();
    auto &player = m_music->player;
    auto &lyrics = player.lyrics;
    auto muted = ink();
    muted[3] = 0.45;
    limited(player.current.value("title").toString(), x, 278, 20, width - 85 - actionInset, "demibold");
    limited(player.current.value("artist").toString(), x, 310, 13, width - 85 - actionInset);
    button("关闭", x + width - 60, 278, 60, 40, "player:lyrics-close", 14);
    const auto currentProvider = player.current.value("provider").toString();
    const auto sourceButton = [&](double left, double right) {
        if (LyricsController::canSelectSource(currentProvider)) {
            button("歌词来源 ⌃", left, 914, std::min(120., right - left), 32, "player:lyrics-sources", 13);
        }
    };
    constexpr double top = 360;
    constexpr double bottom = 889;
    const auto document = lyrics.document();
    int lyricIndex = lyrics.index;
#if defined(RHINE_MUSICKIT) || defined(RHINE_COMMUNITY_MUSICKIT_JS)
    const auto position = player.lyricFramePosition();
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    const bool wordTiming = m_music->isAppleMusic() && document["timing"] == "word";
    if (wordTiming) {
#else
    if (document["timing"] == "word") {
#endif
        lyricIndex = LyricsController::activeLineIndex(document, position, lyrics.offsetMs);
    }
#endif
    const auto timedLines = document["lines"].toArray();
    const bool timed = !timedLines.isEmpty();
    const auto lines = timed ? timedLines : m_lyricDisplay.cantonesePlainLines();
    if (lines.isEmpty()) {
        save();
        clip(x, top, width, bottom - top);
        const auto plain = document["plainText"].toString();
        auto message = plain.isEmpty() ? lyrics.message : plain;
        if (message.isEmpty()) {
            message = "播放歌曲后显示歌词";
        }
        const auto size = (plain.isEmpty() ? 24 : 27) * fontScale;
        const auto rows = m_glyphs->wrap(message, width - 24, size);
        const auto lineStep = 48 * textScale() * fontScale;
        const auto visibleRows = std::min(9, std::max(1, int((bottom - top - 55) / lineStep) + 1));
        const int plainReach = std::max(0, int(rows.size()) - visibleRows);
        m_lyricsPlainActive = true;
        const double plainShift =
            m_lyricsPlainRowScroll.sync(m_lyricsPlainOffset, lineStep, plainReach);
        const int plainRows = visibleRows + (plainShift > 1e-6 ? 1 : 0);
        for (int index = 0; index < std::min(plainRows, int(rows.size()) - m_lyricsPlainOffset); ++index) {
            text(rows.at(m_lyricsPlainOffset + index), x,
                 top + 55 + index * lineStep - plainShift, size, "bold", 0, muted);
        }
        restore();
        drawRail(HudRail::LyricsPlain, {x + width - 2, top, 2, bottom - top},
                 plainReach * lineStep, m_lyricsPlainRowScroll.position, lineStep);
        sourceButton(x + 180, x + width);
        if (lyrics.status == "error" || lyrics.status == "empty") {
            button("重新查找歌词 ↗", x, 909, 170, 36, "player:lyrics-retry", 14);
        } else if (m_lyricDisplay.canSetCantonese()) {
            button("歌词选项 ⌃", x, 914, 144, 32, "player:lyrics-offset", 13);
        }
        return;
    }
    const auto controls = m_lyricDisplay.controls();
    const double contentWidth = controls.isEmpty() ? width : width - 64;
    if (m_lyricsDocument != document || m_lyricsWidth != contentWidth || m_lyricsFontScale != fontScale) {
        m_lyricsDocument = document;
        m_lyricsWidth = contentWidth;
        m_lyricsFontScale = fontScale;
        m_lyricsLayout.clear();
        double height = 0;
        const auto annotations = m_lyricDisplay.annotations();
        for (qsizetype index = 0; index < lines.size(); ++index) {
            auto row = LyricPronunciation::layoutRow(*m_glyphs, lines.at(index).toObject(),
                                                     annotations.at(index), contentWidth - 24, false,
                                                     m_lyricDisplay.showTranslation(), fontScale);
            row.top = height;
            height += row.height + row.gap;
            m_lyricsLayout.append(std::move(row));
        }
        const auto &last = m_lyricsLayout.constLast();
        m_lyricsBrowseMaximum = timed ? last.top : std::max(0., last.top + last.height + 64 - (bottom - top));
        m_lyricsBrowse.reset();
        m_lyricsLastIndex = timed ? lyricIndex : -1;
        m_lyricsPrefetchIndex = -1;
        m_lyricsLineUpdates = 0;
        m_lyricsPlainRowScroll.reset();
        m_lyricsPlainOffset = 0;
        m_lyricsTarget.reset();
        m_lyricsCurve.reset();
        m_lyricsScroll =
            m_lyricsLayout.at(std::clamp(m_lyricsLastIndex, 0, int(m_lyricsLayout.size()) - 1)).top;
    }
    // 每更新两行歌词重置歌词位置
    if (timed && lyricIndex != m_lyricsLastIndex) {
        m_lyricsLastIndex = lyricIndex;
        if (m_lyricsBrowse && lyricIndex >= 0 && ++m_lyricsLineUpdates >= 2) {
            m_lyricsLineUpdates = 0;
            m_lyricsBrowse.reset();
        }
    }
    const auto active = std::clamp(m_lyricsLastIndex, 0, int(m_lyricsLayout.size()) - 1);
    if (timed && active != m_lyricsPrefetchIndex) {
        m_lyricsPrefetchIndex = active;
        // 并发预排版接下来的 16 行：滚动到它们时不再临时做复杂文字的字形布局。
        LyricPronunciation::prefetchRows(*m_glyphs, m_lyricsLayout, active + 1, 16);
    }
    const bool browsing = m_lyricsBrowse.has_value();
    const auto target = m_lyricsBrowse.value_or(m_lyricsLayout.at(active).top);
    const auto sample =
        m_lyricsCurve ? m_lyricsCurve->sample(lastTime) : std::array<double, 2>{m_lyricsScroll, 0};
    m_lyricsScroll = sample[0];
    if (!m_lyricsTarget || target != *m_lyricsTarget) {
        m_lyricsTarget = target;
        if (reduced || browsing) {
            m_lyricsScroll = target;
            m_lyricsCurve.reset();
        } else {
            m_lyricsCurve.emplace(sample[0], target, sample[1], lastTime, 0.42);
        }
    }
    const double focusY = top + (timed ? 155 : 32);
    const auto activeTime =
        timed && lyricIndex >= 0 ? lines.at(active).toObject()["startMs"] : QJsonValue();
    const bool blurFollowing = m_host->preference("lyrics-blur") != "off";
    save();
    clip(x - 4, top, contentWidth + 8, bottom - top);
    for (int index = 0; index < lines.size(); ++index) {
        const auto line = lines.at(index).toObject();
        const auto &row = m_lyricsLayout.at(index);
        const auto y = focusY + row.top - m_lyricsScroll;
        const double height = row.height;
        if (y + height < top || y > bottom) {
            continue;
        }
        auto color = ink();
        const bool isActive = timed && lyricIndex >= 0 && line["startMs"] == activeTime;
        const bool blurred = timed && blurFollowing && !browsing && lyricIndex >= 0 && index > lyricIndex;
        const auto edge = std::clamp(std::min((y + height - top) / 55, (bottom - y) / 55), 0.0, 1.0);
        const double inactiveOpacity = !timed || browsing ? 0.78 : 0.28;
        color[3] = (isActive ? 1 : inactiveOpacity) * edge;
#if defined(RHINE_MUSICKIT) || defined(RHINE_COMMUNITY_MUSICKIT_JS)
        qsizetype cursor = 0;
#endif
        for (const auto &run : row.runs) {
            using LyricPronunciation::Role;
            const bool original = run.role == Role::Original;
            const auto weight = original || run.role == Role::Translation ? "bold" : "regular";
            auto runColor = color;
            if (!original) {
                runColor[3] = color.at(3).toDouble() * (run.role == Role::Translation ? 0.65 : 0.82);
            }
#if defined(RHINE_MUSICKIT) || defined(RHINE_COMMUNITY_MUSICKIT_JS)
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
            if (wordTiming && isActive && original) {
#else
            if (isActive && original) {
#endif
                const auto time = position + lyrics.offsetMs + document["offsetMs"].toDouble();
                const auto fill = LyricPronunciation::sungWidth(*m_glyphs, line, run, time, cursor);
                if (fill >= 0) {
                    auto dim = runColor;
                    dim[3] = edge * .4;
                    text(run.text, x + run.x, y + run.y, run.size, weight, 0, dim);
                    if (fill > 0) {
                        save();
                        clip(x + run.x, y + run.y - run.size, fill, run.size * 3);
                        text(run.text, x + run.x, y + run.y, run.size, weight, 0, runColor);
                        restore();
                    }
                    continue;
                }
            }
#endif
            if (blurred) {
                blurText(run.text, x + run.x, y + run.y, run.size, weight, 0, runColor, original ? 2.0 : 1.4);
            } else {
                text(run.text, x + run.x, y + run.y, run.size, weight, 0, runColor);
            }
        }
        if (timed && player.state["seekable"].toBool()) {
            const auto hitY = std::max(top, y);
            const auto label = line["text"].toString();
            hit(x, hitY, contentWidth, std::max(0.0, std::min(bottom, y + height + 20) - hitY),
                "player:lyric-line:" + QString::number(index), label.isEmpty() ? "间奏" : label);
        }
    }
    restore();
    drawRail(HudRail::Lyrics, {x + contentWidth - 2, top, 2, bottom - top},
             m_lyricsBrowseMaximum, m_lyricsScroll);
    constexpr double diameter = 44;
    constexpr double buttonStep = 54;
    const double controlX = x + width - diameter - 4;
    double controlY = bottom - 6 - controls.size() * buttonStep + (buttonStep - diameter);
    for (const auto &value : controls) {
        const auto toggle = value.toObject();
        const bool selected = toggle["selected"].toBool();
        auto color = ink();
        color[3] = selected ? 1. : .55;
        auto border = color;
        border[3] = selected ? .56 : .24;
        op({"ellipse-stroke", border, controlX, controlY, diameter, diameter, 1.4});
        const auto glyph = toggle["glyph"].toString();
        const auto size = std::min(21., 30. / textScale());
        const auto bounds = m_glyphs->bounds(glyph, size, "regular");
        text(glyph, controlX + (diameter - bounds["width"].toDouble()) / 2 - bounds["x"].toDouble(),
             controlY + (diameter - bounds["height"].toDouble()) / 2 - bounds["y"].toDouble(), size,
             "regular", 0, color);
        hit(controlX, controlY, diameter, diameter, toggle["action"].toString(), toggle["label"].toString());
        controlY += buttonStep;
    }
    if (timed || m_lyricDisplay.canSetCantonese()) {
        button(m_lyricDisplay.canSetCantonese() ? "歌词选项 ⌃" : "歌词偏移 ⌃", x, 914, 144, 32,
               "player:lyrics-offset", 13);
    }
    // Reserve the follow control's full 150-unit hit area even before browsing starts.
    sourceButton(x + 154, x + width - 158);
    if (timed && browsing && lyricIndex >= 0 && lyricIndex < lines.size()) {
        control("回到当前句", x + width - 140, 906, 130, "player:lyrics-follow", true);
    }
}

void NativeHud::container(double width, double opacity) {
    auto &music = *m_music;
    const auto item = music.current;
    const auto layout = containerLayout(width);
    const auto sideWidth = layout.sidebar - 44;
    const auto coverSize = std::min(250.0, sideWidth - 16);
    const bool albums = item["kind"] == "artist" && artistTab == "albums";
    QJsonArray songs = music.tracks;
    if (albums) {
        songs = music.directory ? music.directory->albums : QJsonArray();
    } else if (!m_collectionEdit.orderPreview.isEmpty() && sameCollection()) {
        songs = m_collectionEdit.orderPreview;
    } else if (music.directory) {
        songs = music.directory->orderedSongs();
    }
    const auto containerKey = item["key"].toString();
    if (containerKey != m_sortContainerKey) {
        m_sortContainerKey = containerKey;
        detailSort = "none";
        detailSortDescending = false;
        detailQuery.clear();
        playlistSearchActive = false;
        m_detailSearchCursor = -1;
        m_sortNotice.clear();
    }
    if (music.directory) {
        detailSort = music.directory->sortField;
        detailSortDescending = music.directory->sortDescending;
    }
    if (!m_detailArtwork) {
        m_detailArtwork = new DiscoverArtwork(m_host, this, CoverThumbnailDimension);
    }
    m_detailArtwork->show(music.provider + ":" + QString::number(music.accountGeneration()) + ":" +
                              containerKey + ":" + artistTab,
                          {});
    const bool trackCollection = MusicData::isTrackCollection(item["kind"].toString());
    const auto sortField = !music.directory && trackCollection ? detailSort : QString("none");
    const bool descending = !music.directory && trackCollection && detailSortDescending;
    const auto filter = trackCollection ? detailQuery.trimmed() : QString();
    if (songs != m_sortTracks || sortField != m_sortField || descending != m_sortDescending ||
        filter != m_trackFilter) {
        ++m_collectionRevision;
        if (!m_collectionEdit.drag.dropping) {
            m_collectionEdit.drag = {};
        }
        m_sortTracks = songs;
        m_sortField = sortField;
        m_sortDescending = descending;
        m_trackFilter = filter;
        m_trackOrder = MusicData::searchOrder(songs, filter, sortField, true);
        if (trackCollection) {
            QSet<QString> present;
            for (const auto index : m_trackOrder) {
                present.insert(PlaybackQueue::identity(songs.at(index).toObject()));
            }
            m_distinctTrackCount = int(present.size());
            if (m_collectionEdit.selecting) {
                m_collectionEdit.checked.intersect(present);
            }
        }
        if (descending) {
            std::reverse(m_trackOrder.begin(), m_trackOrder.end());
        }
    }
    const bool searching = !filter.isEmpty();
    const int resultCount = m_trackOrder.size();
    trackOffset = std::min(trackOffset, std::max(0, resultCount - layout.rowCount));
    const auto hasMoreTracks = music.directory ? music.directory->cursor < music.directory->ids.size()
                                               : music.trackCursor < music.trackIDs.size();
    const auto searchCursor = music.directory ? music.directory->cursor : music.trackCursor;
    const bool searchLoadStalled = searching && hasMoreTracks && searchCursor == m_detailSearchCursor;
    if (searching && hasMoreTracks && !searchLoadStalled && !music.directoryLoading && !music.trackLoad) {
        m_detailSearchCursor = searchCursor;
        const auto folder = music.directory;
        QTimer::singleShot(0, this, [this, folder] {
            auto &library = *m_music;
            if (library.directory != folder || library.directoryLoading || library.trackLoad ||
                !MusicData::isTrackCollection(library.current["kind"].toString()) || detailQuery.trimmed().isEmpty()) {
                return;
            }
            if (library.directory) {
                library.loadDirectoryPage();
            } else {
                library.loadTrackPage(library.tracks.size());
            }
        });
    }
    // 控制器只整理真实数据与可用动作，独立卡片组件负责内部排版与绘制。
    CollectionDetailCard::Model card;
    card.bounds = detailBounds(width);
    card.glass = frame["glassCase"].toBool();
    card.searchFill = glassInsetFill();
    card.left = layout.left;
    card.sidebar = layout.sidebar;
    card.x = layout.x;
    card.width = layout.width;
    card.rowsY = layout.rowsY;
    card.rowHeight = layout.rowHeight;
    card.rowCount = layout.rowCount;
    card.dark = dark;
    card.kind = item["kind"].toString();
    card.provider = music.providerName();
    card.title = item["title"].toString();
    card.artist = item["artist"].toString();
    card.coverKey = music.coverImage;
    if (card.coverKey.isEmpty() && item["cover"].toString().isEmpty() &&
        (trackCollection || card.kind == "folder" || card.kind == "artist")) {
        // 歌手和虚拟歌单通常没有独立封面；优先沿用已有头图，缺失时回退到首条带封面的曲目。
        const auto &sourceTracks = music.directory ? music.directory->songs : music.tracks;
        if (m_collectionCoverTracks != sourceTracks) {
            m_collectionCoverTracks = sourceTracks;
            m_collectionTrackCover.clear();
            for (const auto &track : sourceTracks) {
                m_collectionTrackCover = track.toObject()["cover"].toString();
                if (!m_collectionTrackCover.isEmpty()) {
                    break;
                }
            }
        }
        if (!m_collectionTrackCover.isEmpty()) {
            if (!m_collectionArtwork) {
                m_collectionArtwork = new DiscoverArtwork(m_host, this, 1024);
            }
            m_collectionArtwork->show(music.provider + ":" + QString::number(music.accountGeneration()),
                                      {m_collectionTrackCover});
            card.coverKey = m_collectionArtwork->image(m_collectionTrackCover);
        }
    }
    card.coverSize = coverSize;
    const auto prefix = ProviderRegistry::instance().archivePrefix(music.provider);
    if (item["virtual"].toBool()) {
        card.archiveId = music.providerName() + " / " + item["title"].toString();
    } else {
        card.archiveId =
            (prefix.isEmpty() ? music.provider.toUpper() + " ID / " : prefix) + item["id"].toString();
    }
    const auto ids = music.directory ? music.directory->ids.size() : 0;
    const auto count = music.directory ? music.directory->item["trackCount"] : item["trackCount"];
    card.totalCount = std::max({count.toInt(), int(ids), int(songs.size())});
    card.loadedCount = resultCount;
    const auto date = item["date"].toString().trimmed();
    if (!trackCollection) {
        card.facts = {{"RELEASE / 发行日期", date.isEmpty() ? QString("暂无") : date},
                      {"FORMAT / 收录", QString::number(card.totalCount) + " TRACKS / 曲目"}};
    } else {
        if (!date.isEmpty()) {
            card.artist = card.artist.isEmpty() ? date : card.artist + " · " + date;
        }
        if (card.kind == "album") {
            const auto totalDuration = item["duration"].toVariant().toLongLong();
            if (totalDuration > 0) {
                card.facts.append({QStringLiteral("DURATION / 总时长"), localTotalDuration(totalDuration)});
            }
            const auto publisher = item["publisher"].toString().trimmed();
            if (!publisher.isEmpty()) {
                card.facts.append({QStringLiteral("PUBLISHER / 发行方"), publisher});
            }
            const auto copyright = item["copyright"].toString().trimmed();
            if (!copyright.isEmpty()) {
                card.facts.append({QStringLiteral("COPYRIGHT / 版权"), copyright});
            }
        }
    }
    auto description = item["description"].toString().trimmed();
    if (music.isLocal() && card.kind == "album" &&
        item["descriptionSource"].toString() == QStringLiteral("comment") && !description.isEmpty()) {
        description.prepend(QStringLiteral("（摘自歌曲备注）\n"));
    }
    card.quote = description.isEmpty() ? "暂无简介" : description;
    if (!albums) {
        const bool playingCollection = music.directoryIsPlaybackSource();
        card.playAll = {playingCollection ? QStringLiteral("正在播放") : QStringLiteral("▶  播放全部"),
                        "music:play-loaded", false, !playingCollection && (!savedDetailActive() || !songs.isEmpty())};
    }
    if (music.archiveCanReturnToPlaybackSource()) {
        card.returnToPlayback = {"← 返回正在播放的列表", "archive:return-playing"};
    }
    if (trackCollection && music.directory && m_responsive.compact()) {
        card.search = {"搜索曲目", "mobile:playlist-search"};
        card.sort = {"排序", "mobile:playlist-sort"};
    }
    if (trackCollection && !m_responsive.compact()) {
        card.sort = {"排序方式 ▾", "music:sort-menu"};
        card.reverseSort = {"倒序排列", "music:sort:detail:toggle-reverse", detailSortDescending};
        card.search = {detailQuery.isEmpty() ? QStringLiteral("搜索曲目") : detailQuery,
                       "music:playlist-search"};
        card.searchEditing = playlistSearchActive;
        if (!detailQuery.isEmpty()) {
            card.clearSearch = {"清空曲目搜索", "music:playlist-search-clear"};
        }
    }
    if (item["kind"] == "artist") {
        card.tabs = {{"歌曲", "music:artist-tab:songs", artistTab == "songs"},
                     {"发行专辑", "music:artist-tab:albums", artistTab == "albums"}};
    }
    if (music.directory && music.directory->item["id"] == item["id"] && music.canEditPlaylist(item)) {
        if (music.canRenamePlaylist(music.directory->item)) {
            card.rename = {"重命名歌单", "music:rename-playlist"};
        }
        if (music.canMutate("/playlist/delete")) {
            card.remove = {"删除歌单", "music:delete-playlist"};
        }
    }
    const auto subscribeRoute =
        item["kind"] == "playlist" ? "/playlist/subscribe" : "/" + item["kind"].toString() + "/sub";
    if (!item["virtual"].toBool() && !item["special"].toBool() && music.canMutate(subscribeRoute)) {
        const auto subject = item["kind"] == "artist"     ? QString("歌手")
                             : item["kind"] == "playlist" ? QString("歌单")
                                                          : QString("专辑");
        QString label = "＋ 收藏" + subject;
        bool subscribed = false;
        if (!music.uid.isEmpty() && music.supportsOperation("subscriptionStatus")) {
            const auto state = music.subscriptionStates.value(item["key"].toString(), "unknown");
            if (state == "subscribed") {
                label = "✓ 已收藏" + subject;
                subscribed = true;
            } else if (state == "not-subscribed") {
                label = "＋ 收藏" + subject;
            }
        } else {
            // 网络来源的收藏状态与写入按钮共用同一判断，避免显示和实际动作相反。
            subscribed = music.isSubscribed(item);
            if (subscribed) {
                label = "✓ 已收藏" + subject;
            }
        }
        card.subscribe = {label, "music:subscribe", subscribed};
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        if (music.provider == WebMusic::Id && WebMusic::favoriteId(item).toString().isEmpty()) {
            card.subscribe = {};
        }
#endif
    }
    if (!music.isLocal() && !item["virtual"].toBool() && !item["localCollection"].toBool()) {
        card.source = {music.providerName() + " ↗", "music:source"};
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        if (music.provider == WebMusic::Id && music.sourceURL().isEmpty()) {
            card.source = {};
        }
#endif
        if (trackCollection) {
            if (music.sourceURL().isEmpty()) {
                card.source = {};
            } else {
                card.source.label = "在" + music.providerName() + "打开 ↗";
            }
        }
    }
    if (albums && music.directory && music.directory->albumsMore) {
        card.more = {music.directory->albumsLoading ? "载入中…" : "更多专辑 ↓", "music:artist-more"};
    } else if (!albums && music.directory && music.directory->artistSongsPaged &&
               music.directory->artistSongsMore) {
        card.more = {music.directoryLoading ? "载入中…" : "加载更多 ↓", "music:directory-more"};
    } else if (!searching && !albums && (!music.directory || !music.directory->artistSongsPaged)) {
        const int lane = music.archiveTrackLane();
        if (lane > 0 ? music.hasMore[lane] : songs.size() < card.totalCount) {
            const bool loading = lane > 0 ? music.sourceLoading() : music.directoryLoading;
            card.more = {loading ? "载入中…" : "加载更多 ↓", "music:directory-more"};
        }
    }
    if (resultCount == 0) {
        if (music.directoryLoading || music.detailLoading) {
            card.emptyMessage = "正在载入曲目…";
        } else if (searching && hasMoreTracks && !searchLoadStalled) {
            card.emptyMessage = "正在检索全部曲目…";
        } else if (searching && hasMoreTracks) {
            card.emptyMessage = "检索未完成，可稍后重试";
        } else if (searching) {
            card.emptyMessage = "没有匹配的歌曲";
        } else {
            card.emptyMessage = "暂无可读取曲目";
        }
    }
    card.hint = "滚轮浏览曲目 · 点击查看歌曲";
    if (searching && hasMoreTracks && !searchLoadStalled) {
        card.hint = "正在补齐全部曲目以检索…";
    } else if (searching && hasMoreTracks) {
        card.hint = "未能补齐全部曲目，当前仅检索已载入内容";
    } else if (searching) {
        card.hint = "找到 " + QString::number(resultCount) + " 首 · 回车结束搜索";
    } else if (m_sortRequest) {
        card.hint = "正在补齐曲目以排序…";
    } else if (!m_sortNotice.isEmpty()) {
        card.hint = m_sortNotice;
    }
    if (trackCollection) {
        prepareCollectionCard(card);
        if (card.selecting) {
            card.hint = card.selectionHint;
        }
    }
    const int directoryIndex = music.directory ? music.directory->index : -1;
    const auto lastSelectedTrack = music.directory ? music.directory->lastSelectedTrack : QString();
    const auto playingIdentity =
        music.player.current.isEmpty() ? QString() : PlaybackQueue::identity(music.player.current);
    const auto rowAt = [this, songs, order = m_trackOrder, albums, directoryIndex, lastSelectedTrack,
                        playingIdentity, selecting = card.selecting, canMove = card.canMove,
                        checked = m_collectionEdit.checked, revision = m_collectionRevision](int index) {
        const int rawIndex = order.at(index);
        const auto song = songs.at(rawIndex).toObject();
        CollectionDetailCard::Row entry;
        entry.number = MusicData::pad(index + 1);
        entry.title = song["title"].toString();
        entry.artist = song["artist"].toString();
        entry.stamp = MusicData::time(song);
        // 只把行内封面解析为缩略图；详情主封面仍直接交给 Host 按原图尺寸加载。
        const auto imageKey = song["cover"].toString();
        entry.image = m_detailArtwork ? m_detailArtwork->image(imageKey) : imageKey;
        if (albums) {
            entry.stamp = song["date"].toString("专辑");
            if (entry.stamp.isEmpty()) {
                entry.stamp = "专辑";
            }
        }
        const auto trackIdentity = PlaybackQueue::identity(song);
        entry.current = (albums && directoryIndex == rawIndex) ||
                        (!playingIdentity.isEmpty() && trackIdentity == playingIdentity);
        if (!albums && !lastSelectedTrack.isEmpty() && trackIdentity == lastSelectedTrack && !entry.current) {
            entry.titleNote = QStringLiteral("（上次选择）");
        }
        entry.action = (albums ? "music:artist-album:" : "music:track:") + QString::number(rawIndex);
        entry.label = entry.title + entry.titleNote;
        if (selecting) {
            const auto suffix = QString::number(revision) + ":" + QString::number(index);
            entry.checked = checked.contains(trackIdentity);
            entry.action = "playlist:check:" + suffix;
            entry.label = (entry.checked ? "取消选择 " : "选择 ") + entry.title + " " + entry.artist;
            if (canMove) {
                entry.grip = "playlist:grip:" + suffix;
            }
        }
        return entry;
    };
    const int cardReach = std::max(0, resultCount - layout.rowCount);
    const double cardShift =
        m_responsive.compact() ? 0. : m_cardRowScroll.sync(trackOffset, layout.rowHeight, cardReach);
    card.rowShift = cardShift;
    card.firstRow = trackOffset;
    if (m_responsive.compact() || card.reorder.active()) {
        card.rowAt = rowAt;
    }
    if (!m_responsive.compact()) {
        const int visibleCount = layout.rowCount + (cardShift > 1e-6 ? 1 : 0);
        for (int row = 0; row < visibleCount && trackOffset + row < resultCount; ++row) {
            card.rows.append(rowAt(trackOffset + row));
        }
    }
    const QRectF cardRowsClip(card.x - 8, card.rowsY, card.width - 6,
                              card.rowCount * card.rowHeight - 2);
    CollectionDetailCard::Canvas canvas{
        [this](double x, double y, double width, double height, QJsonArray color) {
            fill(x, y, width, height, color);
        },
        [this](QString value, double x, double y, double size, QString weight, double tracking,
               QJsonArray color) { text(value, x, y, size, weight, tracking, color); },
        [this](QString value, double size, double width, QString weight) {
            return fit(value, size, width, weight);
        },
        [this](QString value, double width, double size, QString weight) {
            return m_glyphs->wrap(value, width, size, weight);
        },
        [this](QString value, double size, QString weight) { return m_glyphs->width(value, size, weight); },
        [this, cardRowsClip](double x, double y, double width, double height, QString action,
                             QString label) {
            if (action.startsWith(QStringLiteral("playlist:check:")) ||
                action.startsWith(QStringLiteral("playlist:grip:")) ||
                action.startsWith(QStringLiteral("music:track:")) ||
                action.startsWith(QStringLiteral("music:artist-album:"))) {
                const auto visible = QRectF(x, y, width, height).intersected(cardRowsClip);
                if (visible.isEmpty()) {
                    return;
                }
                hit(visible.x(), visible.y(), visible.width(), visible.height(), action, label);
                return;
            }
            hit(x, y, width, height, action, label);
        },
        [this, &card, trackCollection](QString key, double x, double y, double width, double height) {
            if (trackCollection && key.isEmpty()) {
                CollectionDetailCard::appendRecordCover(commands, {x, y, width, height}, card.glass);
                return;
            }
            artworkImage(key, {x, y, width, height});
        },
        [this](QRectF rect, QJsonArray color, HudUi::Shape shape) { fillSurface(rect, color, shape); },
        [this] { save(); },
        [this](double x, double y, double width, double height) { clip(x, y, width, height); },
        [this] { restore(); },
        &commands};
    if (m_responsive.compact()) {
        m_responsive.setCollection(card);
        return;
    }
    const bool useGlass = !card.bounds.isEmpty() && modal.isEmpty();
    const bool appleGlass = useGlass && m_glassBackend == GlassBackend::Apple;
    if (appleGlass && trackCollection) {
        canvas.glassButton = [this, opacity](QRectF rect, QString title, double size, QString weight,
                                             QJsonArray color) {
            QJsonArray background;
            background.swap(commands);
            controlLabel(rect, title, size, weight, color);
            HudGlassSurface surface{rect, rect.height() / 2., std::move(commands)};
            surface.opacity = opacity * m_landscapePage.opacity;
            surface.collectionControl = true;
            glassSurfaces.append(std::move(surface));
            commands.swap(background);
        };
    }
    save();
    alpha(opacity);
    if (!card.selecting) {
        const QString backLabel = escapeExitsFullscreen ? "← 返回曲目资料库" : "← 返回曲目资料库   ESC";
        if (canvas.glassButton) {
            hit(layout.left + 19, 211, sideWidth, 54, "music:directory", backLabel);
            canvas.glassButton({layout.left + 19, 216, sideWidth, 44}, backLabel, 17, "demibold", ink());
        } else {
            button(backLabel, layout.left + 19, 211, sideWidth, 54, "music:directory", 20, "demibold");
        }
    }
    if (!trackCollection && !card.returnToPlayback.action.isEmpty()) {
        button(card.returnToPlayback.label, layout.x, 211, 252, 54, card.returnToPlayback.action, 16);
    }
    const bool frosted = useGlass && m_glassBackend == GlassBackend::Frosted;
    card.drawBackground = !appleGlass && !frosted;
    QJsonArray underlay;
    if (appleGlass) {
        restore();
        underlay.swap(commands);
        save();
        alpha(opacity);
    } else if (frosted) {
        paintFrostedPage(card.bounds);
    }
    CollectionDetailCard::paint(card, canvas);
    drawRail(HudRail::Card, {card.bounds.right() - 8, card.rowsY, 2, cardRowsClip.height()},
             cardReach * layout.rowHeight, m_cardRowScroll.position, layout.rowHeight);
    restore();
    if (appleGlass) {
        movePageToGlass(card.bounds, std::move(underlay));
    }
}

void NativeHud::viewer(double width) {
    const auto item = m_music->current;
    if (item.isEmpty()) {
        return;
    }
    button("← 返回音乐   ESC", 59, 69, 300, 54, "viewer:close", 20, "demibold");
    text(RHINE_HUD_BRAND " / MUSIC DATABASE / COVER", width / 2 - 145, 70, 11, "regular", 1.5);
    limited(item["title"].toString() + " / 封面", width / 2 - 145, 95, 28, width / 2 - 250, "demibold");
    text("360°", width - 185, 72, 55, "light");
    const bool frosted = frame["viewerState"].toObject()["surface"] == "frosted";
    cornerChoice(width - 287, 189, "清晰", "viewer:clear", !frosted);
    cornerChoice(width - 167, 189, "磨砂", "viewer:frosted", frosted);
    const double keyX = 78. + m_glyphs->width("拖动旋转", 15., "demibold");
    const double rowHeight = 32. * textScale();
    shortcutGuideRow(960. - 2 * rowHeight, keyX, "拖动旋转", {});
    shortcutGuideRow(960. - rowHeight, keyX, "平移", {"↑", "↓", "←", "→"});
    shortcutGuideRow(960., keyX, "缩放", {"滚轮"});
    button("原始视角", width / 2 - 165, 914, 154, 46, "viewer:reset", 15);
    button("封面正面", width / 2 + 18, 914, 154, 46, "music:cover-front", 15);
    button("复位视角 ↗", width - 194, 914, 135, 46, "viewer:reset", 14);
}
