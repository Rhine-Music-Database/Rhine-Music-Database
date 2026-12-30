#include "AppBrand.h"
#include "PlatformFeatures.h"
#include "PluginPackage.h"
#include "ResponsiveHudLayout.h"
#include "GlassPlayerBar.h"
#include "MusicData.h"
#include "MusicGrouping.h"
#include "ProviderRegistry.h"
#include <algorithm>
#include <cmath>
#include <QHash>
#include <QJsonDocument>
#include <QUrl>

namespace {
void cover(ResponsiveHudCanvas &c, QString key, QRectF rect) {
    if (c.glass()) {
        c.fillSurface(rect, c.raised, HudUi::Shape::Artwork);
        c.roundedImage(key, rect, HudUi::Glass.corners.artwork);
        return;
    }
    c.fill(rect, c.raised);
    c.image(key, rect);
    c.border(rect, c.line);
}
/** 档案索引页签共用细分隔线与琥珀色选中标记，命中高度独立于字形。 */
void indexTab(ResponsiveHudCanvas &c, QRectF rect, const QString &label, const QString &action,
              bool selected) {
    if (c.glass()) {
        c.chip(rect, label, action, selected);
        return;
    }
    c.text(label, rect.x() + 7, rect.y() + 12, 11, rect.width() - 14, selected ? "demibold" : "regular",
           selected ? c.ink : c.muted);
    c.fill({rect.x(), rect.bottom() - 5, rect.width() - 7, .6}, c.line);
    c.hit(rect, action, label);
}
/** 将内容分组标成研究档案模块，编号承担导航层级，不额外占用正文高度。 */
void terminalSection(ResponsiveHudCanvas &c, double y, const QString &number, const QString &title,
                     const QString &caption) {
    if (c.glass()) {
        c.section(y, title);
        return;
    }
    c.fill({20, y, 23, 18}, c.ink);
    c.centered(number, 31.5, y + 9, 8, "regular", c.paper);
    c.text(title, 51, y + 2, 13, 180, "demibold");
    c.rightText(caption, 373, y + 5, 7, "regular", c.muted);
}
QString collectionPlayRoute(const QJsonObject &item) {
    const auto json = QJsonDocument(item).toJson(QJsonDocument::Compact);
    return "mobile:play-collection:" + QString::fromUtf8(QUrl::toPercentEncoding(QString::fromUtf8(json)));
}
double groupingStrip(ResponsiveHudCanvas &c, const QJsonObject &s, double y) {
    if (!s["showGrouping"].toBool()) {
        return y;
    }
    const auto modes = MusicGrouping::modes(s["localMusic"].toBool());
    const auto selected = s["groupBy"].toString();
    double x = 20.;
    double row = y;
    const auto place = [&](const QString &label, const QString &action, bool active) {
        const double width = std::min(353., c.measure(label, c.glass() ? 13 : 11, c.glass() ? "demibold" : "regular") + 18.);
        if (x > 20. && x + width > 373.) {
            x = 20.;
            row += 44.;
        }
        c.chip({x, row, width, 36.}, label, action, active);
        x += width + 6.;
    };
    for (int index = 0; index < modes.size(); ++index) {
        place(modes.at(index).compactLabel, "music:group:" + QString::number(index),
              selected == modes.at(index).key);
    }
    if (!s["activeGroup"].toString().isEmpty()) {
        place(QStringLiteral("← 全部分组"), QStringLiteral("music:group-back"), false);
    }
    return row + 44.;
}
}
/** 主界面列表顶部；上方留给页头与真实场景，下方到迷你栏。 */
double ResponsiveHudLayout::archiveListTop(bool appleGlass) const {
    // 宽而矮的竖屏不能再把列表压到半屏以下，否则四行会越过遮罩并挤掉底部导航命中区。
    const double footerHeight = appleGlass ? glassFooterHeight() + 14. : BottomGestureInset + 110.;
    return std::max(196., m_height - footerHeight - ArchiveRowHeight * 4);
}
/** 竖屏主界面：tab 列表取代资料卡与上下切换，收藏集导航移到页头右侧。 */
double ResponsiveHudLayout::archive(ResponsiveHudCanvas &c, const QJsonObject &s) {
    const auto rows = s["archiveRows"].toArray();
    const auto playlistMessage = s["archivePlaylistMessage"].toString();
    const bool playlistRetry = s["archivePlaylistRetry"].toBool();
    const auto rawIndices = s["archiveRawIndices"].toArray();
    m_archiveSourceIndices.clear();
    for (const auto &value : rawIndices) {
        m_archiveSourceIndices.append(value.toInt());
    }
    const bool appleGlass = c.appleGlass();
    const bool overview = s["archiveOverviewActive"].toBool();
    double listTop = archiveListTop(appleGlass);
    const double footerTop = m_height - BottomGestureInset - 110.;
    const bool playlistDirectory = s["archivePlaylist"].toBool();
    const bool albumDirectory = s["archiveKind"] == "album";
    const bool hasCollectionTools = playlistDirectory || albumDirectory;
    const bool canSwitch = s["archiveColumnsActive"].toBool();
    const bool playingSource = s["archiveIsPlaybackSource"].toBool();
    const bool canReturnToPlaying = s["archiveCanReturnToPlaybackSource"].toBool();
    const bool canPlayArchive = s["canPlayArchive"].toBool();
    const bool showToolbar = !overview && (hasCollectionTools || (canSwitch && (canPlayArchive || canReturnToPlaying)));
    // 底栏独占自己的高度。带工具栏的短画布保留工具栏位置，只显示当前槽；其余短画布上移列表起点以容纳两个槽位。
    const bool singleArchiveRow = !c.glass() && showToolbar && listTop + ArchiveRowHeight * 2. > footerTop;
    if (!c.glass() && !singleArchiveRow) {
        listTop = std::min(listTop, footerTop - ArchiveRowHeight * 2.);
    }
    m_archiveListY = listTop * c.unit;
    const int index = s["archiveIndex"].toInt(0);
    const int total = s["archiveTotal"].toInt(int(rows.size()));
    const int selected = rows.isEmpty() ? -1 : std::clamp(index, 0, int(rows.size()) - 1);
    // 底部控制层悬浮时，遮罩贯通至窗口底边并略降浓度，既消除胶囊上方的断层接缝，又保留 3D 光影透射。
    double maskOffset = 32.;
    double fadeHeight = 88.;
    if (showToolbar || (overview && c.glass())) {
        maskOffset = appleGlass ? 104. : 112.;
        fadeHeight = appleGlass ? 112. : 118.;
    }
    constexpr double titleY = 76.;
    // 非玻璃矮画布下四行列表会压到播放条上，改为只保留两行槽位（选中槽仍是第二行）；玻璃保留四行。
    const bool shortArchive = !c.glass() && listTop + ArchiveRowHeight * 4. > footerTop;
    const int archiveSlots = singleArchiveRow ? 1 : (shortArchive ? 2 : 4);
    const double listBottom = listTop + ArchiveRowHeight * archiveSlots;
    const double maskStart = listTop - maskOffset;
    double maskEnd = appleGlass ? m_height : footerTop;
    if (shortArchive) {
        maskEnd = std::min(maskEnd, listBottom);
    }
    if (maskEnd > maskStart) {
        auto paper = c.paper;
        paper[3] = c.glass() ? .93 : .88;
        c.commands.append(
            QJsonArray{"vertical-mask", paper, 0, maskStart, m_pageWidth, maskEnd - maskStart, fadeHeight});
    }
    // 返回时选择状态会先复位。3D 刻度在俯瞰进度降到 .06 后才完全透明，
    // 保持遮罩直到这一刻，再用相机剩余的收束过程淡出。
    const double progress = s["archiveOverviewProgress"].toDouble();
    if (overview || progress > 0.) {
        constexpr double topFade = 38.;
        constexpr double topEnd = titleY + 64.;
        auto paper = c.paper;
        paper[3] = overview ? 1. : std::min(1., progress / .06);
        c.commands.append(QJsonArray{"vertical-mask", paper, 0, 0, m_pageWidth, topEnd, -topFade});
    }
#ifndef Q_OS_IOS
    if (c.glass()) {
        c.text(RHINE_HUD_BRAND, 23, 39, 11, 115, "demibold", c.muted);
    } else {
        c.text(RHINE_HUD_BRAND, 23, 22, 17, 235, "bold");
        c.text("MUSIC ARCHIVE / 音乐资料库", 23, 43, 7, 270, "regular", c.muted);
        c.rightText("AUDIO TERMINAL / " RHINE_TERMINAL_CODE, 370, 29, 7, "regular", c.muted);
        c.fill({23, 58, 347, .6}, c.line);
    }
#endif
    const double headerTouch = std::min(m_settingsTouchSize, 56.);
    const auto drawTitle = [&](double width) {
        const auto title = overview ? QStringLiteral("选择专辑") : s["archiveName"].toString("音乐档案");
        const auto bounds = c.rootTitle(title, width);
        if (!overview && hasCollectionTools && s["archiveCanOpenInfo"].toBool()) {
            c.hit({20., 84. - headerTouch / 2., width, headerTouch}, "music:directory-info",
                  albumDirectory ? "查看专辑详情" : "查看歌单详情");
        }
        return bounds;
    };
    if (overview || canSwitch || canReturnToPlaying) {
        const bool showReturn = !overview && canReturnToPlaying;
        const auto titleBounds = drawTitle(showReturn && canSwitch ? 233. : 276.);
        const auto headerButton = [&](double x, const QString &label, const QString &action) {
            const bool alignTitle = !titleBounds.isEmpty();
            const double center = 84.;
            const double height = alignTitle ? titleBounds.height() : 24.;
            if (c.glass()) {
                const QRectF pill{x - 5., center - 19., 56., 38.};
                if (appleGlass) {
                    c.beginGlassSurface(pill, pill.height() / 2.);
                } else {
                    c.fillSurface(pill, {1., 1., 1., .12}, HudUi::Shape::Capsule);
                }
                c.centered(label, pill.center().x(), center, 14., "demibold", c.ink);
                if (appleGlass) {
                    c.endGlassSurface();
                }
            } else {
                c.fill({x, center - height / 2, 46, height}, c.ink);
                c.centered(label, x + 23, center, 10, "demibold", c.paper);
            }
            const QRectF target(x - 7., center - headerTouch / 2., 60., headerTouch);
            c.hit(target, action, label);
            c.field("archiveHeaderButton", target);
        };
        if (showReturn) {
            headerButton(canSwitch ? 264 : 324, "返回", "archive:return-playing");
        }
        if (overview || canSwitch) {
            headerButton(324, overview ? "返回" : "切换",
                         overview ? "archive:overview:cancel" : "archive:overview:open");
        }
        if (!overview && playlistDirectory && !rows.isEmpty() && !playlistMessage.isEmpty()) {
            if (playlistRetry) {
                c.button({294, titleY + 26, 76, 44}, QStringLiteral("重试"), "archive:retry-playlist", true);
            } else {
                c.rightText(playlistMessage, 370, titleY + 36, 10, "regular", c.muted);
            }
        }
    } else {
        const bool showPlaylistStateInHeader = !rows.isEmpty() && !playlistMessage.isEmpty();
        const auto countBadge = showPlaylistStateInHeader ? QStringLiteral("加载中") : QString::number(total);
        const double countBadgeWidth =
            showPlaylistStateInHeader && playlistRetry
                ? 76.
                : (playlistDirectory ? std::clamp(c.measure(countBadge, 10, "demibold") + 18., 34., 62.) : 0.);
        const double countBadgeX = 370. - countBadgeWidth;
        drawTitle(playlistDirectory ? countBadgeX - 35. : 244.);
        if (showPlaylistStateInHeader && playlistRetry) {
            c.button({countBadgeX, titleY - 10, countBadgeWidth, 40}, QStringLiteral("重试"), "archive:retry-playlist",
                     true);
        } else if (playlistDirectory) {
            c.fillSurface({countBadgeX, titleY - 2, countBadgeWidth, 24}, c.ink);
            c.centered(countBadge, countBadgeX + countBadgeWidth / 2., titleY + 10, 10, "demibold", c.paper);
        }
    }
    if (!overview && !showToolbar && !playingSource && canPlayArchive) {
        constexpr double playY = 98.;
        c.icon("play", 288, playY, 15);
        c.text("播放全部", 309, playY + 1, 11, 65);
        c.hit({280, playY - 12, 94, 44}, "mobile:play-archive", "播放全部");
    }
    if (showToolbar) {
        const double actionHeight = appleGlass ? 48. : 54.;
        constexpr double actionGap = 6.;
        const double actionTop = listTop - (appleGlass ? 60. : 68.);
        constexpr double playWidth = 161.;
        constexpr double actionX = 20. + playWidth + actionGap;
        const bool playEnabled = !playingSource && s["archivePlayEnabled"].toBool();
        const QRectF playBounds{20, actionTop, playWidth, actionHeight};
        if (appleGlass) {
            c.beginGlassSurface(playBounds, actionHeight / 2.);
        }
        c.actionButton(playBounds, "play", "播放全部", s["archivePlayAction"].toString(),
                       playEnabled, false, playEnabled);
        if (appleGlass) {
            c.endGlassSurface();
        }
        const auto sortField = s["archiveSort"].toString();
        QString sortLabel = QStringLiteral("默认");
        if (sortField == "manual") {
            sortLabel = "本机";
        } else if (sortField == "reverse") {
            sortLabel = QStringLiteral("倒序");
        } else if (sortField == "title") {
            sortLabel = QStringLiteral("歌名");
        } else if (sortField == "artist") {
            sortLabel = QStringLiteral("歌手");
        } else if (sortField == "album") {
            sortLabel = QStringLiteral("专辑");
        }
        if (sortField != "none" && sortField != "reverse" && s["archiveSortDescending"].toBool()) {
            sortLabel += QStringLiteral("↓");
        }
        const double sideWidth = (373. - actionX - actionGap) / 2.;
        const QRectF searchBounds(actionX, actionTop, sideWidth, actionHeight);
        const auto sortBounds = searchBounds.translated(sideWidth + actionGap, 0);
        // 搜索与排序共享一块悬浮材质。命中仍由同一组工具栏坐标生成。
        const bool glassTools = appleGlass && hasCollectionTools;
        if (glassTools) {
            c.beginGlassSurface(searchBounds.united(sortBounds), actionHeight / 2);
            auto separator = c.ink;
            separator[3] = .20;
            c.fill({searchBounds.right() + actionGap / 2, actionTop + 14, 1, actionHeight - 28}, separator);
        }
        c.actionButton(searchBounds, "search", "搜索", "mobile:playlist-search", false, false, hasCollectionTools);
        c.actionButton(sortBounds, "sort", sortLabel, "mobile:playlist-sort", false, sortField != "none",
                       hasCollectionTools);
        if (glassTools) {
            c.endGlassSurface();
        }
    } else if (!overview) {
        const double trackLabelY = listTop - 18.;
        c.text(c.glass() ? "上下滑动浏览" : "上下滑动浏览 / TRACK INDEX", 23, trackLabelY, 8, 270, "regular",
               c.muted);
        c.rightText(trackCounter(index, total), 370, trackLabelY, 9, "regular", c.muted);
    }
    if (!c.glass()) {
        c.fill({23, listTop - 4, 347, .7}, c.ink);
    }
    // 槽位之外不绘制或接收列表输入；背景继续展示真实资料库。
    c.contentBottom = listBottom;
    // 选曲和吸附使用同一条连续轴，列表的可见窗口在首尾单独限位。
    const double maximum = std::max(0., (rows.size() - 1) * ArchiveRowHeight);
    const QString key = s["archiveKey"].toString(s["archiveName"].toString() + ":" +
                                                 QString::number(s["archiveColumnIndex"].toInt()));
    if (key != m_archiveKey) {
        stopFlick();
        m_archiveKey = key;
        m_archiveSelection = -1;
        m_archiveScrollTravel = 0.;
        m_archiveCurve.reset();
        m_archiveDragging = false;
        m_archiveReleaseRequested = false;
        m_archiveOffset = std::clamp(selected * ArchiveRowHeight, 0., maximum);
        m_archiveSelected = selected;
    } else if (m_archiveSelection < 0 && selected != m_archiveSelected) {
        stopFlick();
        // 外部选曲（播放队列、收藏集异步更新）时让该行回到选中槽。
        m_archiveOffset = std::clamp(selected * ArchiveRowHeight, 0., maximum);
        m_archiveCurve.reset();
        m_archiveDragging = false;
        m_archiveReleaseRequested = false;
        m_archiveSelected = selected;
    }
    m_archiveCount = int(rows.size());
    const double targetOffset = std::round(m_archiveOffset / ArchiveRowHeight) * ArchiveRowHeight;
    if (!m_archiveDragging && !m_archiveCurve && !m_scrollFlick &&
        (m_archiveReleaseRequested || m_time - m_archiveLastScroll > .12) &&
        std::abs(m_archiveOffset - targetOffset) > .01) {
        m_archiveCurve.emplace(m_archiveOffset, targetOffset, 0, m_time, .24);
    }
    m_archiveReleaseRequested = false;
    if (m_archiveCurve) {
        m_archiveOffset = std::clamp(m_archiveCurve->sample(m_time)[0], 0., maximum);
        const int curveSelected =
            rows.isEmpty() ? -1 : std::clamp(int(std::lround(m_archiveOffset / ArchiveRowHeight)), 0, int(rows.size()) - 1);
        if (curveSelected != m_archiveSelected) {
            m_archiveSelected = curveSelected;
            m_archiveSelection = curveSelected;
        }
        if (m_time >= m_archiveCurve->start + m_archiveCurve->duration) {
            // 落点以曲线终值为准，支持灵动岛返回顶部等显式滚动终点。
            const double endValue = m_archiveCurve->sample(m_archiveCurve->start + m_archiveCurve->duration)[0];
            const double curveTarget =
                std::clamp(std::round(endValue / ArchiveRowHeight) * ArchiveRowHeight, 0., maximum);
            m_archiveOffset = curveTarget;
            m_archiveCurve.reset();
            const int finalSelected =
                rows.isEmpty() ? -1 : std::clamp(int(std::lround(curveTarget / ArchiveRowHeight)), 0, int(rows.size()) - 1);
            if (finalSelected != m_archiveSelected) {
                m_archiveSelected = finalSelected;
                m_archiveSelection = finalSelected;
            }
        }
    }
    const double offsetRows = m_archiveOffset / ArchiveRowHeight;
    const int slot = rows.isEmpty() ? -1 : std::clamp(int(std::lround(offsetRows)), 0, int(rows.size()) - 1);
    const double firstRow = c.glass() ? std::clamp(offsetRows - 1., 0., std::max(0., rows.size() - 4.))
                                      : singleArchiveRow ? offsetRows : offsetRows - 1.;
    const double rowsTop = listTop - firstRow * ArchiveRowHeight;
    const auto artwork = s["archiveArtwork"].toObject();
    const auto scope = s["swipeScope"].toString();
    const bool canRemove = playlistDirectory && s["canRemoveArchiveTrack"].toBool();
    const bool busy = s["archiveWriteBusy"].toBool();
    const double swipeWidth = canRemove ? 110. : 60.;
    const auto swipeToken = [&](int row, const QJsonObject &item) -> QString {
        if (overview || scope.isEmpty() || item["kind"] != "song" ||
            item["id"].toString().isEmpty()) {
            return {};
        }
        return QString::number(row) + ":" + scope + item["id"].toString();
    };
    const auto pendingId = s["pendingUnfavorite"].toString();
    const auto swipeDistance = [&](const QString &token, const QJsonObject &item) {
        if (!token.isEmpty() && !pendingId.isEmpty() && item["id"] == pendingId) return 60.;
        return !token.isEmpty() && token == s["swipeToken"].toString() ? s["swipeDistance"].toDouble() : 0.;
    };
    c.beginContent(listTop);
    if (!rows.isEmpty()) {
        if (!c.glass()) {
            const double slotY = listTop + (singleArchiveRow ? 0. : ArchiveRowHeight);
            auto highlight = c.amber;
            highlight[3] = .14;
            const double offset = swipeDistance(swipeToken(slot, rows.at(slot).toObject()), rows.at(slot).toObject());
            c.selection({20 - offset, slotY + 2, 353, ArchiveRowHeight - 4}, highlight, c.amber);
            if (rows.at(slot).toObject()["kind"] != "playlist") {
                c.icon("right", 350 - offset, slotY + (ArchiveRowHeight - 16) / 2, 16, c.ink);
            }
        }
    } else if (overview) {
        c.text(QStringLiteral("暂无专辑或歌单"), 23, listTop + 18, 13, 347, "demibold", c.muted);
    } else if (!playlistMessage.isEmpty()) {
        if (singleArchiveRow && playlistRetry) {
            c.text(playlistMessage, 23, listTop + 18, 13, 217, "demibold", c.muted);
            c.button({250, listTop + 2, 120, 44}, QStringLiteral("重试"), "archive:retry-playlist", true);
        } else {
            c.text(playlistMessage, 23, listTop + 18, 13, 347, "demibold", c.muted);
            if (playlistRetry) {
                c.button({23, listTop + 48, 120, 42}, QStringLiteral("重试"), "archive:retry-playlist", true);
            }
        }
    }
    const auto [first, last] =
        c.visibleRows(rowsTop, ArchiveRowHeight, int(rows.size()));
    for (int row = first; row < last; ++row) {
        const double y = rowsTop + row * ArchiveRowHeight;
        if (y + ArchiveRowHeight <= listTop || y >= c.contentBottom) {
            continue;
        }
        const bool current = row == slot;
        const auto item = rows[row].toObject();
        const bool playlist = !overview && item["kind"] == "playlist";
        const auto title = item["title"].toString();
        const auto artist = item["artist"].toString().trimmed();
        const auto token = swipeToken(row, item);
        const double reveal = swipeDistance(token, item);
        const bool pending = !token.isEmpty() && !pendingId.isEmpty() && item["id"] == pendingId;
        if (reveal > 0.) {
            c.save();
            c.translate(-reveal, 0.);
        }
        if (c.glass()) {
            const auto image = artwork.value(item["cover"].toString()).toString();
            const QRectF art{20., y + 6., 36., 36.};
            if (image.isEmpty()) {
                c.centered(QString::number(row + 1), art.center().x(), art.center().y(), 13.,
                           "regular", current ? c.amber : c.muted);
            } else {
                c.roundedImage(image, art, 6., true);
            }
            const double left = art.right() + 11.;
            const auto duration = item["duration"].toDouble() > 0. ? MusicData::time(item) : QString();
            const double trailing = playlist ? 302. : 373. - std::max(44., c.measure(duration, 12.));
            const double width = trailing - left - 10.;
            c.text(title, left, y + (artist.isEmpty() ? 13. : 4.), 16., width,
                   current ? "demibold" : "regular", current ? c.amber : c.ink);
            c.text(artist, left, y + 25., 12., width, "regular", c.muted);
            if (!playlist) {
                if (current) {
                    c.icon("chevron-right", 357., y + 15., 18., c.amber);
                } else if (!duration.isEmpty()) {
                    c.rightText(duration, 373., y + 16., 12., "regular", c.muted);
                }
            }
            if (row + 1 < rows.size()) {
                auto separator = c.ink;
                separator[3] = .14;
                c.fill({left, y + ArchiveRowHeight - .5, 373. - left, .5}, separator);
            }
        } else {
            auto color = current ? c.ink : c.muted;
            if (!current) {
                color[3] = std::clamp(.85 - std::abs(row - offsetRows) * .13, .2, .85);
            }
            c.text(MusicData::pad(row + 1), 27, y + 19, 8, 23, "regular", c.muted);
            c.text(title, 56, y + 14, current ? 18 : 14, playlist ? 224 : 290,
                   current ? "demibold" : "regular", color);
        }
        if (reveal > 0.) {
            c.restore();
        }
        const double hitTop = std::max(y, listTop);
        const double hitBottom = std::min(y + ArchiveRowHeight, c.contentBottom);
        if (hitBottom - hitTop > 4) {
            QString action = current ? QStringLiteral("open") : "mobile:archive:" + QString::number(row);
            if (overview) {
                action = "archive:overview:choose:" + QString::number(item["position"].toInt());
            }
            auto label = c.glass() && !artist.isEmpty() ? title + "，" + artist : title;
            if (overview && current) {
                label += QStringLiteral("，已选中");
            }
            QJsonObject details;
            if (pending) {
                label += QStringLiteral("，正在取消喜爱");
            } else if (!token.isEmpty()) {
                details["swipeToken"] = token;
                details["swipeWidth"] = swipeWidth;
            }
            c.hit({0, hitTop, 393 - reveal, hitBottom - hitTop}, action, label, details);
            if (pending) {
                // 手势松开后 QML 会清空左滑状态，加载指示器只跟随发起操作的歌曲。
                c.save();
                c.clip({333., hitTop, 60., hitBottom - hitTop});
                c.roundedFill({342., y + 3., 42., 42.}, 21., {1., .231, .188, 1.});
                const int step = m_reduced ? 0 : int(std::fmod(m_time, .8) * 10.);
                for (int i = 0; i < 8; ++i) {
                    const double angle = i * .7853981633974483;
                    const double opacity = m_reduced ? 1. : 1. - .105 * ((step - i + 8) % 8);
                    c.commands.append(QJsonArray{"ellipse", QJsonArray{1., 1., 1., opacity},
                        361.3 + 8. * std::cos(angle), y + 22.3 + 8. * std::sin(angle), 3.4, 3.4});
                }
                c.restore();
            } else if (reveal > 0.) {
                // 电话列表的圆钮中心距为直径的 1.2 倍，按本页 48 高的行缩放。
                const double edge = 393. - reveal;
                const double scale = std::min(1.06, reveal / swipeWidth);
                const double extra = std::max(0., reveal - swipeWidth);
                const double center = 363. - extra * .5;
                c.save();
                c.clip({edge, hitTop, reveal, hitBottom - hitTop});
                c.alpha(std::min(1., scale));
                const auto button = [&](double x, const QString &icon, const QString &symbol,
                                        const QJsonArray &color) {
                    const double radius = 21. * scale;
                    c.roundedFill({x - radius, y + 24. - radius, 2. * radius, 2. * radius}, radius, color);
                    if (appleGlass) {
                        c.symbol(symbol, x, y + 24., 17. * scale, "medium", {1, 1, 1, 1});
                    } else {
                        c.icon(icon, x - 11. * scale, y + 24. - 11. * scale, 22. * scale, {1, 1, 1, 1});
                    }
                };
                button(canRemove ? center - 50. : center, "queue", "forward.end.fill", {0., .478, 1., 1.});
                if (canRemove) {
                    button(center, "trash", "trash.fill", busy ? QJsonArray{.55, .55, .57, 1.}
                                                               : QJsonArray{1., .231, .188, 1.});
                }
                c.restore();
                if (reveal >= swipeWidth - 10.) {
                    const double split = canRemove ? center - 25. : 393.;
                    c.hit({edge, hitTop, split - edge, hitBottom - hitTop},
                          "mobile:swipe-next:" + token, "下一首播放", details);
                    if (canRemove) {
                        c.hit({split, hitTop, 393. - split, hitBottom - hitTop},
                              (busy ? "mobile:swipe-busy:" : "mobile:swipe-remove:") + token,
                              busy ? "正在同步" : "删除", details);
                    }
                }
            }
            if (playlist && hitBottom - hitTop >= 32) {
                c.text("▶ 全部", 309, y + 18, 10, 64, "regular", c.ink);
                c.hit({302, hitTop, 71, hitBottom - hitTop}, collectionPlayRoute(item), "播放全部");
            }
        }
    }
    c.endContent();
    return c.contentBottom;
}

namespace {
// HUD 在不同后端使用的字体不一定支持等宽数字。逐位放到固定列，切歌时图标和分隔符保持稳定。
void queuePosition(ResponsiveHudCanvas &c, QRectF bounds, const QString &position, const QString &total,
                   QJsonArray ink) {
    constexpr double icon = 17., gap = 7., slash = 14.;
    const double center = bounds.center().y();
    const double advance =
        std::min(8.4, (bounds.width() - 16. - icon - gap - slash) / (position.size() + total.size()));
    const double size = std::min(13.5, advance * 1.7);
    const double width = icon + gap + slash + advance * (position.size() + total.size());
    double x = bounds.center().x() - width * .5;
    if (c.appleGlass()) {
        c.symbol("list.bullet", x + icon * .5, center, 14., "semibold", ink);
    } else {
        c.icon("queue", x, center - icon * .5, icon, ink);
    }
    x += icon + gap;
    auto digits = [&](const QString &number) {
        for (const auto digit : number) {
            c.centered(QString(digit), x + advance * .5, center, size, "demibold", ink);
            x += advance;
        }
    };
    digits(position);
    ink[3] = .48;
    c.centered("/", x + slash * .5, center, size, "regular", ink);
    x += slash;
    ink[3] = .6;
    digits(total);
}
} // namespace

/** 测量歌曲页的标题与底部固定区域，剩余空间交给 3D 展示区。 */
ResponsiveHudLayout::SongLayout ResponsiveHudLayout::songLayout(Glyphs &glyphs) const {
    SongLayout layout;
    if (!m_song) {
        return layout;
    }
    const int titleLines = std::clamp(int(glyphs.wrap(m_song->title, 294, 30, "demibold").size()), 1, 2);
    // 两行标题预留固定空间，避免切歌时把共享控制区整体上推。
    constexpr double titleReserve = 36.;
    constexpr double songIdLift = 32.;
    const double idLift = m_song->showSongId && !m_song->id.isEmpty() ? songIdLift : 0.;
    layout.bodyOffset = titleLines > 1 ? titleReserve : 0.;
    layout.infoTop = TopSafeInset + NavigationHitHeight + SongInfoGap;
    layout.lyricsTop = layout.infoTop + SongInfoHeight + SongInfoGap;
    // 导航栏下方先保住标题、进度和手势安全区。高屏把控制区起点上移 32 pt，
    // 矮屏只借用唱片可用高度的四分之一，接近方形时再压缩面板内部偏移。
    constexpr double panelNeed = titleReserve + 354. + BottomGestureInset;
    constexpr double navReserve = TopSafeInset + NavigationHitHeight;
    const double available = std::max(0., m_height - navReserve);
    const double sheetScale = std::min(1., available / panelNeed);
    const double freeHeight = std::max(0., available - panelNeed);
    const double basePanelTop = navReserve + freeHeight - std::min(32., freeHeight * .25);
    // 开启歌曲 ID 时在导航行下方把信息区上移一行，固定控制区留在原位。
    const double appliedIdLift = std::min(idLift, std::max(0., basePanelTop - navReserve));
    layout.panelTop = basePanelTop - appliedIdLift;
    layout.progressTop = basePanelTop + (titleReserve + 110.) * sheetScale;
    layout.panelTransition = std::clamp(m_height * .052, 40., 56.);
    layout.titleLines = titleLines;
    // 短竖屏保留三组控件的独立触控区，把信息行与播放键重排到安全区以内；正常高度与透明主题沿用原布局。
    layout.compact = m_height < 524.;
    if (layout.compact) {
        const double t = std::clamp((m_height - 393.) / 131., 0., 1.);
        const auto mix = [t](double low, double high) { return low + (high - low) * t; };
        layout.compactTitleTop = layout.panelTop + mix(5., 27.);
        layout.compactTitleSize = mix(21., 30.);
        layout.compactTitleSpacing = mix(1.08, 1.2);
        layout.compactLikeSize = mix(21., 22.);
        const double titleStep = layout.compactTitleSize * layout.compactTitleSpacing;
        const double titleBottom = layout.compactTitleTop + titleStep * titleLines;
        layout.compactLikeTop =
            std::max(navReserve + 17., layout.compactTitleTop + titleStep * .5 - layout.compactLikeSize * .5);
        // 音质命中区放在标题与爱心命中区之后，避免较大的按下区域覆盖上方文字或按钮。
        layout.compactMetaTop = std::max(titleBottom + 1., layout.compactLikeTop + 35.25);
        layout.compactArtistSize = mix(11., 12.);
        const double utilityTop =
            std::min(basePanelTop + (titleReserve + 309.) * sheetScale, m_height - BottomGestureInset - 44.);
        const double transportTop = basePanelTop + (titleReserve + 183.) * sheetScale;
        layout.compactTransportCenter = std::min(transportTop + 47., utilityTop - 39.);
        // 下移双环为进度刻度留出净空；进度文字随之上移，拖动区与刻度字形仍保持分离。
        layout.compactProgressTop = std::min(layout.progressTop, layout.compactTransportCenter - 93.5);
    }
    return layout;
}

/** 以固定的底部功能区为基准布局，标题换行时只压缩 3D 区域。 */
double ResponsiveHudLayout::song(ResponsiveHudCanvas &c, Glyphs &glyphs, const QJsonObject &s) {
    const auto &model = *m_song;
    double resultBottom = c.contentBottom;
    const bool current = s["selectedSongIsCurrent"].toBool();
    bool playbackFailed = false;
#ifdef Q_OS_WIN
    playbackFailed = current && m_player.failed && !m_player.status.isEmpty();
#endif
    const auto &layout = m_songLayout;
    const bool compactSong = layout.compact && !c.glass();
    const double top = layout.panelTop;
    const double lyricProgress = std::clamp(s["playerModeProgress"].toDouble(0.), 0., 1.);
    const bool lyricTarget = s["lyricsMode"].toBool();
    const bool queueTarget = s["queueMode"].toBool();
    const double queueBlend = s["queueBlend"].toDouble();
    const bool commentsTarget = s["commentsMode"].toBool();
    const double commentsBlend = s["commentsBlend"].toDouble(commentsTarget ? 1. : 0.);
    const bool expanded = lyricTarget || queueTarget || commentsTarget;
    const double effectiveProgressTop = compactSong ? layout.compactProgressTop : layout.progressTop;
    const double classicTrackY = effectiveProgressTop + 28.;
    const QRectF classicSeek =
        compactSong ? QRectF{15, classicTrackY - 10, 361, 28} : QRectF{15, classicTrackY - 18, 361, 44};
    // 内嵌队列和歌词在进度拖动区上沿之前结束，避免最末一行抢到拖动手势。
    const double controlsTop = effectiveProgressTop - (c.glass() ? 16. : 14.);
    const bool shortQueue = queueTarget && controlsTop - layout.lyricsTop < MinInlineQueueHeight;
    const auto colorGroups = s["lyricsColors"].toObject();
    const auto useGroup = [&](const char *name) {
        if (lyricTarget || lyricProgress > .001) {
            c.setForeground(colorGroups.value(QLatin1String(name)).toObject());
        }
    };
    useGroup("top");
    const double controlsOpacity =
        lyricTarget ? std::clamp(s["lyricsControlsOpacity"].toDouble(1.), 0., 1.) : 1.;
    const double controlsOffset = lyricTarget ? s["lyricsControlsOffset"].toDouble(0.) : 0.;
    const auto smooth = [](double value) {
        const double clamped = std::clamp(value, 0., 1.);
        return clamped * clamped * (3. - 2. * clamped);
    };
    const double infoEase = smooth((lyricProgress - .02) / .78);
    const double infoOut = 1. - smooth((lyricProgress - .02) / .58);
    const double infoIn = smooth((lyricProgress - .28) / .62);
    c.fields["songPanelTop"] = top / m_height;
    c.fields["songPanelTransition"] = layout.panelTransition / m_height;
    const bool playing = current && m_player.playing;
    const auto quality = [&] {
        if (!current) {
            return model.quality;
        }
        const auto status = s["playerQualityStatus"].toString();
        if (!status.isEmpty()) {
            return status;
        }
        const auto variant = s["playerAudioVariant"].toString();
        if (!variant.isEmpty()) {
            return variant;
        }
        const auto id = s["playerQuality"].toString();
        const auto provider = s["provider"].toString();
        auto label = ProviderRegistry::instance().qualityDescription(provider, id)["title"].toString();
        if (label.isEmpty()) {
            label = ProviderRegistry::instance().qualityLabel(provider, id, id);
        }
        return label;
    }();
    const bool cachedHit = current && !model.local && s["playerCachedPlayback"].toBool();
    const auto qualityDisplay =
        cachedHit && !quality.isEmpty() ? quality + QStringLiteral(" · 本地缓存") : quality;
    const bool systemQuality = s["qualitySystemManaged"].toBool();
    const bool canOpenQuality =
        !model.local && current && !qualityDisplay.isEmpty() &&
        s["playerQualityStatus"].toString().isEmpty() &&
        (systemQuality || ProviderRegistry::instance().qualityOptions(s["provider"].toString()).size() > 1);
    const auto &qualityBadge = qualityDisplay;
    if (!canOpenQuality && m_menu == Menu::Quality) {
        m_menu = Menu::None;
        m_menuClosing = false;
    }
    const auto qualityHit = [&](QRectF bounds) {
        // 短竖屏的双行标题会压缩音质与进度条之间的空隙。仅上移热区，保留原有字形和轨道位置。
        if (!c.glass() && m_player.seekable && bounds.bottom() > classicSeek.top()) {
            bounds.moveBottom(classicSeek.top());
        }
        if (m_menu == Menu::Quality) {
            m_menuAnchorY = bounds.top();
        }
        c.hit(bounds, "mobile:quality",
              systemQuality ? (m_menu == Menu::Quality ? "收起音质说明" : "查看音质说明") : "选择音质偏好");
    };
    const auto pressedAction = s["pressedSongAction"].toString();
    const auto press = [&](const QString &action, QPointF center, const auto &paint, bool highlight = true) {
        if (pressedAction.isEmpty() || pressedAction != action) {
            paint();
            return;
        }
        const double focus = std::clamp(s["songPress"].toDouble(), 0., 1.);
        const double zoom = 1. + (m_reduced ? 0. : .04 * focus);
        c.save();
        c.translate(center.x(), center.y());
        c.commands.append(QJsonArray{"scale", zoom, zoom});
        if (highlight) {
            c.roundedFill({-22., -22., 44., 44.}, 22., {1., 1., 1., .16 * focus});
        }
        c.translate(-center.x(), -center.y());
        paint();
        c.restore();
    };
    const auto liked = s["selectedSongLiked"];
    const bool favoritePending = s["favoritePending"].toBool();
    const auto heart = [&](double x, double y, double size, const QJsonArray &color) {
        if (favoritePending) {
            PlayerBar::appendFavoriteProgress(c.commands, {x + size / 2., y + size / 2.}, size,
                                              color, m_reduced ? -1. : m_time);
        } else if (c.appleGlass()) {
            c.symbol(liked.toBool() ? "heart.fill" : "heart", x + size * .5, y + size * .5, size, "regular",
                     color);
        } else {
            c.icon(liked.toBool() ? "heart-filled" : "heart", x, y, size, color);
        }
    };
    const auto songFavorite = [&](double centerY, double size, bool enabled) {
        const auto &action = model.actions.favorite;
        if (action.route.isEmpty() && !favoritePending) {
            return;
        }
        const double target = std::max(48., m_settingsTouchSize);
        press(action.route, {349., centerY}, [&] {
            heart(349. - size * .5, centerY - size * .5, size, liked.toBool() ? c.likedColor() : c.ink);
        });
        if (enabled && !favoritePending) {
            c.hit({349. - target / 2., centerY - target / 2., target, target}, action.route, action.label);
        }
    };
    const bool showSongId = model.showSongId && !model.id.isEmpty();
    const QString songIdLabel = showSongId ? QStringLiteral("SONG ID: ") + model.id : QString();
    const double body = top + layout.bodyOffset;
    c.save();
    c.alpha(infoOut);
    if (c.glass()) {
        // 透明主题歌曲页只保留曲名、同字号柔和歌手名与整体居中对齐的爱心，去除重复的专辑/状态/音质与 STEREO。
        // 矮画布上两行标题加歌手行会压到进度轨道，此时沿用紧凑排版的字号与行距，歌手紧跟标题底边。
        const bool compactGlassTitle = layout.compact && layout.titleLines > 1;
        double baseTitleTop = layout.bodyOffset > 0. ? top + 27. : top + 38.;
        double baseTitleSize = 30.;
        double titleSpacing = 1.2;
        double baseArtistTop = baseTitleTop + (layout.bodyOffset > 0. ? 76. : 40.);
        if (compactGlassTitle) {
            baseTitleTop = layout.compactTitleTop;
            baseTitleSize = layout.compactTitleSize;
            titleSpacing = layout.compactTitleSpacing;
            baseArtistTop = baseTitleTop + baseTitleSize * titleSpacing * layout.titleLines + 2.;
        }
        const double titleX = 20. + 60. * infoEase;
        const double titleY = baseTitleTop + (layout.infoTop + 4. - baseTitleTop) * infoEase;
        const double titleSize = baseTitleSize + (17. - baseTitleSize) * infoEase;
        const double titleWidth = 294. - 60. * infoEase;
        c.paragraph(model.title, titleX, titleY, titleSize, titleWidth, {}, "demibold", 2, titleSpacing);

        const double artistX = 20. + 60. * infoEase;
        const double artistY = baseArtistTop + (layout.infoTop + 28. - baseArtistTop) * infoEase;
        const double artistSize = (baseTitleSize + (11. - baseTitleSize) * infoEase) * (2. / 3.);
        const double artistWidth = 294. - 60. * infoEase;
        const bool lightInk = c.ink.at(0).toDouble(1.) >= .5;
        QJsonArray artistColor = lightInk ? QJsonArray{1., 1., 1., .68} : c.ink;
        if (!lightInk) {
            artistColor[3] = .68;
        }
        c.text(model.artist, artistX, artistY, artistSize, artistWidth, "regular", artistColor);
        if (showSongId) {
            c.text(songIdLabel, artistX, artistY + artistSize + 7., 10., artistWidth, "demibold", c.muted);
        }

        const double likeSize = 20. + 2. * infoEase;
        songFavorite((titleY + artistY + artistSize) * .5, likeSize, !expanded && infoOut > .5);
    } else {
        double titleTop = top + 27.;
        double titleSize = 30. + (17. - 30.) * infoEase;
        double titleSpacing = 1.2;
        if (compactSong) {
            titleTop = layout.compactTitleTop;
            titleSize = layout.compactTitleSize + (17. - layout.compactTitleSize) * infoEase;
            titleSpacing = layout.compactTitleSpacing + (1.2 - layout.compactTitleSpacing) * infoEase;
        }
        const double titleX = 15. + 65. * infoEase;
        const double titleY = titleTop + (layout.infoTop + 4. - titleTop) * infoEase;
        const double titleWidth = 294. - 60. * infoEase;
        c.paragraph(model.title, titleX, titleY, titleSize, titleWidth, {}, "demibold", 2, titleSpacing);
        const double likeSize = compactSong ? layout.compactLikeSize + (22. - layout.compactLikeSize) * infoEase
                                            : 20. + 2. * infoEase;
        const double likeTop = compactSong
                                   ? layout.compactLikeTop + (titleY + (titleSize - likeSize) * .5 - layout.compactLikeTop) * infoEase
                                   : titleY + (titleSize - likeSize) * .5;
        songFavorite(likeTop + likeSize * .5, likeSize, !expanded && infoOut > .5);
        const double metaTop = body + 69.;
        const double artistX = 15. + 65. * infoEase;
        const double artistY =
            compactSong
                ? layout.compactMetaTop + (layout.infoTop + 28. - layout.compactMetaTop) * infoEase
                : metaTop + (layout.infoTop + 28. - metaTop) * infoEase;
        const double artistSize = compactSong ? layout.compactArtistSize + (11. - layout.compactArtistSize) * infoEase
                                              : 12. + (11. - 12.) * infoEase;
        QString playbackState = "尚未播放";
        if (current) {
            playbackState = "已暂停";
            if (playbackFailed) {
                playbackState = m_player.status;
            } else if (m_player.loading) {
                playbackState = "正在载入";
            } else if (playing) {
                playbackState = "正在播放";
            }
        }
        if (compactSong) {
            constexpr double metaSize = 8.;
            constexpr double qualityRight = 376.;
            const double qualityWidth = c.measure(qualityBadge, metaSize, "regular");
            const double hitWidth = std::max(44., qualityWidth + 16.);
            const double statusRight = qualityRight - qualityWidth - 12.;
            const double statusWidth = c.measure(playbackState, metaSize, "regular");
            const double artistWidth = std::max(0., statusRight - statusWidth - artistX - 10.);
            const double statusTop = layout.compactMetaTop + 8.;
            c.text(model.artist, artistX, artistY, artistSize, artistWidth, "regular", c.ink);
            c.rightText(playbackState, statusRight, statusTop, metaSize, "regular", c.muted);
            c.rightText(qualityBadge, qualityRight, statusTop, metaSize, "regular", c.amber);
            c.commands.append(QJsonArray{"ellipse", c.amber, statusRight - statusWidth - 9., statusTop + 4., 4, 4});
            if (!commentsTarget && canOpenQuality && infoOut > .05) {
                qualityHit({384. - hitWidth, layout.compactMetaTop, hitWidth, 24.});
            }
            if (showSongId) {
                c.text(songIdLabel, artistX, layout.compactMetaTop + 24., 9., 310., "demibold", c.muted);
            }
        } else {
            const double artistWidth = 294. - 60. * infoEase;
            c.text(model.artist, artistX, artistY, artistSize, artistWidth, "regular", c.ink);
            if (!model.album.isEmpty()) {
                c.text(model.album, 15, metaTop + 16, 9, 310, "regular", c.muted);
            }
            const double statusTop = body + 97.;
            c.commands.append(QJsonArray{"ellipse", c.amber, 15, statusTop + 4, 4, 4});
            c.text(playbackState, 24, statusTop, 8, 180, "regular", c.muted);
            c.rightText("STEREO", 376, statusTop, 8, "regular", c.muted);
            c.rightText(qualityBadge, 320, statusTop, 8, "regular", c.amber);
            if (!commentsTarget && canOpenQuality && infoOut > .05) {
                const double hitWidth = std::max(44., c.measure(qualityBadge, 8, "regular") + 16.);
                qualityHit({328. - hitWidth, statusTop - 15., hitWidth, 44.});
            }
            if (showSongId) {
                c.text(songIdLabel, 24., statusTop + 20., 10., 310., "demibold", c.muted);
            }
        }
    }
    c.restore();

    // 三个内嵌视图共用歌曲信息。查看未播放曲目的评论时，封面也要跟随该曲目。
    if (infoIn > .001 && !shortQueue) {
        c.save();
        c.alpha(infoIn);
        c.translate(0, 10. * (1. - infoIn));
        const auto cover = current ? m_player.cover : s["selectedSongCover"].toString();
        if (!cover.isEmpty()) {
            c.roundedImage(cover, {20, layout.infoTop, 48, 48}, 8);
        } else {
            c.fillSurface({20, layout.infoTop, 48, 48}, c.raised);
            c.border({20, layout.infoTop, 48, 48}, c.line);
        }
        c.text(model.title, 80, layout.infoTop + 4., 17, 234, "demibold", c.ink);
        c.text(playbackFailed ? m_player.status : model.artist, 80, layout.infoTop + 28., 13, 234, "regular",
               c.muted);
        songFavorite(layout.infoTop + 24., 21., expanded && infoIn > .5);
        c.restore();
    }
    const double lyricsIn =
        smooth((lyricProgress - .28) / .72) * (1. - smooth(2. * std::max(queueBlend, commentsBlend)));
    const double lyricsBottom = controlsTop + (m_height - controlsTop) * (1. - controlsOpacity);
    useGroup("lyrics");
    if (lyricsIn > .001) {
        const double lyricsTop = layout.lyricsTop;
        c.save();
        c.alpha(lyricsIn);
        c.translate(0, 8. * (1. - lyricsIn));
        c.clip({0, lyricsTop, 393, std::max(0., lyricsBottom - lyricsTop)});
        const auto firstLyricHit = c.hits.size();
        const double lyricsEnd = lyrics(c, glyphs, s, lyricsTop, lyricsBottom);
        if (!lyricTarget || lyricsIn <= .5) {
            while (c.hits.size() > firstLyricHit) {
                c.hits.removeLast();
            }
        }
        c.restore();
        resultBottom = m_height + std::max(0., lyricsEnd - lyricsBottom);
    }
    if (lyricTarget || lyricProgress > .001) {
        // 控制区完全隐藏时 field() 仍需保留非空边界，
        // 供触摸层把歌词滚动区延伸到屏幕底部。
        const double boundsTop = std::min(lyricsBottom, m_height - .5);
        c.field("playerBounds", {0, boundsTop, 393, std::max(.5, m_height - boundsTop)});
    }
    if (controlsOpacity > .001) {
        // 两排共用左右可见外沿。双三角、SF Symbols 和描边图标的半宽不同，热区跟随各自中心。
        constexpr double playX = 196.5;
        constexpr double outerInset = 72.;
        const double previousX = outerInset + (c.glass() ? 20.375 : 8.75);
        const double nextX = 2. * playX - previousX;
        const double lyricsX = outerInset + (c.appleGlass() ? 11. : 10.75);
        const double commentsX = 2. * playX - outerInset - (c.appleGlass() ? 12.75 : 10.75);
        const double touch = layout.compact ? 44. : std::max(48., m_settingsTouchSize);
        const double playHalf = layout.compact ? 22. : 32.;
        const double footerLimit = m_height - BottomGestureInset - touch * .5;
        // 从进度轨道中心到屏底等分三段，前两段分别落在播控和功能栏中心。
        // 极矮窗口优先保证音质、播放和队列热区不重叠，双环沿用紧凑排版。
        const double trackCenterY = c.glass() ? effectiveProgressTop + 10. : classicTrackY + 1.;
        constexpr double badgeOffset = 10.5;
        constexpr double badgeTouch = 44.;
        const double spacing = (m_height - trackCenterY) / 3.;
        const double minSpacing = c.glass() ? badgeOffset + badgeTouch + playHalf : 0.;
        const double transportCenter =
            compactSong ? layout.compactTransportCenter
                        : std::min(trackCenterY + std::max(spacing, minSpacing),
                                   footerLimit - touch * .5 - playHalf);
        const double footerCenter = std::min(2. * transportCenter - trackCenterY, footerLimit);
        useGroup("controls");
        c.save();
        c.alpha(controlsOpacity);
        c.translate(0, controlsOffset);
        // 评论沿用最底部的三个切换入口，正文可以占用进度条和播控所在的整块区域。
        m_songLayout.footerTop = footerCenter - touch * .5;
        const double transportOpacity = 1. - smooth(2. * std::min(lyricProgress, commentsBlend));
        if (transportOpacity > .001) {
            const auto firstTransportHit = c.hits.size();
            c.save();
            c.alpha(transportOpacity);
            const auto time = [](double ms) {
                const int seconds = int(std::max(0., ms) / 1000);
                return MusicData::pad(seconds / 60) + ":" + MusicData::pad(seconds % 60);
            };
            const double progressTop = effectiveProgressTop;
            const double fraction = current && m_player.durationMs > 0
                                        ? std::clamp(m_player.positionMs / m_player.durationMs, 0., 1.)
                                        : 0.;
            if (c.glass()) {
                const auto clockText = [](double ms) {
                    const qint64 seconds = qint64(std::max(0., ms) / 1000.);
                    return QStringLiteral("%1:%2")
                        .arg(seconds / 60)
                        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
                };
                const bool canSeek = current && m_player.seekable && m_player.durationMs > 0;
                const double expansion = canSeek ? std::clamp(s["glassSeekFocus"].toDouble(0.), 0., 1.) : 0.;
                constexpr double restThickness = 4.;
                constexpr double expandedThickness = 11.;
                const double thickness = std::lerp(restThickness, expandedThickness, expansion);
                const QRectF track(20., trackCenterY - thickness / 2., 353., thickness);
                const bool lightInk = c.ink.at(0).toDouble(1.) >= .5;
                const QJsonArray playedColor = lightInk ? QJsonArray{1., 1., 1., 1.} : c.ink;
                QJsonArray railColor = playedColor;
                railColor[3] = lightInk ? .28 : .22;
                c.roundedFill(track, thickness / 2., railColor);
                if (fraction > 0.) {
                    c.save();
                    c.clip({track.left(), track.top(), track.width() * fraction, track.height()});
                    c.roundedFill(track, thickness / 2., playedColor);
                    c.restore();
                }
                if (canSeek) {
                    // 音质徽标从轨道中心下方 10.5pt 开始，避免进度条截获徽标上沿的点击。
                    const double seekTop = trackCenterY - (canOpenQuality ? 26. : 18.);
                    c.field("seek", {20., seekTop, 353., 36.});
                }
                const double timeY = trackCenterY + badgeOffset + 2.;
                QJsonArray timeColor = playedColor;
                timeColor[3] = std::lerp(.58, .96, expansion);
                c.text(current ? clockText(m_player.positionMs) : QStringLiteral("0:00"), 20., timeY, 11.,
                       100., "demibold", timeColor);
                QString remainingText = QStringLiteral("0:00");
                if (current && m_player.durationMs > 0) {
                    remainingText = QStringLiteral("−") +
                                    clockText(std::max(0., m_player.durationMs - m_player.positionMs));
                } else if (!model.duration.isEmpty()) {
                    remainingText = QStringLiteral("−") + model.duration;
                }
                c.rightText(remainingText, 373., timeY, 11., "demibold", timeColor);
                if (!qualityDisplay.isEmpty()) {
                    const double badgeW =
                        std::clamp(c.measure(qualityBadge, 11., "demibold") + 16., 44., 180.);
                    const QRectF badgeRect(196.5 - badgeW / 2., timeY - 2., badgeW, 18.);
                    QJsonArray badgeBg = playedColor;
                    badgeBg[3] = .15;
                    QJsonArray badgeFg = playedColor;
                    badgeFg[3] = .88;
                    if (canOpenQuality) {
                        badgeBg[3] = m_menu == Menu::Quality ? .26 : .12;
                        c.roundedFill(badgeRect, 6., badgeBg);
                    }
                    c.centered(qualityBadge, 196.5, badgeRect.center().y(), 11., "demibold", badgeFg);
                    if (canOpenQuality) {
                        qualityHit(badgeRect.adjusted(-10., 0., 10., badgeTouch - badgeRect.height()));
                    }
                }
                const double centerY = transportCenter;
                const PlayerBar::State idlePlayer;
                press("player:prev", {previousX, centerY}, [&] {
                    GlassPlayerBar::appendSkipIcon(c.commands, {previousX, centerY},
                                                   GlassPlayerBar::SkipHeight, -1., playedColor);
                });
                press(current ? "player:toggle" : "music:play", {playX, centerY}, [&] {
                    GlassPlayerBar::appendPlayIcon(c.commands, {playX, centerY}, GlassPlayerBar::PlayHeight,
                                                   current ? m_player : idlePlayer, playedColor);
                });
                press("player:next", {nextX, centerY}, [&] {
                    GlassPlayerBar::appendSkipIcon(c.commands, {nextX, centerY}, GlassPlayerBar::SkipHeight,
                                                   1., playedColor);
                });
                const double skipHalf = layout.compact ? 22. : 26.;
                c.hit({previousX - 28., centerY - skipHalf, 56., 2. * skipHalf}, "player:prev", "上一首");
                c.hit({playX - 36.5, centerY - playHalf, 73., 2. * playHalf},
                      current ? "player:toggle" : "music:play", playing ? "暂停" : "播放");
                c.hit({nextX - 28., centerY - skipHalf, 56., 2. * skipHalf}, "player:next", "下一首");
            } else {
                c.text(current ? time(m_player.positionMs) : "00:00", 15, progressTop, 13, 100, "demibold",
                       c.ink);
                auto progressCaption = c.ink;
                progressCaption[3] = .72;
                c.centered("PLAYBACK POSITION", 196.5, progressTop + 5, 8, "demibold", progressCaption);
                c.rightText(current ? time(m_player.durationMs) : model.duration, 376, progressTop, 13,
                            "demibold", c.ink);
                const double trackY = classicTrackY;
                auto trackColor = c.ink;
                trackColor[3] = .38;
                c.fill({15, trackY, 361, 2}, trackColor);
                c.fill({15, trackY, 361 * fraction, 2}, c.amber);
                c.fill({13.5 + 361 * fraction, trackY - 4, 3, 10}, c.ink);
                auto tickColor = c.ink;
                tickColor[3] = .55;
                auto tickLabel = c.ink;
                tickLabel[3] = .78;
                for (int tick = 0; tick <= 20; ++tick) {
                    const bool major = tick % 5 == 0;
                    c.fill({15 + tick * 18.05, trackY + 7, .6, major ? 8. : 4.}, tickColor);
                    const int labelIndex = tick / 5;
                    const bool hint = m_menu == Menu::Quality && m_quality.systemManaged;
                    if (!hint && major && labelIndex > 0 && labelIndex < 4 && current &&
                        m_player.durationMs > 0) {
                        const double tickMs = m_player.durationMs * (tick / 20.);
                        c.centered(time(tickMs), 15 + 361 * (tick / 20.), trackY + 23, 7, "demibold",
                                   tickLabel);
                    }
                }
                if (current && m_player.seekable) {
                    // 紧凑页的拖动区避开上方时值/说明与下方刻度文字，仍完整覆盖轨道与滑块。
                    c.field("seek", classicSeek);
                }
                const double centerY = transportCenter;
                auto ringLine = c.ink;
                ringLine[3] = .72;
                auto ringInner = ringLine;
                ringInner[3] = .56;
                if (compactSong) {
                    c.ellipseOutline({159, centerY - 37.5, 75, 75}, ringLine, 1.);
                    c.ellipseOutline({163, centerY - 33.5, 67, 67}, ringInner, .8);
                } else {
                    for (const auto &ring :
                         {QRectF(152.5, centerY - 44, 88, 88), QRectF(157.5, centerY - 39, 78, 78)}) {
                        const auto color = ring.width() > 80 ? ringLine : ringInner;
                        c.ellipseOutline(ring, color, ring.width() > 80 ? 1. : .8);
                    }
                }
                auto button =
                    current ? m_player : PlayerBar::State{.boxedPlayButton = m_player.boxedPlayButton};
                // 统一播放页始终使用透明双环，方框播放键偏好只影响桌面播放栏。
                button.boxedPlayButton = false;
                PlayerBar::appendPlayButton(c.commands, button, {playX, centerY}, 52, c.ink, c.paper);
                c.commands.append(QJsonArray{"ellipse", c.amber, compactSong ? 208. : 210.5,
                                             centerY - (compactSong ? 37. : 39.), 5, 5});
                c.icon("transport-prev", previousX - 12., centerY - 12, 24, c.ink);
                c.icon("transport-next", nextX - 12., centerY - 12, 24, c.ink);
                c.hit({previousX - 24., centerY - 24, 48, 48}, "player:prev", "上一首");
                c.hit({playX - 36.5, centerY - (compactSong ? 24. : 32.), 73, compactSong ? 48. : 68.},
                      current ? "player:toggle" : "music:play", playing ? "暂停" : "播放");
                c.hit({nextX - 24., centerY - 24, 48, 48}, "player:next", "下一首");
            }
            c.restore();
            if (commentsTarget || transportOpacity <= .5) {
                c.fields.remove("seek");
                while (c.hits.size() > firstTransportHit) {
                    c.hits.removeLast();
                }
            }
        }
        // 玻璃外形和至少 44 pt 的点击区域独立计算。
        const auto hit = [&](double x, double width, const QString &route, const QString &label) {
            if (controlsOpacity > .5) {
                c.hit({x - width * .5, footerCenter + controlsOffset - touch * .5, width, touch}, route, label);
            }
        };
        const auto foreground = c.glass() ? QJsonArray{1., 1., 1., 1.} : c.ink;
        const auto sideButton = [&](double x, const QString &route, const QString &label, bool enabled,
                                    const QString &symbol, const QString &fallback, double size,
                                    double active) {
            auto tint = foreground;
            const auto focus = pressedAction == route ? s["songPress"].toDouble() : 0.;
            tint[3] = enabled ? std::lerp(.8, 1., std::max(focus, active)) : .3;
            press(
                route, {x, footerCenter},
                [&] {
                    if (c.appleGlass()) {
                        c.symbol(symbol, x, footerCenter, size, "medium", tint);
                    } else {
                        c.icon(fallback, x - 12., footerCenter - 12., 24., tint);
                    }
                },
                false);
            if (enabled) {
                hit(x, touch, route, label);
            }
        };
        const double commentsSelection = lyricProgress * commentsBlend;
        const double lyricSelection = lyricProgress * (1. - queueBlend) * (1. - commentsBlend);
        sideButton(lyricsX, "player:lyrics", lyricTarget ? "歌词，已开启，返回播放页面" : "显示歌词",
                   current, lyricSelection > .5 ? "quote.bubble.fill" : "quote.bubble", "quote-bubble", 20.,
                   lyricSelection);
        sideButton(commentsX, "music:comments", commentsTarget ? "评论，已开启，关闭评论" : "查看歌曲评论",
                   s["commentsAvailable"].toBool(),
                   commentsSelection > .5 ? "bubble.left.and.bubble.right.fill"
                                          : "bubble.left.and.bubble.right",
                   "comment", 18., commentsSelection);

        const int count = std::max(0, s["playerQueueCount"].toInt());
        const int index = s["playerQueueIndex"].toInt(-1);
        const auto position = index >= 0 && index < count ? MusicData::pad(index + 1) : QStringLiteral("—");
        const auto total = MusicData::pad(count);
        const double sideSpace = std::min(playX - lyricsX, commentsX - playX);
        const double maxWidth = std::max(98., 2. * sideSpace - touch - 8.);
        const double width = std::min(98. + (total.size() - 2) * 13., maxWidth);
        const QRectF capsule(playX - width * .5, footerCenter - 17., width, 34.);
        // 弹出菜单时在同一画布合成，避免原生玻璃浮在菜单之上。
        const bool native = c.appleGlass() && !blockingMenu();
        const auto paintQueue = [&] {
            auto tint = foreground;
            tint[3] = (native ? 0. : .11) + .16 * lyricProgress * queueBlend * (1. - commentsBlend);
            if (tint[3].toDouble() > .001) {
                c.roundedFill(capsule, 17., tint);
            }
            queuePosition(c, capsule, position, total, foreground);
        };
        if (native) {
            c.beginGlassSurface(capsule, 17.);
            paintQueue();
            c.endGlassSurface();
            auto &surface = c.glassSurfaces.last();
            surface.fadeAsGroup = true;
            surface.opacity = controlsOpacity;
            surface.offsetY = controlsOffset * c.unit;
            surface.acceptsInput = controlsOpacity > .5;
        } else {
            press("player:open", {playX, footerCenter}, paintQueue, false);
        }
        hit(playX, width, "player:open",
            QStringLiteral("播放队列，") + position + " / " + total +
                (queueTarget ? "，已开启，返回播放页面" : ""));
        c.restore();
    }
    return resultBottom;
}
void ResponsiveHudLayout::collectionHeader(ResponsiveHudCanvas &c, const QString &title) {
    const auto &model = *m_collection;
    const double center = c.glass() ? 90. : 83.;
    const auto button = [&](const QRectF &rect) {
        if (c.appleGlass()) {
            c.beginGlassSurface(rect, rect.height() / 2.);
        } else if (c.glass()) {
            c.fillSurface(rect, c.raised, HudUi::Shape::Capsule);
        }
    };
    if (!model.dark && !c.glass()) {
        c.muted = {85. / 255., 94. / 255., 83. / 255., 1.};
    }
    if (model.selecting) {
        if (!model.selectAll.action.isEmpty()) {
            const QRectF all(20, center - 22, 84, 44);
            button(all);
            c.centered(model.selectAll.label, all.center().x(), center, 15, "demibold");
            c.endGlassSurface();
            c.hit(all, model.selectAll.action, model.selectAll.label);
        }
        c.centered(model.selectionTitle, 196.5, center, 18, "demibold");
        c.text(model.selectionHint, 20, center + 27, 13, 353, "regular", c.muted);
        // 批量工具固定在播放器之上，列表绘制与点按都止于工具栏上沿。
        const double top = c.interactionBottom() - (c.glass() ? 64. : 54.);
        c.contentBottom = top;
        c.setInteractionBottom(top);
        const auto actionY = top + (c.glass() ? 10. : 5.);
        if (c.glass()) {
            button({20, actionY, 353, 44});
        } else {
            c.fill({20, top, 353, 1}, c.line);
        }
        const double width = 353. / model.batchActions.size();
        for (int i = 0; i < model.batchActions.size(); ++i) {
            const auto &action = model.batchActions.at(i);
            const QRectF rect(20 + i * width, actionY, width, 44);
            c.centered(action.label, rect.center().x(), rect.center().y(), 15, "demibold",
                       action.enabled ? c.ink : c.muted);
            if (action.enabled) {
                c.hit(rect, action.action, action.label);
            }
        }
        c.endGlassSurface();
    } else if (c.glass()) {
        const QRectF back(20, center - 22, 44, 44);
        button(back);
        c.icon("back", back.center().x() - 12, center - 12, 24);
        c.endGlassSurface();
        c.hit(back, "back", "返回");
        c.centered(title, 196.5, center, 18, "demibold");
    } else {
        c.icon("back", 20, center - 10, 20);
        c.hit({8, center - 22, 44, 44}, "back", "返回");
        c.text(title, 60, center - 17, 24, 220, "bold");
    }
    if (!model.select.action.isEmpty()) {
        const QRectF select(305, center - 22, 68, 44);
        button(select);
        if (!c.glass() && model.selecting) {
            c.fillSurface(select.adjusted(0, 4, 0, -4), c.ink, HudUi::Shape::Capsule);
        }
        const auto selectedInk = c.glass() ? c.amber : c.paper;
        c.centered(model.select.label, select.center().x(), center, 16, "demibold",
                   model.selecting ? selectedInk : c.ink);
        c.endGlassSurface();
        c.hit(select, model.select.action, model.select.label);
    }
}

double ResponsiveHudLayout::collectionSummary(ResponsiveHudCanvas &c) {
    const auto &model = *m_collection;
    const double top = c.contentTop();
    if (model.selecting) {
        if (!m_collectionSelecting) {
            m_scroll = std::max(0., m_scroll - m_collectionSummaryHeight);
        }
        m_collectionSelecting = true;
        return top - m_scroll;
    }
    if (m_collectionSelecting && m_scroll > 0) {
        m_scroll += m_collectionSummaryHeight;
    }
    m_collectionSelecting = false;
    double y = top - m_scroll;
    const double edge = c.glass() ? 104. : 112.;
    const QRectF artwork(20, y, edge, edge);
    cover(c, model.coverKey, artwork);
    if (model.coverKey.isEmpty() && artwork.bottom() > top) {
        CollectionDetailCard::appendRecordCover(c.commands, artwork, c.glass());
    }
    const auto count = QString::number(model.totalCount) + " 首";
    if (c.glass()) {
        const double left = artwork.right() + 16.;
        const double width = 373. - left;
        const auto meta = model.provider.isEmpty() ? count : model.provider + "  ·  " + count;
        const auto lines = std::min<qsizetype>(2, c.wrap(model.title, width, 20, "bold").size());
        const auto textHeight = lines * 25 + 26 + (model.artist.isEmpty() ? 0 : 21);
        double labelY = artwork.center().y() - textHeight / 2.;
        labelY = c.paragraph(model.title, left, labelY, 20, width, {}, "bold", 2, 1.25);
        c.text(meta, left, labelY + 7, 14, width, "regular", c.muted);
        c.text(model.artist, left, labelY + 28, 13, width, "regular", c.muted);
    } else {
        c.text(model.provider + "  /  " + count, 148, y + 1, 12, 225, "regular", c.muted);
        c.paragraph(model.title, 148, y + 24, 21, 225, {}, "bold", 2, 1.2);
        c.text(model.artist, 148, y + 88, 14, 225, "regular", c.muted);
    }
    y = artwork.bottom() + (c.glass() ? 20. : 18.);
    const bool options = !model.options.action.isEmpty();
    const bool subscribe = !model.subscribe.action.isEmpty();
    const double actionWidth = options ? 275. : 353.;
    const double playWidth = subscribe ? (actionWidth - 10.) / 2 : actionWidth;
    const auto playLabel = model.playAll.enabled ? QStringLiteral("播放全部") : model.playAll.label;
    // 原生视图不受 HUD 列表裁剪。按钮滑过边界时交回原有的裁剪绘制路径。
    const auto capsule = [&](QRectF rect, bool drawFallback = false) {
        if (c.appleGlass() && rect.top() >= top && rect.bottom() <= c.interactionBottom()) {
            c.beginGlassSurface(rect, rect.height() / 2.);
        } else if (c.glass() && drawFallback) {
            c.fillSurface(rect, c.raised, HudUi::Shape::Capsule);
        }
        return rect;
    };
    const double actionHeight = c.glass() ? 48. : 44.;
    c.actionButton(capsule({20, y, playWidth, actionHeight}), "play", playLabel,
                   model.playAll.action, true, false, model.playAll.enabled);
    c.endGlassSurface();
    if (subscribe) {
        c.button(capsule({30 + playWidth, y, playWidth, actionHeight}), model.subscribe.label, model.subscribe.action,
                 false, model.subscribe.selected);
        c.endGlassSurface();
    }
    if (options) {
        c.button(capsule({305, y, 68, actionHeight}), model.options.label, model.options.action,
                 false, model.options.selected);
        c.endGlassSurface();
    }
    y += actionHeight + (c.glass() ? 12. : 10.);
    if (model.options.selected) {
        for (const auto &choice : {model.returnToPlayback, model.rename, model.source, model.remove}) {
            if (!choice.action.isEmpty()) {
                if (c.glass()) {
                    c.button(capsule({20, y, 353, 44}), choice.label, choice.action);
                    c.endGlassSurface();
                    y += 52;
                } else {
                    c.text(choice.label, 24, y + 10, 15, 345, "regular", c.ink);
                    c.hit({20, y, 353, 44}, choice.action, choice.label);
                    y += 44;
                }
            }
        }
    }
    if (!model.quote.isEmpty() && model.quote != "暂无简介" &&
        (!c.glass() || !options || model.options.selected)) {
        y = c.paragraph(model.quote, 20, y + 4, 13, 353, c.muted, "regular",
                        model.options.selected ? 0 : 2) + 12;
    }
    if (c.glass()) {
        y += 12;
        const auto bounds = c.textBounds("曲目", 19, 170, "bold");
        c.text("曲目", 20, y + 26 - bounds.center().y(), 19, 170, "bold");
    } else {
        c.fill({20, y + 4, 353, 1}, c.line);
        c.text("曲目目录", 20, y + 17, 17, 170, "demibold");
    }
    if (!model.search.action.isEmpty()) {
        capsule({237, y + 4, 136, 44}, true);
        c.icon("search", 249, y + 16, 20, c.ink);
        c.hit({237, y + 4, 44, 44}, model.search.action, model.search.label);
        const auto sortWidth = c.measure(model.sort.label, 14, "demibold");
        c.icon("sort", 327 - (26 + sortWidth) / 2., y + 16, 20, c.ink);
        c.centered(model.sort.label, 340, y + 26, 14, "demibold");
        c.endGlassSurface();
        c.hit({281, y + 4, 92, 44}, model.sort.action, "排序方式，" + model.sort.label);
    }
    y += c.glass() ? 60 : 52;
    m_collectionSummaryHeight = y + m_scroll - top;
    return y;
}

// 歌手和文件夹保留档案信息，歌手可在歌曲与发行专辑之间切换。
double ResponsiveHudLayout::profileSummary(ResponsiveHudCanvas &c) {
    const auto &m = *m_collection;
    double y = 158 - m_scroll;
    cover(c, m.coverKey, {20, y + 4, 113, 113});
    const auto countLabel = c.glass() ? QStringLiteral("%1 首歌曲").arg(m.totalCount)
                                 : m.kind.toUpper() + " / " + QString::number(m.totalCount) + " TRACKS";
    c.text(countLabel, 150, y + 6, c.glass() ? 12 : 8, 223, "regular", c.muted);
    c.paragraph(m.title, 150, y + 29, 20, c.glass() ? 223 : 145, {}, "demibold", 2, 1.2);
    const bool showPlayAll = !m.playAll.action.isEmpty();
    if (showPlayAll && !c.glass()) {
        const auto color = m.playAll.enabled ? c.ink : c.muted;
        const auto label = m.playAll.enabled ? QStringLiteral("播放全部") : m.playAll.label;
        c.icon("play", 310, y + 30, 14, color);
        c.text(label, 328, y + 32, 9, 45, "regular", color);
        if (m.playAll.enabled) {
            c.hit({302, y + 19, 71, 44}, m.playAll.action, label);
        }
    }
    c.text(m.artist, 150, y + 92, 11, 223, "regular", c.muted);
    y += 141;
    if (showPlayAll) {
        if (c.glass()) {
            c.actionButton({20, y, 172, 44}, "play", m.playAll.label, m.playAll.action, true, false,
                           m.playAll.enabled);
        } else if (m.playAll.enabled) {
            c.button({20, y, 172, 44}, m.playAll.label, m.playAll.action, true);
        } else {
            c.actionButton({20, y, 172, 44}, "play", m.playAll.label, m.playAll.action, true, false, false);
        }
    }
    double secondaryX = showPlayAll ? 201. : 20.;
    if (!m.returnToPlayback.action.isEmpty()) {
        c.button({secondaryX, y, 172, 44}, m.returnToPlayback.label, m.returnToPlayback.action);
        if (showPlayAll) {
            y += 56;
            secondaryX = 20.;
        } else {
            secondaryX = 201.;
        }
    }
    if (!m.subscribe.action.isEmpty()) {
        c.button({secondaryX, y, 172, 44}, m.subscribe.label, m.subscribe.action, false, m.subscribe.selected);
    } else {
        c.button({secondaryX, y, 172, 44}, "查看队列", "player:open");
    }
    y += 61;
    c.fill({20, y, 353, .6}, c.line);
    y += 13;
    for (const auto &fact : m.facts) {
        c.text(fact.label, 20, y, 8, 353, "regular", c.muted);
        c.text(fact.value, 20, y + 18, 12, 353);
        y += 43;
    }
    y = c.paragraph(m.quote, 20, y, 12, 353, c.muted) + 14;
    c.fill({20, y, 353, .6}, c.line);
    y += 17;
    auto tools = m.tabs;
    if (!m.source.action.isEmpty()) {
        tools.append(m.source);
    }
    for (int i = 0; i < tools.size(); ++i) {
        c.chip({20 + (i % 3) * 120., y + (i / 3) * 44., 113, 36}, tools[i].label, tools[i].action,
               tools[i].selected);
    }
    y += ((tools.size() + 2) / 3) * 44 + 10;
    c.section(y, m.kind == "artist" ? "热门曲目" : "曲目目录", "TRACK INDEX");
    y += 38;
    return y;
}

double ResponsiveHudLayout::collectionRows(ResponsiveHudCanvas &c, double y) {
    const auto &m = *m_collection;
    const int count = m.rowAt ? m.loadedCount : int(m.rows.size());
    const bool glassCollection = c.glass() && MusicData::isTrackCollection(m.kind);
    const double stride = glassCollection ? 72. : 68.;
    const auto [first, last] = c.visibleRows(y, stride, count);
    const auto &drag = m.reorder;
    if (m.selecting) {
        // 热区固定在逻辑槽位上，邻居让位时不会改变指尖对应的目标行。
        for (int index = first; index < last; ++index) {
            const auto row = m.rowAt(index);
            const double top = y + index * stride;
            c.hit({20, top, row.grip.isEmpty() ? 353. : 305., stride}, row.action, row.label);
            if (!row.grip.isEmpty()) {
                c.hit({325, top, 48, stride}, row.grip, "置顶 " + row.title);
            }
        }
    }
    for (const auto &place : drag.placements(first, last, y, stride, c.unit)) {
        const auto row = m.rowAt ? m.rowAt(place.index) : m.rows[place.index];
        const auto image = m.image ? m.image(row.image) : row.image;
        const auto top = place.top;
        if (!m.selecting && !glassCollection) {
            c.row(top, row.title, row.artist, row.stamp, row.action, row.number, row.current, {}, {},
                  image, !row.image.isEmpty(), row.titleNote);
            continue;
        }
        const QRectF highlight = glassCollection ? QRectF(12, top + 3, 369, 66) : QRectF(16, top, 361, 66);
        if (place.floating) {
            c.save();
            CollectionDetailCard::appendLift(c.commands, highlight, drag, m.dark, c.glass());
        } else if (glassCollection && (m.selecting ? row.checked : row.current)) {
            c.fillSurface(highlight, c.raised, HudUi::Shape::Selection);
        } else if (!glassCollection && row.checked) {
            c.trackSelection(top, 66);
        }
        const double center = top + stride / 2.;
        const QRectF artwork{20, center - 22, 44, 44};
        cover(c, image, artwork);
        if (image.isEmpty()) {
            CollectionDetailCard::appendRecordCover(c.commands, artwork, c.glass());
        }
        if (m.selecting) {
            CollectionDetailCard::appendSelectionMark(c.commands, artwork, c.glass(), row.checked);
        }
        const bool group = place.floating && drag.count > 1;
        const double left = glassCollection ? 76. : 74.;
        const double width = group ? 190. : 317. - left;
        const auto note = m.selecting ? QString() : row.titleNote;
        const double noteSpace = note.isEmpty() ? 0. : c.measure(note, 11) + 4.;
        c.text(row.title, left, center - 24, 16, width - noteSpace, "demibold",
               !m.selecting && row.current ? c.amber : c.ink);
        if (!note.isEmpty()) {
            const auto bounds = c.textBounds(row.title, 16, width - noteSpace, "demibold");
            c.text(note, left + bounds.right() + 4, center - 21, 11, noteSpace,
                   "regular", c.amber);
        }
        c.text(row.artist, left, center + 2, 13, width, "regular", c.muted);
        if (!m.selecting) {
            c.rightText(row.stamp, 373, center - 9, 12, "regular", c.muted);
            c.hit({20, top, 353, stride}, row.action, row.label);
        } else if (group) {
            c.rightText(QStringLiteral("%1 首").arg(drag.count), 322, center - 10, 13, "demibold", c.ink);
        }
        if (!row.grip.isEmpty()) {
            for (int line = -1; line <= 1; ++line) {
                c.fill({339, center - 1 + line * 5, 20, 2}, c.muted);
            }
        }
        if (place.floating) {
            c.restore();
        }
    }
    y += count * stride;
    if (count == 0) {
        y = c.paragraph(m.emptyMessage, 20, y, 14, 353, c.muted) + 20;
    }
    if (!m.more.action.isEmpty()) {
        c.button({20, y, 353, 44}, m.more.label, m.more.action);
        y += 56;
    }
    return y + m_scroll + 20;
}
double ResponsiveHudLayout::discover(ResponsiveHudCanvas &c) {
    const auto &m = *m_discover;
    // 发现页使用规范中的精确语义色；其它移动页继续沿用各自原有主题值。
    const bool dark = c.glass() || m.dark;
    const QJsonArray panel = dark ? c.surface : QJsonArray{248. / 255., 247. / 255., 238. / 255., 1.};
    const QJsonArray secondary = dark ? c.raised : QJsonArray{229. / 255., 231. / 255., 218. / 255., 1.};
    const QJsonArray ink = dark ? c.ink : QJsonArray{34. / 255., 42. / 255., 37. / 255., 1.};
    const QJsonArray muted = dark ? c.muted : QJsonArray{98. / 255., 107. / 255., 96. / 255., 1.};
    const QJsonArray line = dark ? c.line : QJsonArray{204. / 255., 206. / 255., 192. / 255., 1.};
    const QJsonArray errorText = dark ? c.amber : QJsonArray{153. / 255., 67. / 255., 32. / 255., 1.};
    auto separator = ink;
    separator[3] = .3;
    const QRectF hitClip{0, 130, 393, std::max(0., c.interactionBottom() - 130)};
    // 玻璃主题的横向内容延伸到屏幕边缘，首尾静止时仍与标题对齐。
    const QRectF railViewport{c.glass() ? 0. : 20., 130, c.glass() ? 393. : 353.,
                              std::max(0., c.contentBottom - 130)};
    m_discoverSwipeZones = {};

    const auto zone = [&](const QString &group, const QRectF &rect) {
        const auto visible = rect.intersected(hitClip);
        if (visible.width() >= 8 && visible.height() >= 8) {
            m_discoverSwipeZones.append(QJsonObject{{"group", group},
                                                    {"x", visible.x() * c.unit},
                                                    {"y", visible.y() * c.unit},
                                                    {"width", visible.width() * c.unit},
                                                    {"height", visible.height() * c.unit}});
        }
    };
    const auto visibleHit = [&](const QRectF &rect, const QRectF &clip, const QString &action,
                                const QString &name) {
        const auto target = rect.intersected(clip).intersected(hitClip);
        if (target.width() >= 8 && target.height() >= 8) {
            c.hit(target, action, name);
        }
    };
    const auto horizontal = [&](const QString &group) -> double & { return m_discoverHorizontal[group]; };
    const auto setMaximum = [&](const QString &group, double value) {
        m_discoverHorizontalMaximum[group] = std::max(0., value);
        horizontal(group) = std::clamp(horizontal(group), 0., m_discoverHorizontalMaximum[group]);
    };
    const auto kindName = [](const QString &kind) {
        if (kind == "album") {
            return QStringLiteral("ALBUM / 专辑");
        }
        if (kind == "artist") {
            return QStringLiteral("ARTIST / 歌手");
        }
        if (kind == "song") {
            return QStringLiteral("TRACK / 歌曲");
        }
        return QStringLiteral("PLAYLIST / 歌单");
    };
    const auto drawCover = [&](const DiscoverMusicCard::Entry &entry, const QRectF &frame,
                               double radius = 0.) {
        if (c.glass()) {
            c.roundedFill(frame, radius, secondary);
            if (entry.image.isEmpty()) {
                const double size = std::min(32., frame.width() * .45);
                c.icon("music-note-list", frame.center().x() - size / 2., frame.center().y() - size / 2.,
                       size, muted);
            } else {
                c.roundedImage(entry.image, frame, radius, true);
            }
            return;
        }
        c.fillSurface(frame, secondary);
        if (!entry.image.isEmpty()) {
            c.save();
            c.clip(frame);
            const double aspect = std::max(0.1, entry.imageAspect);
            const double target = frame.width() / std::max(1., frame.height());
            QRectF image = frame;
            if (aspect > target) {
                image.setWidth(frame.height() * aspect);
            } else {
                image.setHeight(frame.width() / aspect);
            }
            image.moveCenter(frame.center());
            c.image(entry.image, image);
            c.restore();
        } else {
            c.text(kindName(entry.kind), frame.x() + 12, frame.y() + 12, 8, frame.width() - 24, "regular",
                   muted);
            c.text(MusicData::pad(entry.index + 1), frame.x() + 12, frame.bottom() - 34, 22,
                   frame.width() - 24, "light", muted);
        }
    };
    const auto sectionTitle = [&](double atY, const QString &title, const QString &english) {
        if (c.glass()) {
            c.text(title, 20, atY, 20, 353, "bold", ink);
            return;
        }
        c.text(title, 20, atY + 8, 17, 210, "demibold", ink);
        c.rightText(english, 373, atY + 10, 8, "regular", muted);
        c.fill({20, atY + 30, 353, .8}, line);
    };
    const auto wrapTitle = [&](const DiscoverMusicCard::Entry &entry, double x, double top, double width,
                               double size, int maximum) {
        const auto lines = c.wrap(entry.title, width, size, "demibold");
        for (int index = 0; index < std::min(maximum, int(lines.size())); ++index) {
            QString value = lines.at(index);
            if (index == maximum - 1 && lines.size() > maximum) {
                value += "…";
            }
            c.text(value, x, top + index * (size + 5.), size, width, "demibold", ink);
        }
    };

    double y = 130 - m_scroll;
    for (const auto &section : m.sections) {
        const auto rail = discoverRail(section, c.glass());
        if (rail.heading > 0.) {
            sectionTitle(y, section.title, section.english);
        }
        y += rail.heading;
        if (section.entries.isEmpty()) {
            const auto status = section.loading            ? QStringLiteral("正在读取…")
                                : section.status.isEmpty() ? QStringLiteral("暂无内容")
                                                           : section.status;
            const bool failed = section.failed && !section.loading;
            if (!c.glass()) {
                c.fillSurface({20, y, 353, 52}, panel);
                c.fill({20, y, 3, 52}, failed ? errorText : secondary);
            }
            c.text(status, c.glass() ? 20 : 32, y + 18, c.glass() ? 14 : 11, failed ? 260 : 325, "regular", muted);
            if (failed) {
                c.rightText(QStringLiteral("重试 ↗"), 365, y + 17, 10, "demibold", errorText);
                c.hit({301, y + 4, 72, 44}, "discover:section-retry:" + section.source,
                      QStringLiteral("重新读取") + section.title);
            }
            setMaximum(section.id, 0.);
            y += rail.height + rail.gap;
            continue;
        }

        const int count = int(section.entries.size());
        setMaximum(section.id, rail.maximum(count));
        const double offset = horizontal(section.id);
        const double rowHeight = rail.height / rail.rows;
        const QRectF clip{railViewport.left(), y, railViewport.width(), rail.height};
        c.save();
        c.clip(railViewport);
        for (int position = 0; position < count; ++position) {
            const auto &entry = section.entries.at(position);
            const double x = 20. + (position / rail.rows) * rail.stride() - offset;
            const double top = y + (position % rail.rows) * rowHeight;
            const QRectF card{x, top, rail.width, rowHeight};
            if (!card.intersects(railViewport)) {
                continue;
            }
            const auto artist = entry.artist == "暂无创建者" ? QString() : entry.artist.trimmed();
            if (rail.style == DiscoverRail::Personal) {
                constexpr double radius = 14.;
                drawCover(entry, card, radius);
                // 渐变只覆盖封面下部，标题和推荐来源始终落在深色区。
                c.commands.append(QJsonArray{"vertical-mask", QJsonArray{0., 0., 0., .82},
                                             x, card.bottom() - 146., rail.width, 146., 86., radius});
                const double width = rail.width - 28.;
                const auto lines = c.wrap(entry.title, width, 18., "bold");
                const double bottom = card.bottom() - (artist.isEmpty() ? 15. : 36.);
                const double titleTop = bottom - std::min(2, int(lines.size())) * 23.;
                c.paragraph(entry.title, x + 14., titleTop, 18., width, {1., 1., 1., 1.},
                            "bold", 2, 23. / 18.);
                c.text(artist, x + 14., card.bottom() - 30., 13., width, "regular", ink);
            } else if (rail.style == DiscoverRail::Spotlight) {
                c.text(section.title, x, top, 12., rail.width, "demibold", muted);
                c.text(entry.title, x, top + 16., 18., rail.width, "demibold", ink);
                c.text(artist, x, top + 38., 15., rail.width, "regular", muted);
                const double inset = artist.isEmpty() ? 45. : 63.;
                drawCover(entry, {x, top + inset, rail.width, rail.height - inset}, 14.);
            } else if (rail.style == DiscoverRail::Tracks) {
                drawCover(entry, {x, top + 4., 48., 48.}, 6.);
                const double width = rail.width - 64.;
                c.text(entry.title, x + 60., top + (artist.isEmpty() ? 17. : 7.), 16., width, "regular", ink);
                c.text(artist, x + 60., top + 29., 13., width, "regular", muted);
                if (position % rail.rows != rail.rows - 1 && position + 1 < count) {
                    c.fill({x + 60., card.bottom() - .5, width, .5}, line);
                }
            } else if (c.glass()) {
                const bool portrait = entry.kind == "artist";
                drawCover(entry, {x, top, rail.width, rail.width}, portrait ? rail.width / 2. : 8.);
                const double caption = top + rail.width + 6.;
                if (portrait) {
                    const auto bounds = c.textBounds(entry.title, 14., rail.width, "demibold");
                    c.text(entry.title, card.center().x() - bounds.center().x(), caption, 14., rail.width,
                           "demibold", ink);
                } else if (artist.isEmpty()) {
                    wrapTitle(entry, x, caption, rail.width, 14., 2);
                } else {
                    c.text(entry.title, x, caption, 14., rail.width, "demibold", ink);
                    c.text(artist, x, caption + 19., 13., rail.width, "regular", muted);
                }
            } else {
                const double coverHeight = rail.width;
                c.fillSurface(card, panel);
                c.border(card, line);
                drawCover(entry, {card.x(), card.y(), coverHeight, coverHeight});
                c.fill({card.x(), card.y() + coverHeight - .5, card.width(), 1.2}, separator);
                const double textWidth = card.width() - 24.;
                c.text(kindName(entry.kind), card.x() + 12, card.y() + coverHeight + 8, 8, textWidth, "regular",
                       muted);
                wrapTitle(entry, card.x() + 12, card.y() + coverHeight + 21, textWidth,
                          section.featured ? 14 : 12, 2);
                if (entry.kind != "playlist" && !entry.artist.isEmpty()) {
                    c.text(entry.artist, card.x() + 12, card.y() + coverHeight + (section.featured ? 55 : 53), 9,
                           textWidth, "regular", muted);
                }
            }
            const auto itemAction = "discover:item:" + entry.section + ":" + QString::number(entry.index);
            visibleHit(card, railViewport, itemAction, "打开 " + entry.title);
        }
        c.restore();
        zone(section.id, clip);
        y += rail.height + rail.gap;
    }
    return y + m_scroll + 20;
}

namespace {
void drawQualitySource(ResponsiveHudCanvas &c, const ResponsiveHudLayout::QualityModel &model, double top,
                       const QJsonArray &accent, const QJsonArray &muted, const QJsonArray &gold) {
    c.save();
    c.clip({22, top, 371, 146});
    c.fill({22, top, 371, 1}, c.glass() ? c.line : c.ink);
    c.ellipseOutline({172, top - 4, 282, 282}, c.line, .8);
    c.image(":/hud/quality-disc.png", {184, top + 11, 252, 252});
    c.commands.append(QJsonArray{"ellipse", accent, 22, top + 35, 6, 6});
    c.text("当前播放", 35, top + 30, 12, 115, "demibold");
    const double available = model.badge.isEmpty() ? 132. : 100.;
    const double natural = c.measure(model.actual, 36, "demibold");
    const double size = std::clamp(36. * available / std::max(1., natural), 16., 36.);
    c.text(model.actual, 22, top + 72 - size * .5, size, available, "demibold");
    const double labelWidth = std::min(available, c.measure(model.actual, size, "demibold"));
    c.text(model.badge, 32 + labelWidth, top + 72, 14, 25, "demibold", accent);
    c.text(model.caption, 22, top + 107, 10, 143, "demibold", muted);
    c.translate(0, top);
    c.commands.append(QJsonArray{"path", "M 157 78 H 215 L 248 45 H 273 M 313 1 V 23 M 307 8 H 319",
                                 .8, c.ink});
    c.commands.append(QJsonArray{"ellipse", gold, 269, 41, 8, 8});
    c.restore();
}
} // namespace

/** 顶部展示实际音源，列表只标记用户偏好，避免降级或试听时混淆两者。 */
double ResponsiveHudLayout::qualityPage(ResponsiveHudCanvas &c, const QJsonObject &source) {
    const bool dark = source["dark"].toBool();
    const bool glass = c.glass();
    const QJsonArray gold = glass ? c.amber : QJsonArray{.835, .639, .282, 1.};
    const auto accent = glass  ? c.amber
                        : dark ? QJsonArray{.93, .74, .41, 1.}
                               : QJsonArray{.50, .337, 0., 1.};
    const auto muted = glass  ? c.muted
                       : dark ? QJsonArray{.75, .79, .79, 1.}
                              : QJsonArray{.325, .36, .325, 1.};
    constexpr double rowHeight = 70.;
    const double listTop = 130. + 146. + (m_quality.systemManaged ? 130. : 57.);
    const double end = listTop + rowHeight * m_quality.options.size() + 48.;
    // 窗口变高或来源档位减少时，首帧就要回到新的可滚动范围内。
    m_scroll = std::min(m_scroll, std::max(0., end - c.interactionBottom()));
    const double top = 130. - m_scroll;
    drawQualitySource(c, m_quality, top, accent, muted, gold);

    const double panel = top + 146.;
    if (glass) {
        c.fill({0, panel, m_pageWidth, m_height - panel}, {.06, .10, .14, .57});
    }
    c.fill({22, panel, 349, 1}, glass ? c.line : c.ink);
    if (m_quality.systemManaged) {
        c.text("音质由系统管理", 22., panel + 18., 16., 190., "demibold");
        c.paragraph(QStringLiteral("如需更改，请前往“%1”。").arg(PlatformFeatures::MusicQualityPath), 22.,
                    panel + 49., 14., 349., muted);
        c.text("了解音质", 22., panel + 101., 15., 349., "demibold");
    } else {
        c.text("音质偏好", 22., panel + 20., 14., 140., "demibold");
    }
    const auto provider = source["providerName"].toString();
    const double providerWidth = std::min(200., c.measure(provider, 10, "demibold"));
    c.text(provider, 371 - providerWidth, panel + 22, 10, 200, "demibold", muted);
    const double firstTop = listTop - m_scroll;
    const auto [first, last] = c.visibleRows(firstTop, rowHeight, m_quality.options.size());
    for (int index = first; index < last; ++index) {
        const auto &option = m_quality.options.at(index);
        const double y = firstTop + rowHeight * index;
        if (m_quality.systemManaged) {
            // 规格是说明文字，去掉编号、单选圈和整行按钮式分隔。
            c.text(option.title, 22., y + 9., 15., 150., "demibold");
            c.text(option.caption + " · " + option.detail, 22., y + 34., 13., 349., "regular", muted);
            continue;
        }
        const bool selected = option.id == m_quality.selected;
        const bool prevSelected = index > 0 && m_quality.options.at(index - 1).id == m_quality.selected;
        const auto color = selected ? accent : c.ink;
        const auto secondary = selected ? accent : muted;
        if (!glass || (!selected && !prevSelected)) {
            c.fill({22, y, 349, .6}, c.line);
        }
        if (selected) {
            const auto tint =
                glass ? QJsonArray{110. / 255., 180. / 255., 1., .16} : QJsonArray{.835, .639, .282, .12};
            c.selection({12, y, 369, rowHeight}, tint, gold, 3);
            c.commands.append(QJsonArray{"ellipse", gold, 348, y + 25, 20, 20});
            c.save();
            c.translate(358, y + 35);
            const auto checkInk = glass ? QJsonArray{.098, .141, .204, 1.} : QJsonArray{.13, .16, .14, 1.};
            c.commands.append(QJsonArray{"path", "M -5 0 L -1 4 L 6 -4", 2., checkInk});
            c.restore();
        } else {
            c.ellipseOutline({350, y + 27, 16, 16}, muted);
        }
        const double titleTop = y + (option.detail.isEmpty() ? 24. : 13.);
        c.text(MusicData::pad(index + 1), 22, titleTop + 4, 11, 31, "regular", secondary);
        c.text(option.title, 56, titleTop, 17, 280, "demibold", color);
        const double captionX = 66. + c.measure(option.title, 17, "demibold");
        if (captionX + c.measure(option.caption, 9, "demibold") <= 336.) {
            c.text(option.caption, captionX, titleTop + 7, 9, 336. - captionX, "demibold", secondary);
        }
        c.text(option.detail, 56, y + 40, 12, 280, "regular", muted);
        c.hit({12, y, 369, rowHeight}, "quality:set:" + option.id,
              option.title + (selected ? "，已选择" : ""));
    }
    const double y = end - m_scroll - 48.;
    const bool lastSelected = !m_quality.systemManaged && !m_quality.options.isEmpty() &&
                              m_quality.options.last().id == m_quality.selected;
    if (!glass || !lastSelected) {
        c.fill({22, y, 349, .6}, c.line);
    }
    c.text(m_quality.systemManaged ? "超过 48 kHz 需外接数模转换器（DAC）。"
                                   : "可用音质取决于歌曲和平台权益，以实际播放为准。",
           22, y + 17, 12, 349, "regular", muted);
    return end;
}

/** 移动端本地音频缓存管理页：延续播放队列布局，支持查看大小、音质、上限步进与多选删除。 */
double ResponsiveHudLayout::audioCachePage(ResponsiveHudCanvas &c) {
    double y = 158 - m_scroll;
    c.fillSurface({20, y, 353, 102}, c.surface);
    if (!c.glass()) {
        c.border({20, y, 353, 102}, c.line);
        c.fill({20, y, 2, 102}, c.amber);
    }
    c.text(c.glass() ? QStringLiteral("本地缓存") : QStringLiteral("LOCAL AUDIO CACHE / 本地缓存"), 37,
           y + 14, 9, 319, "regular", c.muted);
    c.text(AudioCacheCard::formatBytes(m_audioCache.totalBytes) + "  /  " +
               AudioCacheCard::formatLimit(m_audioCache.limitMiB),
           37, y + 34, 18, 319, "demibold");
    c.fill({37, y + 64, 319, 2}, c.line);
    if (m_audioCache.limitMiB > 0 && m_audioCache.totalBytes > 0) {
        const double ratio = std::clamp(
            double(m_audioCache.totalBytes) / (double(m_audioCache.limitMiB) * 1024.0 * 1024.0), 0.0, 1.0);
        c.fill({37, y + 64, std::max(3.0, 319.0 * ratio), 2}, c.amber);
    } else if (m_audioCache.limitMiB < 0 && m_audioCache.totalBytes > 0) {
        c.fill({37, y + 64, 319, 2}, c.amber);
    }
    const QString summaryNote =
        m_audioCache.limitMiB == 0
            ? QStringLiteral("已关闭自动缓存 · 仍可管理已有缓存")
            : QStringLiteral("已缓存 %1 首 · 命中时优先本地离线播放").arg(m_audioCache.entries.size());
    c.text(summaryNote, 37, y + 74, 10, 319, "regular", c.muted);
    y += 120;

    // 缓存上限设置行：与设置页 Stepper 行保持一致，避免铺开占用多行空间。
    const QVector<qint64> limitSteps{0, 512, 1024, 2048, 4096, 8192, -1};
    auto effectiveOrder = [](qint64 limitMiB) {
        return limitMiB < 0 ? std::numeric_limits<qint64>::max() : limitMiB;
    };
    const qint64 currentOrder = effectiveOrder(m_audioCache.limitMiB);
    std::optional<qint64> prevLimit;
    std::optional<qint64> nextLimit;
    for (const qint64 step : limitSteps) {
        const qint64 stepOrder = effectiveOrder(step);
        if (stepOrder < currentOrder) {
            prevLimit = step;
        } else if (stepOrder > currentOrder && !nextLimit.has_value()) {
            nextLimit = step;
        }
    }
    c.text("缓存上限", 20, y + 19, 12, 170);
    c.text(AudioCacheCard::formatLimit(m_audioCache.limitMiB), 201, y + 19, 11, 70, "regular", c.muted);
    c.button({279, y + 4, 44, 44}, "−",
             prevLimit ? QStringLiteral("audio-cache:limit:%1").arg(*prevLimit) : QString());
    c.button({329, y + 4, 44, 44}, "+",
             nextLimit ? QStringLiteral("audio-cache:limit:%1").arg(*nextLimit) : QString());
    c.fill({20, y + 55, 353, .6}, c.line);
    y += 72;

    int selectedCount = 0;
    qint64 selectedBytes = 0;
    for (const auto &value : m_audioCache.entries) {
        const auto obj = value.toObject();
        if (m_audioCache.selectedKeys.contains(obj["cacheKey"].toString())) {
            ++selectedCount;
            selectedBytes += obj["sizeBytes"].toInteger();
        }
    }
    const bool allSelected = !m_audioCache.entries.isEmpty() && selectedCount == m_audioCache.entries.size();
    c.section(y, selectedCount > 0 ? QStringLiteral("已选 %1 首 · %2")
                                         .arg(selectedCount)
                                         .arg(AudioCacheCard::formatBytes(selectedBytes))
                                   : QStringLiteral("已缓存曲目  %1").arg(m_audioCache.entries.size()));
    if (!m_audioCache.entries.isEmpty()) {
        c.text(allSelected ? "取消" : "全选", 252, y + 4, 12, 48, "regular", c.muted);
        c.hit({242, y - 5, 58, 44}, "audio-cache:select-all", allSelected ? "取消全选" : "全选");
        c.text("清空缓存", 310, y + 4, 12, 63, "regular", c.muted);
        c.hit({300, y - 5, 73, 44}, "audio-cache:clear", "清空缓存");
    }
    y += 45;
    if (selectedCount > 0) {
        c.button({20, y, 110, 44}, allSelected ? "取消全选" : "全选", "audio-cache:select-all");
        c.button({138, y, 132, 44}, QStringLiteral("删除选中 (%1)").arg(selectedCount),
                 QStringLiteral("audio-cache:delete-selected"), true);
        c.button({278, y, 95, 44}, "清空", "audio-cache:clear");
        y += 56;
    }

    const auto [first, last] = c.visibleRows(y, 68, int(m_audioCache.entries.size()));
    for (int index = first; index < last; ++index) {
        const auto entry = m_audioCache.entries.at(index).toObject();
        const auto cacheKey = entry["cacheKey"].toString();
        const bool selected = m_audioCache.selectedKeys.contains(cacheKey);
        const double top = y + index * 68.;
        if (selected) {
            c.trackSelection(top, 68);
        }
        const auto coverUrl = entry["cover"].toString();
        const auto cover = m_audioCache.image ? m_audioCache.image(coverUrl) : coverUrl;
        const QRectF art(20, top + 12, 44, 44);
        if (c.glass()) {
            c.fillSurface(art, c.surface, HudUi::Shape::Artwork);
            c.roundedImage(cover, art, HudUi::Glass.corners.artwork, true);
        } else {
            c.fill(art, c.surface);
            c.image(cover, art);
            c.border(art, c.line);
        }
        if (selected) {
            const QRectF checkRect(48, top + 12, 16, 16);
            c.fillSurface(checkRect, c.ink);
            c.centered("✓", checkRect.center().x(), checkRect.center().y(), 10, "demibold", c.paper);
        }
        const auto provider = entry["provider"].toString();
        const auto qualityId = entry["quality"].toString();
        auto qualityName =
            m_audioCache.qualityLabel ? m_audioCache.qualityLabel(provider, qualityId) : qualityId;
        const auto fmt = entry["format"].toString().toUpper();
        if (!fmt.isEmpty() && !qualityName.contains(fmt, Qt::CaseInsensitive)) {
            qualityName += " · " + fmt;
        }
        const auto title = entry["title"].toString("未知曲目");
        const auto artist = entry["artist"].toString();
        const auto sizeText = AudioCacheCard::formatBytes(entry["sizeBytes"].toInteger());
        QStringList metaParts;
        if (!artist.isEmpty()) {
            metaParts.append(artist);
        }
        if (!qualityName.isEmpty()) {
            metaParts.append(qualityName);
        }
        metaParts.append(sizeText);
        c.text(title, 74, top + 12, 14, 248, "demibold");
        c.text(metaParts.join(QStringLiteral(" · ")), 74, top + 36, 11, 248, "regular", c.muted);
        c.icon("close", 342, top + 25, 16);
        c.hit({329, top + 12, 44, 44}, "audio-cache:delete:" + QString::number(index), "删除缓存 " + title);
        c.fill({20, top + 67, 353, .6}, c.line);
        c.hit({20, top, 305, 67}, "audio-cache:toggle:" + QString::number(index),
              (selected ? "取消选择 " : "选择 ") + title);
    }
    y += m_audioCache.entries.size() * 68.;
    if (m_audioCache.loading && m_audioCache.entries.isEmpty()) {
        c.text("正在读取本地音频缓存…", 20, y + 20, 15, 353);
        y += 60;
    } else if (!m_audioCache.available) {
        c.text("本地音频缓存暂不可用", 20, y + 20, 16, 353, "demibold");
        y = c.paragraph("请检查本地存储目录权限或重启后重试。", 20, y + 50, 12, 353, c.muted) + 20;
    } else if (m_audioCache.entries.isEmpty()) {
        c.text("暂无本地音频缓存", 20, y + 20, 16, 353, "demibold");
        y = c.paragraph("播放远程歌曲时会自动边下边播并缓存到本地。", 20, y + 50, 12, 353, c.muted) + 20;
    }
    if (!m_audioCache.status.isEmpty()) {
        y = c.paragraph(m_audioCache.status, 20, y + 12, 11, 353, c.muted) + 16;
    }
    return y + m_scroll + 24;
}
/** 竖屏插件页：市场与已安装分组排列，操作按钮保持 44 pt 触摸高度。 */
double ResponsiveHudLayout::pluginsPage(ResponsiveHudCanvas &c, const QJsonObject &s) {
    double y = 158 - m_scroll;
    auto muted = c.muted;
    const auto marketplace = s["pluginMarketplace"].toObject();
    const auto market = marketplace["plugins"].toArray();
    const auto installed = s["pluginInstalled"].toArray();
    terminalSection(c, y, "01", "插件市场", "MARKETPLACE");
    y += 26;
    if (s["pluginPackageAvailable"].toBool()) {
        c.button({20, y, 172, 44}, "导入插件包", "plugin:import-package");
        c.button({201, y, 172, 44}, "刷新", "plugin:refresh");
    } else {
        c.button({20, y, 353, 44}, "刷新市场", "plugin:refresh");
    }
    y += 56;
    const bool installing = marketplace["installing"].toBool();
    auto status = marketplace["status"].toString("尚未读取插件市场");
    if (installing) {
        status += "  " + QString::number(marketplace["installFilesDone"].toInt()) + "/" +
                  QString::number(marketplace["installFilesTotal"].toInt()) + "  " +
                  QString::number(marketplace["installSpeed"].toDouble() / (1024.0 * 1024.0), 'f', 1) +
                  " MB/s";
    }
    y = c.paragraph(status, 20, y, 10, 353, muted) + 8;
    const auto notice = marketplace["compatibilityNotice"].toString();
    if (!notice.isEmpty()) {
        y = c.paragraph(notice, 20, y, 10, 353, c.amber) + 8;
    }
    if (installing) {
        const auto progress = std::clamp(marketplace["installProgress"].toDouble(), 0., 1.);
        c.fill({20, y, 353, 3}, c.line);
        c.fill({20, y, 353 * progress, 3}, c.amber);
        y += 12;
    }
    if (market.isEmpty()) {
        c.fillSurface({20, y, 353, 92}, c.surface);
        c.text("暂无可用插件", 33, y + 16, 14, 327, "demibold");
        c.paragraph(marketplace["url"].toString().isEmpty() ? "设置 RHINE_PLUGIN_MARKETPLACE_URL 后刷新。"
                                                            : "市场索引为空，或当前网络不可用。",
                    33, y + 40, 10, 327, muted, "regular", 2);
        y += 104;
    }
    for (int index = 0; index < market.size(); ++index) {
        const auto value = market.at(index).toObject();
        const auto id = value["id"].toString();
        const auto version = value["version"].toString();
        const auto current = value["installedVersion"].toString();
        const auto canUpdate = value["updateAvailable"].toBool();
        const bool busy = installing && marketplace["installId"].toString() == id;
        if (busy) {
            c.fillSurface({20, y, 353, 78}, c.raised);
        }
        c.text(PluginPackage::badge(value) + value["name"].toString(id), 20, y + 10, 14, 225, "demibold");
        auto meta = id;
        if (!version.isEmpty()) {
            meta += " / 市场版本 " + version;
        }
        if (!current.isEmpty()) {
            meta += " / 已安装 " + current;
        }
        c.text(meta, 20, y + 32, 9, 230, "regular", canUpdate ? c.ink : muted);
        QString label = QStringLiteral("重新安装");
        if (busy) {
            label = QStringLiteral("安装中…");
        } else if (current.isEmpty()) {
            label = QStringLiteral("安装");
        } else if (canUpdate) {
            label = QStringLiteral("更新");
        }
        c.button({261, y + 10, 112, 40}, label, busy ? QString() : "plugin:market:" + id,
                 !busy && (current.isEmpty() || canUpdate));
        if (value["canLogin"].toBool()) {
            c.button({261, y + 56, 112, 40}, "账号登录", "music:login:" + id);
            y += 46;
        }
        c.fill({20, y + 76, 353, .6}, c.line);
        y += 78;
    }
    y += 12;
    terminalSection(c, y, "02", "已安装", "INSTALLED / " + QString::number(installed.size()));
    y += 26;
    if (installed.isEmpty()) {
        c.text("尚未安装插件", 20, y + 4, 14, 353, "demibold");
        c.paragraph("可从上方市场安装插件。", 20, y + 28, 10, 353, muted, "regular", 2);
        y += 76;
    }
    for (const auto &value : installed) {
        const auto entry = value.toObject();
        const auto id = entry["id"].toString();
        const bool enabled = entry["enabled"].toBool();
        const bool userInstalled = entry["userInstalled"].toBool();
        c.text(PluginPackage::badge(entry) + entry["name"].toString(id), 20, y + 10, 14, 250, "demibold");
        const auto state = enabled                                              ? QStringLiteral("已启用")
                           : entry["compatibilityProblem"].toString().isEmpty() ? QStringLiteral("已禁用")
                                                                                : QStringLiteral("暂停加载");
        c.rightText(state, 373, y + 10, 9, "regular", enabled ? c.ink : muted);
        c.fill({373 - c.measure(state, 9) - 11, y + 14, 5, 5}, enabled ? c.amber : muted);
        c.text(id + " / " + entry["version"].toString() + " / " + entry["publisher"].toString(), 20, y + 31,
               9, 340, "regular", muted);
        if (userInstalled) {
            c.button({20, y + 50, 111, 44}, "详情", "plugin:detail:" + id);
            c.button({131, y + 50, 111, 44}, "卸载", "plugin:uninstall:" + id);
            c.button({242, y + 50, 131, 44}, enabled ? "禁用" : "启用", "plugin:toggle:" + id);
        } else {
            c.button({20, y + 50, 172, 44}, "详情", "plugin:detail:" + id);
            c.button({201, y + 50, 172, 44}, enabled ? "禁用" : "启用", "plugin:toggle:" + id);
        }
        c.fill({20, y + 104, 353, .6}, c.line);
        y += 106;
    }
    auto footer = s["pluginMessage"].toString();
    if (footer.isEmpty()) {
        footer = QStringLiteral("插件下载到应用数据目录；禁用后不会加载。");
    }
    y = c.paragraph(footer, 20, y + 10, 10, 353, muted) + 20;
    return y + m_scroll + 20;
}

double ResponsiveHudLayout::pluginInstallPage(ResponsiveHudCanvas &c, const QJsonObject &s) {
    double y = 158 - m_scroll;
    const auto preview = s["pluginInstall"].toObject();
    const auto manifest = preview["manifest"].toObject();
    const auto id = manifest["id"].toString();
    const auto name = manifest["display"].toObject()["name"].toString(id);
    const QRectF artwork{20, y, 56, 56};
    if (preview["icon"].toString().isEmpty()) {
        c.fill(artwork, c.raised);
        c.centered(name.left(1), artwork.center().x(), y + 25, 18, "demibold");
    } else {
        c.roundedImage(preview["icon"].toString(), artwork, 8);
    }
    c.text(PluginPackage::badge(preview) + name, 88, y + 6, 20, 285, "demibold");
    c.text(id, 88, y + 36, 10, 285, "regular", c.muted);
    y += 77;
    for (const auto &line : s["pluginInstallLines"].toArray()) {
        y = c.paragraph(line.toString(), 20, y, 13, 353, c.ink, "regular", 4) + 13;
    }
    const bool official = preview["official"].toBool();
    const auto label = !official                          ? QStringLiteral("我了解风险，继续安装")
                       : preview["willEnable"].toBool() ? QStringLiteral("确认安装并启用")
                                                        : QStringLiteral("确认安装");
    if (official) {
        c.button({20, y + 6, 172, 44}, label, "plugin:confirm-install", true);
        c.button({201, y + 6, 172, 44}, "取消", "close-modal");
    } else {
        c.button({20, y + 6, 208, 44}, label, "plugin:confirm-install", true);
        c.button({237, y + 6, 136, 44}, "取消", "close-modal");
    }
    return y + m_scroll + 70;
}

/** 竖屏插件详情：字段两列对齐，窄屏上仍保留完整版本、来源与操作。 */
double ResponsiveHudLayout::pluginDetailPage(ResponsiveHudCanvas &c, const QJsonObject &s) {
    double y = 158 - m_scroll;
    auto muted = c.muted;
    const auto detail = s["pluginDetail"].toObject();
    if (detail.isEmpty()) {
        c.text("插件不可用", 20, y, 17, 353, "demibold");
        y = c.paragraph("该插件可能已被卸载，或市场索引已经更新。", 20, y + 30, 10, 353, muted) + 20;
        return y + m_scroll + 20;
    }
    const auto id = detail["id"].toString();
    const bool installed = detail["installed"].toBool();
    const bool enabled = detail["enabled"].toBool();
    const bool userInstalled = detail["userInstalled"].toBool();
    const auto name = detail["display"].toObject()["name"].toString(detail["name"].toString(id));
    y = c.paragraph(PluginPackage::badge(detail) + name, 20, y, 22, 353, {}, "demibold", 2, 1.2) + 8;
    c.text(id + " / " + detail["version"].toString(), 20, y, 10, 353, "regular", muted);
    y += 24;
    c.fill({20, y, 353, 1}, c.ink);
    y += 16;
    int capabilities = 0;
    const auto values = detail["capabilities"].toObject();
    for (auto it = values.begin(); it != values.end(); ++it) {
        capabilities += it.value().toBool() ? 1 : 0;
    }
    constexpr double colWidth = 169;
    const auto field = [&](const QString &label, const QString &value, double fx, double fy, double width) {
        c.text(c.glass() ? label.section(" / ", -1) : label, fx, fy, c.glass() ? 11 : 8, width,
               "regular", muted);
        c.text(value.isEmpty() ? QStringLiteral("—") : value, fx, fy + 16, 12, width);
    };
    field("PUBLISHER / 发布者", detail["publisher"].toString(), 20, y, colWidth);
    field("LICENSE / 许可证", detail["license"].toString(), 204, y, colWidth);
    y += 46;
    field("CAPABILITIES / 能力", QString::number(capabilities) + " 项", 20, y, colWidth);
    field("SOURCE / 来源", userInstalled ? QStringLiteral("用户安装") : QStringLiteral("内置"), 204, y,
          colWidth);
    y += 46;
    field("ENTRY / 入口", detail["entry"].toObject()["file"].toString(), 20, y, 353);
    y += 46;
    field("STATE / 状态",
          installed ? (enabled ? QStringLiteral("已安装 / 已启用") : QStringLiteral("已安装 / 已禁用"))
                    : QStringLiteral("未安装"),
          20, y, 353);
    y += 52;
    if (!detail["compatibilityProblem"].toString().isEmpty()) {
        y = c.paragraph(detail["compatibilityProblem"].toString(), 20, y, 12, 353, muted) + 12;
    }
    if (installed) {
        c.button({20, y, 172, 44}, enabled ? "禁用插件" : "启用插件", "plugin:toggle:" + id);
        c.button({201, y, 172, 44}, "回滚上一版本", "plugin:rollback:" + id);
        y += 56;
        if (detail["canLogin"].toBool()) {
            c.button({20, y, 353, 44}, "账号登录", "music:login:" + id);
            y += 56;
        }
        if (userInstalled) {
            c.button({20, y, 353, 44}, "卸载插件", "plugin:uninstall:" + id);
            y += 56;
        }
    } else {
        c.button({20, y, 353, 44}, "安装插件", "plugin:market:" + id, true);
        y += 56;
    }
    if (!s["pluginMessage"].toString().isEmpty()) {
        y = c.paragraph(s["pluginMessage"].toString(), 20, y + 8, 10, 353, muted) + 20;
    }
    return y + m_scroll + 20;
}

void ResponsiveHudLayout::savedHeader(ResponsiveHudCanvas &c, const QJsonObject &s) {
    const double top = savedViewportTop();
    const double travel = top - SavedCompactTop;
    const double collapsed = 1. - travel / SavedHeaderTravel;
    if (c.glass()) {
        c.commands.append(QJsonArray{"vertical-mask", QJsonArray{.25, .38, .57, .48},
                                     0., 0., m_pageWidth, top, -top});
    }

    // 始终只画一个标题和一行账号。收起时标题移入导航栏，账号在到达标题前淡出。
    c.rootTitle(QStringLiteral("我的"), 220., collapsed, m_reduced);

    const double settingsOffset = 66. * (1. - collapsed);
    const double profileOpacity = std::clamp(1. - collapsed * 2.5, 0., 1.);
    if (profileOpacity > 0.) {
        const auto provider = s["providerName"].toString();
        auto name = s["userName"].toString().trimmed();
        if (name.isEmpty()) {
            name = s["loggedIn"].toBool() ? provider : QStringLiteral("未登录");
        }
        const auto source = name == provider ? QStringLiteral("我的音乐") : provider;
        const double center = 88. + settingsOffset;
        c.save();
        c.alpha(profileOpacity);
        c.roundedImage("hud:profile-avatar", {20., center - 30., 60., 60.}, 30.);
        c.text(name, 94., center - 25., 20., 162., "demibold");
        c.text(source, 94., center + 6., 14., 162., "regular", c.muted);
        c.restore();
    }

    // 原生玻璃仅移动已有图层，避免滑动时逐帧重绘图标和文字。
    const QRectF settings{271., 65. + (c.appleGlass() ? 0. : settingsOffset), 102., 46.};
    if (c.appleGlass()) {
        c.beginGlassSurface(settings, 23.);
    } else if (c.glass()) {
        c.roundedFill(settings, 23., c.raised);
    } else {
        c.fill(settings, c.ink);
    }
    const auto contrast = c.glass() ? c.ink : c.paper;
    const double cy = settings.center().y();
    if (c.appleGlass()) {
        c.symbol("gearshape.fill", 300., cy, 18., "medium", contrast);
    } else {
        c.icon("settings", 290., cy - 10., 20., contrast);
    }
    c.centered("设置", 337., cy, 16., "demibold", contrast);
    if (c.appleGlass()) {
        c.endGlassSurface();
        c.glassSurfaces.last().offsetY = settingsOffset * c.unit;
    }
    const double touch = std::min(m_settingsTouchSize, 56.);
    const double inset = std::max(0., (touch - settings.height()) / 2.);
    c.hit(settings.translated(0., c.appleGlass() ? settingsOffset : 0.).adjusted(0., -inset, 0., inset),
          "settings", "设置");

    const bool albums = s["savedAlbums"].toBool();
    const QRectF tabs{20., (c.appleGlass() ? SavedCompactTop : top) - 49., 353., 40.};
    const double width = tabs.width() / 2.;
    const double x = tabIndicator("mine", tabs.left() + (albums ? width : 0.));
    if (c.glass()) {
        if (c.appleGlass()) {
            c.beginGlassSurface(tabs, 20.);
        } else {
            c.roundedFill(tabs, 20., c.raised);
        }
        c.roundedFill({x + 3., tabs.top() + 3., width - 6., 34.}, 17., {1., 1., 1., .20});
    } else {
        c.fill({20., tabs.bottom() - 1., 353., 1.}, c.line);
        c.fill({x, tabs.bottom() - 3., width, 3.}, c.amber);
    }
    for (int i = 0; i < 2; ++i) {
        const QRectF cell{tabs.x() + i * width, tabs.y(), width, tabs.height()};
        const bool selected = bool(i) == albums;
        const QString label = i ? "专辑" : "歌单";
        const auto count = s[i ? "albumCount" : "playlistCount"].toInt();
        c.centered(label + "  " + QString::number(count), cell.center().x(), cell.center().y(), 15.,
                   selected ? "demibold" : "regular", selected || c.glass() ? c.ink : c.muted);
        const double extra = (touch - cell.height()) / 2.;
        c.hit(cell.translated(0., c.appleGlass() ? travel : 0.).adjusted(0., -extra, 0., extra),
              i ? "mine:albums" : "mine:playlists", label);
    }
    if (c.appleGlass()) {
        c.endGlassSurface();
        c.glassSurfaces.last().offsetY = travel * c.unit;
    }
}

double ResponsiveHudLayout::library(ResponsiveHudCanvas &c, const QJsonObject &s) {
    double y = (s["modal"] == "search" ? 130 : 158) - m_scroll;
    const bool search = s["modal"] == "search";
    const auto columns = s["collectionLabels"].toArray();
    QVector<int> collections;
    for (int lane = 1; lane < columns.size(); ++lane) {
        if (columns.at(lane).isString()) {
            collections.append(lane);
        }
    }
    if (!search && m_savedOverview) {
        y = savedListTop();
        const int count = s["resultTotalCount"].toInt();
        for (const auto &entry : s["resultRows"].toArray()) {
            const auto item = entry.toObject();
            const double top = y + item["index"].toInt() * SavedRowHeight;
            const auto title = item["title"].toString();
            const auto image = item["image"].toString();
            const auto restore = item["restore"].toString();
            const auto key = item["target"].toString();
            const int total = item["trackCount"].toInt(-1);
            auto subtitle = item["artist"].toString();
            if (!restore.isEmpty()) {
                subtitle = QStringLiteral("已从资料库隐藏");
            } else if (total >= 0) {
                const auto tracks = QStringLiteral("%1 首").arg(total);
                subtitle = subtitle.isEmpty() || subtitle == tracks ? tracks : tracks + " · " + subtitle;
            } else if (subtitle.isEmpty()) {
                subtitle = item["kind"] == "album" ? "专辑" : item["kind"] == "folder" ? "文件夹" : "歌单";
            }
            const QRectF artwork{20., top + 9., 58., 58.};
            const double cy = top + SavedRowHeight / 2.;
            cover(c, image, artwork);
            if (image.isEmpty()) {
                const bool liked = item["liked"].toBool();
                const bool folder = item["kind"] == "folder";
                if (liked && c.glass()) {
                    c.roundedFill(artwork, 9., {.85, .14, .30, 1.});
                    c.commands.append(QJsonArray{"vertical-mask", QJsonArray{1., .44, .50, 1.},
                                                 artwork.x(), artwork.y(), 58., 58., -58., 9.});
                }
                const auto color = !liked ? c.muted : c.glass() ? QJsonArray{1., 1., 1., 1.} : c.amber;
                if (c.appleGlass()) {
                    const auto symbol = liked ? "heart.fill" : folder ? "folder.fill"
                                        : item["kind"] == "album" ? "opticaldisc" : "music.note.list";
                    c.symbol(symbol, artwork.center().x(), cy, 24., "medium", color);
                } else {
                    c.icon(liked ? "heart-filled" : folder ? "folder" : "music-note-list",
                           artwork.x() + 17., cy - 12., 24., color);
                }
            }
            const bool shortcut = c.appleGlass() && restore.isEmpty();
            const double actionLeft = shortcut ? 321. : 282.;
            const auto hide = item["hide"].toString();
            const double detailRight = hide.isEmpty() ? actionLeft : actionLeft - 58.;
            const double textWidth = detailRight - 98.;
            c.text(title, 91., top + 15., 17., textWidth, c.glass() ? "regular" : "demibold");
            c.text(subtitle, 91., top + 41., 14., textWidth, "regular", c.muted);
            if (item["index"].toInt() + 1 < count) {
                c.fill({91., top + SavedRowHeight - .5, 282., .5},
                       c.glass() ? QJsonArray{1., 1., 1., .15} : c.line);
            }
            const auto accent = c.glass() || s["dark"].toBool() ? c.amber : QJsonArray{.50, .337, 0., 1.};
            if (key.isEmpty() && restore.isEmpty()) {
                continue;
            }
            if (!hide.isEmpty()) {
                const QRectF button{detailRight + 1., cy - 28., 56., 56.};
                if (c.appleGlass()) {
                    c.symbol("eye.slash", button.center().x(), cy, 17., "regular", c.muted);
                } else {
                    c.centered("隐藏", button.center().x(), cy, 14., "regular", c.muted);
                }
                c.hit(button, hide, "从资料库隐藏：" + title);
            }
            if (shortcut) {
                c.roundedFill({337., cy - 18., 36., 36.}, 18., {1., 1., 1., .08});
                c.symbol("music.note.square.stack.fill", 355., cy, 18., "medium", accent);
            } else {
                c.centered(restore.isEmpty() ? "资料库" : "恢复", 322., cy, 14., "demibold", accent);
                c.icon("right", 352., cy - 9., 18., accent);
            }
            const QRectF action{actionLeft, cy - 28., 383. - actionLeft, 56.};
            if (!key.isEmpty()) {
                c.hit({12., top, detailRight - 12., SavedRowHeight}, "music:saved-detail:" + key,
                      "查看详情：" + title);
                c.hit(action, "music:saved-open:" + key, "在资料库打开：" + title);
            } else {
                c.hit(action, restore, "恢复到资料库：" + title);
            }
        }
        y += count * SavedRowHeight;
        if (!count || s["sourceLoading"].toBool()) {
            const auto empty = s["savedAlbums"].toBool() ? "暂无专辑" : "暂无歌单";
            c.centered(s["sourceLoading"].toBool() ? "正在载入…" : empty, 196.5, y + 44., 14., "regular",
                       c.muted);
            y += 88.;
        }
        y += 16.;
        bool hasArtists = false;
        for (const auto &tab : ProviderRegistry::instance().discoverTabs(s["provider"].toString())) {
            if (tab.toObject()["id"].toString() == "artists") {
                hasArtists = true;
                break;
            }
        }
        if (hasArtists) {
            c.indexRow(y, "收藏歌手", "ARTIST RECORDS", "mobile:artists", "user");
            y += 68;
        }
        if (s["canCreatePlaylist"].toBool()) {
            c.button({20, y, 353, 44}, "+ 创建歌单", "music:create-playlist");
            y += 60;
        }
        if (s["canImportPlaylists"].toBool()) {
            c.button({20, y, 353, 48}, "从其他音乐平台导入歌单", "music:apple-import-netease");
            y += 64;
        }
        return y + m_scroll + 20;
    }
    const auto entries = s["resultRows"].toArray();
    const int resultCount = s["resultTotalCount"].toInt(int(entries.size()));
    if (!search && s["musicCollection"].toInt() == 1) {
        c.text("PERSONAL ARCHIVE / " + QString::number(resultCount) + " TRACKS", 20, y, 9, 353, "regular",
               c.muted);
        y += 25;
        c.border({20, y, 353, 150}, c.line);
        c.text("COLLECTION / 收藏资料库", 32, y + 13, 8, 329, "regular", c.muted);
        c.text("喜欢的歌曲", 32, y + 108, 24, 329, "demibold");
        y += 167;
        c.button({20, y, 172, 44}, "▶ 播放全部", "mobile:play-liked", true);
        c.button({201, y, 172, 44}, "查看队列", "player:open");
        y += 63;
        if (s["showGrouping"].toBool()) {
            y = groupingStrip(c, s, y);
        }
        for (int index = 0; index < entries.size(); ++index) {
            auto entry = entries[index].toObject();
            const int row = entry["index"].toInt(index);
            auto value = entry["value"].toObject();
            c.row(y + row * 68., value["title"].toString(), value["artist"].toString(),
                  MusicData::time(value), entry["action"].toString(), MusicData::pad(row + 1), false,
                  {}, {}, value["image"].toString(), value["kind"] == "song");
        }
        y += resultCount * 68.;
        return y + m_scroll + 20;
    }
    const bool gallery = s["resultGallery"].toBool();
    if (gallery) {
        double x = 20;
        for (const int lane : collections) {
            if (lane == 1) {
                continue;
            }
            c.chip({x, y, 113, 36}, columns[lane].toString(),
                   "music:collection:" + QString::number(lane), s["musicCollection"].toInt() == lane);
            x += 120;
        }
        y += 53;
        for (int index = 0; index < entries.size(); ++index) {
            auto entry = entries[index].toObject();
            auto value = entry["value"].toObject();
            const int row = entry["index"].toInt(index);
            const double x = 20 + (row % 2) * 184.;
            const double top = y + (row / 2) * 224.;
            cover(c, value["image"].toString(), {x, top, 169, 169});
            c.text(value["title"].toString(), x, top + 179, 13, 104, "demibold");
            c.text(value["artist"].toString(), x, top + 201, 10, 169, "regular", c.muted);
            const auto toggle = entry["visibilityAction"].toString();
            const bool hidden = entry["hidden"].toBool();
            if (!toggle.isEmpty()) {
                c.button({x + 103, top + 5, 61, 40}, hidden ? "恢复" : "隐藏", toggle);
            }
            if (hidden) {
                c.text("已隐藏", x + 114, top + 180, 10, 55, "demibold", c.amber);
                continue;
            }
            if (toggle.isEmpty()) {
                c.hit({x, top, 169, 217}, entry["action"].toString(), value["title"].toString());
            } else {
                c.hit({x, top + 45, 169, 172}, entry["action"].toString(), value["title"].toString());
                c.hit({x, top, 103, 45}, entry["action"].toString(), value["title"].toString());
            }
            if (value["kind"] == "playlist") {
                c.text("▶ 全部", x + 114, top + 180, 9, 55);
                c.hit({x + 110, top + 169, 59, 44}, collectionPlayRoute(value), "播放全部");
            }
        }
        return y + m_scroll + ((resultCount + 1) / 2) * 224 + 20;
    }
    c.terminalSearchField({20, y, 353, 47});
    c.fieldUnclipped("input", {58, y, 277, 47});
    c.hit({329, y, 44, 47}, "mobile:search-submit", "检索");
    y += 54;
    const bool scopedPlaylistSearch = search && s["playlistSearchScoped"].toBool();
    const auto subject = s["playlistSearchSubject"].toString("歌单");
    if (scopedPlaylistSearch) {
        c.fillSurface({20, y, 353, 32}, c.surface);
        c.border({20, y, 353, 32}, c.line);
        if (!c.glass()) {
            c.fill({20, y, 3, 32}, c.amber);
        }
        c.text("TRACKS / " + subject + "内搜索", 32, y + 6, 8, 226, "regular", c.muted);
        c.text(s["playlistSearchTitle"].toString(), 32, y + 17, 10, 226, "demibold");
        QString scopeState = QStringLiteral("部分载入");
        if (s["playlistSearchLoading"].toBool()) {
            scopeState = QStringLiteral("读取中 ") + QString::number(s["playlistSearchLoaded"].toInt()) +
                         QStringLiteral(" / ") + QString::number(s["playlistSearchTotal"].toInt());
        } else if (s["playlistSearchComplete"].toBool()) {
            scopeState = "完整" + subject;
        }
        c.rightText(scopeState, 360, y + 12, 8, "regular", c.muted);
        y += 53;
    }
    const QStringList searchLabels{"歌曲", "歌手", "专辑", "歌单"};
    const QStringList searchKinds{"song", "artist", "album", "playlist"};
    const QVector<int> order = search ? QVector<int>{0, 3, 1, 2} : collections;
    int selectedType = 0;
    if (!scopedPlaylistSearch) {
        for (int i = 0; i < order.size(); ++i) {
            const int lane = order.at(i);
            const bool selected = search ? s["searchKind"] == searchKinds.at(i)
                                         : s["musicCollection"].toInt() == lane;
            if (selected) {
                selectedType = i;
            }
            indexTab(c, {20 + i * 90., y, 83, 44}, search ? searchLabels.at(i) : columns[lane].toString(),
                     (search ? "music:kind:" : "music:collection:") + QString::number(lane), selected);
        }
        if (!c.glass()) {
            c.fill({tabIndicator(search ? "search" : "collections", 20 + selectedType * 90.), y + 39, 76, 2},
                   c.amber);
        }
        y += 53;
    }
    if (s["showGrouping"].toBool()) {
        y = groupingStrip(c, s, y);
    }
    const bool searching =
        search && s[scopedPlaylistSearch ? "playlistSearchLoading" : "searchLoading"].toBool();
    terminalSection(c, y, "01", search ? "检索结果" : "音乐档案",
                    (searching ? QStringLiteral("SEARCHING / ") : QStringLiteral("INDEX / ")) +
                        QString::number(resultCount));
    y += 29;
    for (int i = 0; i < entries.size(); ++i) {
        auto entry = entries[i].toObject();
        auto value = entry["value"].toObject();
        const int row = entry["index"].toInt(i);
        c.row(y + row * 68., value["title"].toString(), value["artist"].toString(), MusicData::time(value),
              entry["action"].toString(), MusicData::pad(row + 1), false, {}, {},
              value["image"].toString(), !search && value["kind"] == "song");
    }
    y += resultCount * 68.;
    if (resultCount == 0) {
        c.fill({20, y + 8, 353, .6}, c.line);
        c.icon("search", 20, y + 30, 24, c.muted);
        const bool emptyQuery = s["query"].toString().trimmed().isEmpty();
        QString emptyTitle;
        QString emptyDetail;
        if (scopedPlaylistSearch) {
            if (s["playlistSearchLoading"].toBool()) {
                emptyTitle = "正在检索完整" + subject;
            } else if (emptyQuery) {
                emptyTitle = "搜索当前" + subject;
            } else {
                emptyTitle = QStringLiteral("没有匹配的歌曲");
            }
            emptyDetail = s["playlistSearchStatus"].toString(
                emptyQuery ? QStringLiteral("输入歌曲、歌手或专辑名称") : QStringLiteral("没有匹配的歌曲"));
        } else if (search && searching) {
            emptyTitle = QStringLiteral("正在检索音乐");
        } else if (emptyQuery) {
            emptyTitle = QStringLiteral("检索音乐档案");
            emptyDetail = QStringLiteral("输入歌曲、歌手、专辑或歌单名称");
        } else {
            emptyTitle = QStringLiteral("暂无匹配档案");
            emptyDetail = s[search ? "searchStatus" : "status"].toString();
        }
        c.text(emptyTitle, 60, y + 30, 16, 310, "demibold");
        y = c.paragraph(emptyDetail, 60, y + 60, 11, 308, c.muted) + 24;
        if (!search && !s["loggedIn"].toBool()) {
            c.button({20, y, 353, 44}, "登录音乐平台 →", "music:login");
            y += 60;
        }
    }
    return y + m_scroll + 20;
}
