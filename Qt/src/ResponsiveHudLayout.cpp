#include "AppBrand.h"
#include "ResponsiveHudLayout.h"
#include "PlaybackCapabilities.h"
#include "GlassPlayerBar.h"
#include "MusicData.h"
#include <algorithm>
#include <cmath>

QString ResponsiveHudLayout::trackCounter(int index, int total) {
    if (index < 0 || index >= total) {
        return {};
    }
    return MusicData::pad(index + 1) + " / " + MusicData::pad(total);
}

void ResponsiveHudLayout::resize(double stageWidth, double windowWidth, double trailingInset) {
    m_fields = {};
    m_song.reset();
    m_collection.reset();
    m_discover.reset();
    m_settings.reset();
    m_auxiliary.clear();
    if (!std::isfinite(stageWidth) || stageWidth <= 0) {
        return;
    }
    const bool next = stageWidth < 1080;
    if (next != m_compact) {
        m_menu = Menu::None;
        m_settingsDepth = -1;
        m_settingsTransitionStart = -1.;
        m_scrollCurve.reset();
        stopFlick();
        m_scroll = 0;
        m_scope.clear();
        m_queueDrag = {};
        m_pageOffsets.clear();
        m_discoverHorizontal.clear();
        m_discoverHorizontalMaximum.clear();
        m_discoverSwipeZones = {};
        m_discoverTabKey.clear();
    }
    m_compact = next;
    // 右侧系统列只在紧凑布局生效，且不能吞掉过半的舞台，避免异常值把内容挤成窄条。
    double reserved = 0.;
    if (m_compact && std::isfinite(trailingInset) && trailingInset > 0.) {
        reserved = std::min(trailingInset, stageWidth * .4);
    }
    m_unit = (stageWidth - reserved) / 393;
    m_pageWidth = stageWidth / m_unit;
    m_height = 1080 / m_unit;
    if (m_compact && std::isfinite(windowWidth) && windowWidth > 0) {
        // 设置行按设计坐标排版，热区下限按内容列的逻辑像素计算。
        const double columnWidth = windowWidth * (stageWidth - reserved) / stageWidth;
        m_settingsTouchSize = 44. * std::max(1., 393. / columnWidth);
    }
}
/** 先复位页面滚动，再构建可见模型，避免新页按上一页的偏移取错窗口。 */
void ResponsiveHudLayout::prepare(const QString &scope, bool home, bool appleGlass, double nativeBottomBarInset) {
    m_appleGlass = appleGlass;
    m_nativeBottomBarInset = appleGlass ? nativeBottomBarInset : 0.;
    if (scope == m_scope) {
        return;
    }
    // 首页列表滑过选中槽时会更新当前曲目，列表本身仍是同一个滚动目标。
    if (!home || !m_archiveActive) {
        m_scrollCurve.reset();
        stopFlick();
    }
    // 淡出中的列表沿用切换前的偏移，避免在内容还可见时跳到首行。
    m_previousListScroll = m_scroll;
    const auto previous = m_scope.section(':', 0, 0);
    if (previous == "mine" || previous == "discover" || previous == "search" || previous == "saved" ||
        (previous == "player" && scope.startsWith("queue-comments:"))) {
        m_pageOffsets.insert(previous, {m_scope, m_scroll});
    }
    m_scope = scope;
    m_scopeChanged = true;
    // 从播放页或队列回来时，恢复同一音源、同一账号的发现横向列表。
    if (scope.startsWith("discover:") && scope != m_discoverTabKey) {
        m_discoverHorizontal.clear();
        m_discoverHorizontalMaximum.clear();
        m_discoverTabKey = scope;
    }
    m_discoverSwipeZones = {};
    if (!home) {
        const auto destination = scope.section(':', 0, 0);
        const auto saved = m_pageOffsets.value(destination);
        const bool resumeQueue =
            destination == "player" && previous == "queue-comments" && scope == saved.scope;
        m_scroll = (destination != "player" || resumeQueue) && scope == saved.scope ? saved.scroll : 0.;
        if (resumeQueue) {
            // 从评论返回时只恢复队列视口，重新主动打开队列才定位到待播段。
            m_scopeChanged = false;
        }
    }
    m_menu = Menu::None;
    m_menuClosing = false;
}

double ResponsiveHudLayout::glassFooterHeight() const {
    return m_nativeBottomBarInset > 0. ? m_nativeBottomBarInset / m_unit : GlassFooterHeight;
}

QRectF ResponsiveHudLayout::searchArea() const {
    const auto footer = m_appleGlass ? glassFooterHeight() : BottomGestureInset + MiniPlayerNavigationHeight;
    return {20. * m_unit, 130. * m_unit, 353. * m_unit, std::max(0., m_height - footer - 130.) * m_unit};
}

void ResponsiveHudLayout::resetSearchScroll() {
    // 打开搜索时控制器已切换路由，布局仍持有离场页的滚动位置。
    if (!m_scope.startsWith("search:")) {
        return;
    }
    stopFlick();
    m_scroll = 0.;
}

void ResponsiveHudLayout::setSearchOffset(double offset) {
    if (!m_compact || m_unit <= 0. || !std::isfinite(offset)) {
        return;
    }
    stopFlick();
    m_scrollCurve.reset();
    m_scroll = std::clamp(offset / m_unit, 0., m_maximum);
}

void ResponsiveHudLayout::revealSearchRow(double top, double bottom, double viewportHeight) {
    stopFlick();
    const auto offset = searchOffset();
    const auto visible = std::clamp(offset, std::min(top, bottom - viewportHeight), top);
    m_scroll = std::clamp(visible / m_unit, 0., m_maximum);
}

void ResponsiveHudLayout::arrange(QJsonArray &commands, QJsonArray &hits, const QJsonObject &source,
                                  const QString &scope, Glyphs &glyphs,
                                  QVector<HudGlassSurface> *glassSurfaces) {
    const auto modal = source["modal"].toString();
    const bool qualityFromSettings = modal == "quality" && m_quality.fromSettings;
    if (!m_settings && !qualityFromSettings) {
        m_settingsDepth = -1;
        m_settingsTransitionStart = -1.;
    }
    if (glassSurfaces) {
        glassSurfaces->clear();
    }
    if (!m_compact) {
        return;
    }
    if (modal != "discover") {
        m_discoverSwipeZones = {};
    }
    const bool lyric = source["lyricsMode"].toBool() && modal.isEmpty();
    const bool inlineQueue = source["queueMode"].toBool() && modal.isEmpty();
    if (!inlineQueue) {
        m_queueDrag = {};
    }
    const double playerModeProgress = std::clamp(source["playerModeProgress"].toDouble(0.), 0., 1.);
    const bool songPage = m_song.has_value() && modal.isEmpty();
    const bool comments = source["commentsMode"].toBool() && modal.isEmpty();
    const bool inlineComments = comments && songPage;
    const bool viewer = source["viewer"].toBool();
    const bool lyricVisual = !viewer && (lyric || inlineQueue || inlineComments || playerModeProgress > .001);
    const bool home = modal.isEmpty() && source["mode"] == "archive" && !viewer && !lyric && !comments;
    const bool appleGlass = source["appleGlass"].toBool();
    const bool nativeTabs = appleGlass && source["nativeBottomBarInset"].isDouble();
    prepare(scope, home, appleGlass, source["nativeBottomBarInset"].toDouble());
    const bool newScope = m_scopeChanged;
    m_scopeChanged = false;
    // 收起动画的最后一帧先恢复真实按钮和标签，避免停播时残留菜单态或丢失原生玻璃。
    // 查看器不会绘制菜单，也不会推进关闭动画。
    const bool menuFinished = m_reduced || (m_menuStart >= 0. && m_time >= m_menuStart + MenuDuration);
    if (viewer || (m_menuClosing && menuFinished)) {
        m_menu = Menu::None;
        m_menuClosing = false;
    }
    const bool glassCase = source["glassCase"].toBool();
    ResponsiveHudCanvas c(glyphs, m_unit, m_height, source["dark"].toBool() || glassCase, glassCase,
                          appleGlass);
    QJsonObject sheetColors;
    if (lyricVisual && modal.isEmpty()) {
        // 歌词随封面取色，操作面板使用固定主题底色和与之配套的文字色。
        if (m_menu != Menu::None) {
            sheetColors = {{"ink", c.ink}, {"muted", c.muted}, {"line", c.line}, {"amber", c.amber}};
        }
        c.setForeground(source["lyricsColors"].toObject().value("top").toObject());
    }
    if (viewer) {
        c.header("封面查看", true);
        for (int index = 0; index < c.hits.size(); ++index) {
            auto hit = c.hits[index].toObject();
            if (hit["action"] == "close-modal") {
                hit["action"] = "viewer:close";
                c.hits[index] = hit;
            }
        }
        const bool frosted = source["viewerFrosted"].toBool();
        if (c.appleGlass()) {
            const double dockTop = m_height - GlassTabBottomInset - 118.;
            const QRectF dockRect(20., dockTop, 353., 118.);
            c.beginGlassSurface(dockRect, 28.);
            const auto glassOption = [&](double x, const QString &label, const QString &action, bool checked) {
                const QRectF rect(x, dockTop + 12., 160.5, 42.);
                if (checked) {
                    c.roundedFill(rect, 21., {1., 1., 1., .14});
                }
                const QJsonArray fg = checked ? c.amber : QJsonArray{.91, .94, .99, .78};
                c.centered(label, rect.center().x(), rect.center().y(), 14., checked ? "demibold" : "regular",
                           fg);
                const QString hitLabel =
                    label + (checked ? QStringLiteral("，已选中") : QStringLiteral("，未选中"));
                c.hit(rect, action, hitLabel);
            };
            const auto glassAction = [&](double x, const QString &label, const QString &action) {
                const QRectF rect(x, dockTop + 62., 160.5, 42.);
                c.roundedFill(rect, 21., {1., 1., 1., .08});
                c.centered(label, rect.center().x(), rect.center().y(), 13.5, "demibold",
                           {.97, .98, 1., .95});
                c.hit(rect, action, label);
            };
            glassOption(32., "清晰", "viewer:clear", !frosted);
            glassOption(200.5, "磨砂", "viewer:frosted", frosted);
            glassAction(32., "原始视角", "viewer:reset");
            glassAction(200.5, "封面正面", "music:cover-front");
            c.endGlassSurface();
            c.field("playerBounds", {0., dockTop, 393., m_height - dockTop});
        } else {
            auto wash = c.paper;
            wash[3] = .85;
            c.fill({0, m_height - 150, m_pageWidth, 150}, wash);
            const auto surfaceOption = [&](double x, const QString &label, const QString &action,
                                           bool checked) {
                const QRectF rect(x, m_height - 132, 172, 44);
                c.border(rect, c.ink);
                c.text(label, x + 14, rect.top() + 13, 15, 125, "demibold");
                if (checked) {
                    c.checkedCorner(c.commands, rect.right(), rect.top(), c.ink, c.paper);
                }
                c.hit(rect, action,
                      label + (checked ? QStringLiteral("，已选中") : QStringLiteral("，未选中")));
            };
            surfaceOption(20, "清晰", "viewer:clear", !frosted);
            surfaceOption(201, "磨砂", "viewer:frosted", frosted);
            c.button({20, m_height - 76, 172, 44}, "原始视角", "viewer:reset");
            c.button({201, m_height - 76, 172, 44}, "封面正面", "music:cover-front");
            c.field("playerBounds", {0, m_height - 150, 393, 150});
        }
        c.finish();
        m_fields = c.fields;
        commands = c.commands;
        hits = c.hits;
        if (glassSurfaces) {
            *glassSurfaces = std::move(c.glassSurfaces);
        }
        return;
    }
    m_lyricsPage = lyric;
    m_archiveActive = home;
    if (!home) {
        m_archiveListY = 0;
    }
    if (newScope) {
        m_followLyrics = true;
        m_lyricLastIndex = -1;
        m_lyricLineUpdates = 0;
        m_lyricTarget.reset();
        m_lyricCurve.reset();
        m_lyricScroll = 0;
    }
    const bool queuePage = modal == "player";
    const bool showPlaybackControls = queuePage ? !m_queue.tracks.isEmpty() : comments && m_player.hasTrack;
    const bool quality = modal == "quality";
    const double bottomInset = lyric ? 172. : MiniPlayerNavigationHeight;
    const double glassDockHeight = lyric ? ImmersiveGlassFooterHeight : glassFooterHeight();
    if (songPage) {
        c.contentBottom = m_height;
    } else if (quality && !qualityFromSettings) {
        c.contentBottom = m_height;
        c.setInteractionBottom(m_height - BottomGestureInset);
    } else if (queuePage || comments) {
        c.contentBottom = m_height - (!showPlaybackControls ? BottomGestureInset
                                      : appleGlass          ? ImmersiveGlassFooterHeight
                                                            : BottomGestureInset + 128.);
    } else if (appleGlass) {
        if (home) {
            c.contentBottom = m_height - glassDockHeight;
        } else {
            // 可滚动页面的可视裁剪延伸到窗口底边，让卡片与列表从悬浮液态玻璃胶囊下方透射滑过；
            // 触控与滚动终点仍停在悬浮控制层上方，保证尾行完整露在胶囊上方且不穿透点按。
            c.contentBottom = m_height;
            c.setInteractionBottom(m_height - glassDockHeight);
        }
    } else {
        c.contentBottom = m_height - BottomGestureInset - bottomInset;
    }
    if (m_scrollCurve) {
        if (m_time >= m_scrollCurve->start + m_scrollCurve->duration) {
            m_scroll = 0.;
            m_scrollCurve.reset();
        } else {
            m_scroll = std::clamp(m_scrollCurve->sample(m_time)[0], 0., m_maximum);
        }
    }
    const bool savedIndex = modal == "saved" && m_savedOverview;
    const bool terminalPage = modal == "discover" || modal == "search";
    const bool aggregateSearch = source["compactAggregateSearch"].toBool();

    // 歌词页由独立的 LyricsBackdrop 提供纸色底和色彩流动，HUD 不再整页盖住它。
    if (!home && !songPage && !lyric && !m_settings) {
        if ((savedIndex || modal == "discover" || modal == "audio-cache" || aggregateSearch || quality) &&
            !source["dark"].toBool() && !glassCase) {
            // 发现页浅色主题使用规范中的精确语义色，深色主题保留现有可读性配色。
            c.paper = {241. / 255., 240. / 255., 231. / 255., 1.};
            c.surface = {248. / 255., 247. / 255., 238. / 255., 1.};
            c.raised = {229. / 255., 231. / 255., 218. / 255., 1.};
            c.ink = {34. / 255., 42. / 255., 37. / 255., 1.};
            c.muted = {98. / 255., 107. / 255., 96. / 255., 1.};
            c.line = {204. / 255., 206. / 255., 192. / 255., 1.};
            c.amber = {213. / 255., 163. / 255., 72. / 255., 1.};
        }
        c.fill({0, 0, m_pageWidth, m_height}, c.paper);
    }
    QString title = modal == "player"           ? "播放队列"
                    : modal == "audio-cache"    ? "本地缓存"
                    : modal == "search"         ? "音乐检索"
                    : modal == "saved"          ? "我的音乐"
                    : modal == "discover"       ? "发现音乐"
                    : modal == "plugins"        ? "插件管理"
                    : modal == "plugin-detail"  ? "插件详情"
                    : modal == "plugin-install" ? "确认安装"
                    : lyric                     ? "歌词"
                    : comments                  ? "歌曲评论"
                    : m_song                    ? "歌曲档案"
                    : m_collection              ? (m_collection->kind == "album"    ? "专辑详情"
                                                   : m_collection->kind == "artist" ? "歌手档案"
                                                                                    : "歌单详情")
                                                : "音乐档案";
    const bool trackCollection = m_collection && modal.isEmpty() && MusicData::isTrackCollection(m_collection->kind);
    if (modal == "playlist-picker") {
        title = "收藏到歌单";
    } else if (modal == "confirm") {
        title = "操作确认";
    }
    if (modal == "saved" && !m_savedOverview) {
        title = source["collectionTitle"].toString("我的音乐");
    } else if (modal == "rehearsal-terms") {
        title = QStringLiteral("音乐工作室");
    }
    const bool scopedPlaylistSearch = modal == "search" && source["playlistSearchScoped"].toBool();
    const auto subject = source["playlistSearchSubject"].toString("歌单");
    if (scopedPlaylistSearch) {
        title = subject + "内搜索";
    }
    if (songPage) {
        m_songLayout = songLayout(glyphs);
    }
    const double infoTop = m_song ? m_songLayout.infoTop : TopSafeInset + 56.;
    const double lyricsTop = m_song ? m_songLayout.lyricsTop : infoTop + 56.;
    // 从设置页进入音质页时复用设置子页的横向滑入与透明度曲线，底栏保持固定。
    double qualitySlideRemaining = 0.;
    if (qualityFromSettings) {
        constexpr int depth = 2;
        if (m_reduced || m_settingsDepth < 0) {
            m_settingsTransitionStart = -1.;
        } else if (depth != m_settingsDepth) {
            m_settingsDirection = depth > m_settingsDepth ? 1. : -1.;
            m_settingsTransitionStart = m_time;
        }
        m_settingsDepth = depth;
        const double progress =
            std::clamp((m_time - m_settingsTransitionStart) / SettingsTransitionDuration, 0., 1.);
        qualitySlideRemaining = std::pow(1. - progress, 3);
    }
    const auto qualitySlideHitsStart = c.hits.size();
    if (qualitySlideRemaining > 0.) {
        c.save();
        c.alpha(1. - qualitySlideRemaining);
        c.translate(m_settingsDirection * 32. * qualitySlideRemaining, 0.);
    }
    if (songPage) {
        const auto counter = trackCounter(source["archiveIndex"].toInt(-1), source["archiveTotal"].toInt());
        const double centerY = TopSafeInset + 24.;
        const double touch = std::max(48., m_settingsTouchSize);
        const auto navigation = [&](double x, const QString &icon, const QString &action,
                                    const QString &label) {
            if (c.appleGlass()) {
                c.beginGlassSurface({x - 20., centerY - 20., 40., 40.}, 20.);
                c.symbol(icon == "back" ? "chevron.left" : "ellipsis", x, centerY, 17., "semibold", c.ink);
                c.endGlassSurface();
            } else {
                const double focus =
                    source["pressedSongAction"].toString() == action ? source["songPress"].toDouble() : 0.;
                const double size = 40. * (1. + (m_reduced ? 0. : focus * .04));
                auto tint = c.ink;
                tint[3] = (c.glass() ? .095 : .055) + focus * .12;
                c.roundedFill({x - size / 2., centerY - size / 2., size, size}, size / 2., tint);
                c.icon(icon, x - 12., centerY - 12., 24.);
            }
            c.hit({x - touch / 2., centerY - touch / 2., touch, touch}, action, label);
        };
        navigation(40., "back",
                   lyric            ? "player:lyrics-close"
                   : inlineComments ? "music:comments-close"
                                    : "back",
                   lyric ? "返回播放页面" : "返回");
        navigation(353., "more", "mobile:song-options",
                   lyric            ? "歌词操作"
                   : inlineQueue    ? "队列和歌曲操作"
                   : inlineComments ? "评论和歌曲操作"
                                    : "歌曲更多操作");
        c.centered("唱片档案", 196.5, centerY - (counter.isEmpty() ? 0. : 8.), 15., "demibold");
        if (!counter.isEmpty()) {
            c.centered(counter, 196.5, centerY + 11., 12., "demibold", c.muted);
        }
    } else if (lyric) {
        c.fillSurface({176, 64, 41, 4}, c.line);
        c.hit(c.glass() ? QRectF(160, 44, 73, 44) : QRectF(160, 60, 73, 20), "player:lyrics-close",
              "关闭歌词");
        const QRectF cover{20, infoTop, 56, 56};
        if (!m_player.cover.isEmpty()) {
            c.roundedImage(m_player.cover, cover, 10);
        } else {
            c.fillSurface(cover, c.raised);
            c.border(cover, c.line);
        }
        c.text(m_player.title, 88, infoTop + 4., 17, 260, "demibold");
        c.text(m_player.artist, 88, infoTop + 28., 11, 260, "regular", c.muted);
        c.icon("more", 352, infoTop + 12., 20);
        c.hit({340, infoTop, 44, 44}, "mobile:song-options", "歌曲更多操作");
    } else if (comments) {
        commentsHeader(c, source);
    } else if (queuePage) {
        c.icon("back", 19., 72., 24.);
        c.hit({8., 60., 48., 48.}, "close-modal", "返回");
        c.text("播放队列", 59., 70., 23., 101., "bold");
        const int total = int(m_queue.tracks.size());
        if (total > 0) {
            c.text(QString::number(total) + " 首", 162., 77., 13., 65., "regular", c.muted);
            const auto label = modeLabel(m_queue.mode);
            c.centered(label, 273., 84., 14., "demibold");
            c.commands.append(QJsonArray{"path", "M 310 82 L 314 86 L 318 82", 1.5, c.ink});
            c.hit({226., 60., 98., 48.}, "mobile:queue-modes", "播放模式，" + label);
            if (total > (m_queue.currentIndex >= 0 ? 1 : 0)) {
                c.icon("more", 340., 71., 26.);
                c.hit({327., 60., 52., 48.}, "mobile:queue-options", "队列操作");
            }
        }
        c.fill({20., PlaybackListTop - 1., 353., .6}, c.line);
    } else if (quality && c.glass()) {
        c.header("播放音质", true, false, false);
    } else if (quality) {
        c.icon("back", 22, 78, 22);
        c.hit({10, 64, 46, 50}, "close-modal", "返回");
        c.text(RHINE_HUD_BRAND " / AUDIO QUALITY", 57, 64, 9, 310, "demibold", c.muted);
        c.text("播放音质", 57, 81, 26, 310, "demibold");
    } else if (savedIndex) {
        savedHeader(c, source);
    } else if (terminalPage) {
        if (scopedPlaylistSearch) {
            const double center = c.glass() ? 66. + c.textBounds(title, 27., 300., "bold").center().y() : 76.;
            c.icon("back", 20, center - 10., 20);
            c.hit({10, c.glass() ? center - 22. : 55., 44, 44}, "close-modal", "返回" + subject);
        }
        if (modal == "discover") {
            c.terminalHeader(title, "01", "DISCOVER / 音乐观察");
        } else if (aggregateSearch) {
#ifndef Q_OS_IOS
            c.text(RHINE_HUD_BRAND, 23., 39., 11., 115., "demibold", c.muted);
#endif
            c.rootTitle(title, 185.);
            const auto provider = source["providerName"].toString();
            const auto width = std::min(155., c.measure(provider, 13., "regular"));
            c.text(provider, 373. - width, 78., 13., width + 1., "regular", c.muted);
        } else {
            const auto identifier = scopedPlaylistSearch
                                        ? "TRACK SEARCH / " + source["playlistSearchTitle"].toString()
                                        : "SEARCH / 档案检索";
            c.terminalHeader(title, "02", identifier, scopedPlaylistSearch ? 56. : 20.);
        }
    } else if (trackCollection) {
        collectionHeader(c, title);
    } else if (!home && !m_settings) {
        const bool fromSaved = source["savedDetail"].toBool() && modal.isEmpty();
        c.header(title, true, m_collection.has_value() && !fromSaved, !comments && !fromSaved);
    }
    if (modal == "saved" && !m_savedOverview) {
        for (int index = 0; index < c.hits.size(); ++index) {
            auto hit = c.hits[index].toObject();
            if (hit["action"] == "close-modal") {
                hit["action"] = "mobile:mine";
                c.hits[index] = hit;
            }
        }
    }
    if (modal == "quality" && qualityFromSettings) {
        for (int index = 0; index < c.hits.size(); ++index) {
            auto hit = c.hits[index].toObject();
            if (hit["action"] == "close-modal") {
                hit["action"] = "quality:back";
                c.hits[index] = hit;
            }
        }
    }
    if (modal == "audio-cache") {
        for (int index = 0; index < c.hits.size(); ++index) {
            auto hit = c.hits[index].toObject();
            if (hit["action"] == "close-modal") {
                hit["action"] = "audio-cache:back";
                c.hits[index] = hit;
            }
        }
    }
    if (!home && modal.isEmpty()) {
        // 详情返回现有资料库路由，不使用弹窗关闭动作。
        for (int i = 0; i < c.hits.size(); ++i) {
            auto h = c.hits[i].toObject();
            if (h["action"] == "close-modal") {
                h["action"] = lyric ? "player:lyrics-close" : comments ? "music:comments-close" : "back";
                c.hits[i] = h;
            }
        }
    }
    double end = c.contentBottom;
    if (home) {
        end = archive(c, source);
        m_maximum = std::max(0., end - c.contentBottom);
        m_scroll = std::clamp(m_scroll, 0., m_maximum);
    } else if (m_settings) {
        settings(c, source);
    } else {
        const auto searchViewport = source["compactSearchViewport"].toObject();
        const double contentTop = aggregateSearch ? searchViewport["y"].toDouble() / m_unit
                                  : (queuePage || (comments && !songPage)) ? PlaybackListTop
                                  : savedIndex                             ? savedViewportTop()
                                  : (terminalPage || quality)              ? 130
                                  : songPage        ? (lyricVisual ? 60. : m_songLayout.panelTop - 12.)
                                  : lyric           ? lyricsTop
                                  : trackCollection ? (glassCase && m_collection->selecting ? 148. : 136.)
                                                    : 158;
        c.beginContent(contentTop);
        if (quality) {
            end = qualityPage(c, source);
        } else if (queuePage) {
            end = queue(c, newScope, source);
        } else if (modal == "audio-cache") {
            end = audioCachePage(c);
        } else if (modal == "plugins") {
            end = pluginsPage(c, source);
        } else if (modal == "plugin-detail") {
            end = pluginDetailPage(c, source);
        } else if (modal == "plugin-install") {
            end = pluginInstallPage(c, source);
        } else if (aggregateSearch) {
            end = contentTop + source["searchContentHeight"].toDouble() / m_unit;
        } else if (modal == "search" || modal == "saved") {
            end = library(c, source);
        } else if (comments && !songPage) {
            end = commentsPage(c, source);
        } else if (m_discover && modal == "discover") {
            end = discover(c);
        } else if (m_song && modal.isEmpty()) {
            end = song(c, glyphs, source);
        } else if (m_collection && modal.isEmpty()) {
            if (trackCollection && m_collection->selecting && newScope && m_collectionSelecting) {
                m_scroll = m_collectionScroll;
            }
            const auto rowsTop = trackCollection ? collectionSummary(c) : profileSummary(c);
            end = collectionRows(c, rowsTop);
        } else {
            // 登录、确认等辅助弹层沿用其现有动作；主页面均有明确的设计版式。
            double y = 158 - m_scroll;
            for (const auto &entry : m_auxiliary) {
                if (!entry.field.isEmpty()) {
                    c.fillSurface({20, y, 353, 50}, c.surface);
                    c.border({20, y, 353, 50}, c.line);
                    c.field(entry.field, {20, y, 353, 50});
                    y += 62;
                } else if (!entry.action.isEmpty()) {
                    if (y + 44. >= contentTop && y < c.interactionBottom()) {
                        c.button({20, y, 353, 44}, entry.title, entry.action, entry.primary);
                    }
                    y += 54;
                } else if (!entry.image.isEmpty()) {
                    c.image(entry.image, {20, y, 180, 180});
                    y += 194;
                } else {
                    y = c.paragraph(entry.title, 20, y, 13, 353, c.muted) + 14;
                }
            }
            end = y + m_scroll + 20;
        }
        if (trackCollection && glassCase && !m_collection->selecting && c.interactionBottom() > contentTop) {
            // 原生底栏下保留少量封面色彩，普通底栏在裁剪边界前淡到页底色。
            const auto start = std::max(contentTop, c.interactionBottom() - 24.);
            auto shade = c.paper;
            shade[3] = appleGlass ? .93 : 1.;
            c.commands.append(QJsonArray{"vertical-mask", shade, 0, start, m_pageWidth, c.contentBottom - start,
                                         appleGlass ? 40. : 18.});
        }
        c.endContent();
        double scrollBottom = aggregateSearch ? contentTop + searchViewport["height"].toDouble() / m_unit
                                              : c.interactionBottom();
        // 同一时间只显示一个内嵌列表。队列止于进度条，评论延伸至底部功能栏。
        const double queueBlend = source["queueBlend"].toDouble();
        const double commentsBlend = source["commentsBlend"].toDouble(inlineComments ? 1. : 0.);
        const bool showingComments = commentsBlend > .5;
        if (songPage && inlineQueue && newScope) {
            m_locateCurrent = true;
        }
        if (songPage && (showingComments || queueBlend > .001) && playerModeProgress > .001) {
            const bool active = showingComments ? inlineComments : inlineQueue;
            const double bottom = showingComments
                                      ? m_songLayout.footerTop - 8.
                                      : c.fields["playerBounds"].toObject()["y"].toDouble() / m_unit;
            // 与歌词错开淡入淡出，避免两套文字在同一位置叠印。
            const double listBlend = showingComments
                                         ? 2. * commentsBlend - 1.
                                         : std::max(0., 2. * queueBlend - 1.) * (1. - 2. * commentsBlend);
            const double opacity = listBlend * std::clamp((playerModeProgress - .28) / .72, 0., 1.);
            const auto firstListHit = c.hits.size();
            const double previousBottom = c.contentBottom;
            // 玻璃轨道中心在手势区上沿下方 26 pt，队列距轨道保留与左右相同的 20 pt。
            c.setInteractionBottom(bottom);
            c.contentBottom = !showingComments && c.glass() ? bottom + 26. - 20. : bottom;
            c.save();
            c.setForeground(source["lyricsColors"].toObject()["lyrics"].toObject());
            c.alpha(opacity);
            c.translate(0., m_reduced ? 0. : 8. * (1. - opacity));
            const double top = showingComments ? commentsHeader(c, source) : queueModes(c, source, bottom);
            c.beginContent(top);
            const double oldScroll = m_scroll;
            if (!active) {
                m_scroll = m_previousListScroll;
            }
            const double listEnd = showingComments ? commentsPage(c, source) : upcomingQueue(c, source);
            c.endContent();
            c.restore();
            c.contentBottom = previousBottom;
            c.setInteractionBottom(previousBottom);
            if (active) {
                end = listEnd;
                scrollBottom = bottom;
                if (opacity > .5 && !blockingMenu()) {
                    c.field("compactScrollRect", {0., top, 393., std::max(0., bottom - top)});
                }
            } else {
                m_scroll = oldScroll;
            }
            if (!active || opacity <= .5) {
                while (c.hits.size() > firstListHit) {
                    c.hits.removeLast();
                }
                c.fields.remove("volume");
            }
        }
        if (inlineComments) {
            const double footer = m_songLayout.footerTop;
            c.field("playerBounds", {0., footer, 393., m_height - footer});
        }
        // 从评论返回队列时，前半段仍在绘制评论。等队列实际排版后，再用它的范围约束恢复的偏移。
        if (!(inlineQueue && showingComments)) {
            m_maximum = HudScroll::maximum(end, scrollBottom);
            m_scroll = std::clamp(m_scroll, 0., m_maximum);
        }
        if (trackCollection) {
            m_collectionScroll = m_scroll;
        } else if (modal.isEmpty()) {
            m_collectionSelecting = false;
            m_collectionSummaryHeight = 0.;
        }
        if (aggregateSearch) {
            c.field("compactScrollRect", {searchViewport["x"].toDouble() / m_unit, contentTop,
                searchViewport["width"].toDouble() / m_unit, searchViewport["height"].toDouble() / m_unit});
        } else if (!songPage) {
            c.field("compactScrollRect",
                    {0, contentTop, 393, std::max(0., c.interactionBottom() - contentTop)});
            if (savedIndex) {
                // MouseArea 用本地坐标计算增量，手势接收范围要独立于移动的列表裁剪框。
                c.field("savedGestureRect",
                        {0, TopSafeInset, 393, std::max(0., c.interactionBottom() - TopSafeInset)});
            }
        } else if (lyric && !blockingMenu() && playerModeProgress > .001) {
            const double bottom = c.fields.value("playerBounds").toObject().value("y").toDouble() / m_unit;
            c.field("compactScrollRect", {0, lyricsTop, 393, std::max(0., bottom - lyricsTop)});
        }
    }
    if (qualitySlideRemaining > 0.) {
        c.restore();
        // 横向滑入期间屏蔽未到位控件的命中，防止误触。
        while (c.hits.size() > qualitySlideHitsStart) {
            c.hits.removeLast();
        }
    }
    if (songPage) {
        if (!lyricVisual) {
            const double visibleTop = m_songLayout.panelTop;
            c.field("playerBounds", {0, visibleTop, 393, m_height - visibleTop});
        }
    } else if (queuePage || comments) {
        if (showPlaybackControls) {
            player(c, true, queuePage ? "player" : "comments", source["glassSeekFocus"].toDouble(), false);
        }
    } else if (!quality || qualityFromSettings) {
        QString activeTab;
        if (home) {
            activeTab = QStringLiteral("home");
        } else if (modal == "discover") {
            activeTab = QStringLiteral("discover");
        } else if (modal == "search") {
            activeTab = QStringLiteral("search");
        } else if (modal == "saved" || modal == "settings" || modal == "tuning" || qualityFromSettings ||
                   source["savedDetail"].toBool()) {
            activeTab = QStringLiteral("saved");
        }
        // 在加入共用播放器和导航栏前标记本页独有的原生按钮。
        if (trackCollection) {
            for (auto &surface : c.glassSurfaces) {
                surface.collectionControl = true;
            }
        }
        player(c, lyric, activeTab, source["glassSeekFocus"].toDouble(), nativeTabs,
               source["discoverAvailable"].toBool(true));
    }
    if (m_menu != Menu::None && (songPage || lyric || queuePage)) {
        if (!sheetColors.isEmpty() && blockingMenu()) {
            c.setForeground(sheetColors);
        }
        drawMenu(c, source, queuePage);
    }
    c.finish();
    m_fields = c.fields;
    commands = c.commands;
    hits = c.hits;
    if (glassSurfaces) {
        *glassSurfaces = std::move(c.glassSurfaces);
    }
}
void ResponsiveHudLayout::player(ResponsiveHudCanvas &c, bool immersive, const QString &active,
                                 double seekFocus, bool nativeTabs, bool discoverAvailable) {
    const bool queuePage = active == "player";
    if (c.appleGlass() && immersive) {
        constexpr double marginX = 20.;
        constexpr double barWidth = 393. - 2. * marginX;
        // 播放队列等沉浸页面使用单枚悬浮液态玻璃播控坞，进度条与圆角播控键与详情页一致。
        const double dockTop = m_height - GlassTabBottomInset - ImmersiveGlassHeight;
        const QRectF dockRect(marginX, dockTop, barWidth, ImmersiveGlassHeight);
        const double fraction =
            m_player.durationMs > 0 ? std::clamp(m_player.positionMs / m_player.durationMs, 0., 1.) : 0.;
        const bool canSeek = m_player.seekable && m_player.durationMs > 0;
        const double expansion = canSeek ? std::clamp(seekFocus, 0., 1.) : 0.;
        constexpr double restThickness = 3.5;
        constexpr double expandedThickness = 9.5;
        const double thickness = std::lerp(restThickness, expandedThickness, expansion);
        const double trackCenterY = dockTop + 22.;
        const QRectF track(38., trackCenterY - thickness / 2., 317., thickness);
        const auto clockText = [](double ms) {
            const qint64 seconds = qint64(std::max(0., ms) / 1000.);
            return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
        };

        c.beginGlassSurface(dockRect, 30.);
        c.roundedFill(track, thickness / 2., {1., 1., 1., .26});
        if (fraction > 0.) {
            c.save();
            c.clip({track.left(), track.top(), track.width() * fraction, track.height()});
            c.roundedFill(track, thickness / 2., {1., 1., 1., 1.});
            c.restore();
        }
        const double timeY = trackCenterY + expandedThickness / 2. + 6.;
        const QJsonArray timeColor{.92, .95, 1., std::lerp(.60, .96, expansion)};
        bool showPlaybackError = false;
#ifdef Q_OS_WIN
        showPlaybackError = m_player.failed && !m_player.status.isEmpty();
#endif
        if (showPlaybackError) {
            c.text(m_player.status, 38., timeY, 10., 317., "demibold", {.97, .98, 1., .92});
        } else {
            c.text(clockText(m_player.positionMs), 38., timeY, 10., 100., "demibold", timeColor);
            const QString remaining =
                m_player.durationMs > 0
                    ? QStringLiteral("−") + clockText(std::max(0., m_player.durationMs - m_player.positionMs))
                    : QStringLiteral("0:00");
            c.rightText(remaining, 355., timeY, 10., "demibold", timeColor);
        }
        const double cy = dockTop + 86.;
        if (m_player.favoriteProgressTime) {
            PlayerBar::appendFavoriteProgress(c.commands, {58., cy}, 20., c.likedColor(), *m_player.favoriteProgressTime);
        } else {
            c.icon(m_player.liked ? "heart-filled" : "heart", 48., cy - 10., 20.,
                   m_player.liked ? c.likedColor() : QJsonArray{.93, .96, 1., m_player.canLike ? .86 : .42});
        }
        GlassPlayerBar::appendSkipIcon(c.commands, {125., cy}, 18.5, -1., {.97, .98, 1., .96});
        GlassPlayerBar::appendPlayIcon(c.commands, {196.5, cy}, 29., m_player, {.97, .98, 1., 1.});
        GlassPlayerBar::appendSkipIcon(c.commands, {268., cy}, 18.5, 1., {.97, .98, 1., .96});
        if (!queuePage || m_currentOffscreen) {
            c.icon(queuePage ? "waveform" : "queue", 325., cy - 10., 20., c.amber);
        }
        c.endGlassSurface();

        if (canSeek) {
            c.field("seek", {38., trackCenterY - 16., 317., 32.});
        }
        if (m_player.canLike) {
            c.hit({36., cy - 24., 44., 48.}, "music:like-current", "喜欢");
        }
        c.hit({101., cy - 24., 48., 48.}, "player:prev", "上一首");
        c.hit({168., cy - 26., 57., 52.}, "player:toggle", m_player.playing ? "暂停" : "播放");
        c.hit({244., cy - 24., 48., 48.}, "player:next", "下一首");
        if (!queuePage || m_currentOffscreen) {
            c.hit({313., cy - 24., 44., 48.}, queuePage ? "mobile:locate-current" : "player:open",
                  queuePage ? "定位当前歌曲" : "队列");
        }
        c.field("playerBounds", {0., dockTop, 393., m_height - dockTop});
        return;
    }

    QStringList routesNav, titles, symbolsNav, captions;
    for (const auto &tab : hudGlassTabs) {
        const auto route = QLatin1String(tab.route);
        if (route == "discover" && !discoverAvailable) {
            continue;
        }
        routesNav.append(QString::fromLatin1(tab.route));
        titles.append(QString::fromUtf8(tab.title));
        symbolsNav.append(QString::fromLatin1(tab.symbol));
        if (route == "home") {
            captions.append("ARCHIVE");
        } else if (route == "discover") {
            captions.append("DISCOVER");
        } else if (route == "search") {
            captions.append("SEARCH");
        } else {
            captions.append("ME");
        }
    }
    if (nativeTabs && !immersive) {
        int activeIndex = -1;
        for (int index = 0; index < int(std::size(hudGlassTabs)); ++index) {
            if (active == QLatin1String(hudGlassTabs[index].route)) {
                activeIndex = index;
                break;
            }
        }
        const double footer = glassFooterHeight();
        c.field("playerBounds", {0., m_height - footer, 393., footer});
        c.glassSurfaces.append(HudGlassSurface{
            .tabBar =
                HudGlassTabBar{
                    .selectedIndex = activeIndex,
                    .title = m_player.title,
                    .subtitle = m_player.loading || m_player.failed ? m_player.status : m_player.artist,
                    .cover = m_player.cover,
                    .hasTrack = m_player.hasTrack,
                    .playing = m_player.playing,
                    .loading = m_player.loading,
                    .playPose = m_player.glassPlayPose,
                },
        });
        return;
    }

    if (c.appleGlass() && !immersive) {
        // macOS 竖屏复用与横屏一致的轻量 NSGlassEffectView + CALayer 管线，零布局错位且不随滚动折叠。
        constexpr double marginX = 20.;
        constexpr double barWidth = 393. - 2. * marginX;
        const double tabTop = m_height - GlassTabBottomInset - GlassTabHeight;
        const double miniTop = tabTop - GlassMiniGap - GlassMiniHeight;
        const QRectF miniRect(marginX, miniTop, barWidth, GlassMiniHeight);
        const QRectF tabRect(marginX, tabTop, barWidth, GlassTabHeight);

        c.beginGlassSurface(miniRect, GlassMiniHeight / 2.);
        const QRectF coverRect(marginX + 11., miniTop + 9., 34., 34.);
        if (!m_player.cover.isEmpty()) {
            c.roundedImage(m_player.cover, coverRect, 7.5);
        } else {
            c.roundedFill(coverRect, 7.5, {1., 1., 1., .10});
            c.symbol("music.note", coverRect.center().x(), coverRect.center().y(), 16., "medium",
                     {1., 1., 1., .55});
        }
        const QString subtitle = m_player.loading || m_player.failed ? m_player.status : m_player.artist;
        if (m_player.title.isEmpty()) {
            c.text("未在播放", 75., miniTop + 18., 13.5, 198., "demibold", {.94, .96, .99, .86});
        } else if (subtitle.isEmpty()) {
            c.text(m_player.title, 75., miniTop + 18., 13.5, 198., "demibold", {.97, .98, 1., 1.});
        } else {
            c.text(m_player.title, 75., miniTop + 10., 13.5, 198., "demibold", {.97, .98, 1., 1.});
            c.text(subtitle, 75., miniTop + 29., 10.5, 198., "regular", {.84, .89, .96, .68});
        }
        const bool controlsEnabled = m_player.hasTrack || !m_player.title.isEmpty();
        const HudGlassTabBar tabBarState{
            .title = m_player.title,
            .hasTrack = m_player.hasTrack,
            .playing = m_player.playing,
            .loading = m_player.loading,
            .playPose = m_player.glassPlayPose,
        };
        const auto pose =
            m_player.loading ? GlassPlayPose{} : m_player.glassPlayPose.value_or(GlassPlayPose{});
        const double playAlpha =
            (controlsEnabled ? .96 : .42) * pose.opacity * std::max(pose.pauseMix, 1. - pose.pauseMix);
        c.save();
        c.translate(303., miniTop + 26.);
        if (pose.scale != 1.) {
            c.commands.append(QJsonArray{"scale", pose.scale, pose.scale});
        }
        c.symbol(QString::fromLatin1(tabBarState.playSymbol()), 0., 0., 17., "medium",
                 {.97, .98, 1., playAlpha});
        c.restore();
        const double nextAlpha = controlsEnabled ? .94 : .42;
        c.symbol("forward.end.fill", 347., miniTop + 26., 17., "medium", {.97, .98, 1., nextAlpha});
        c.endGlassSurface();

        c.hit({marginX, miniTop, 281. - marginX, GlassMiniHeight}, "player:detail", "打开当前歌曲播放页面");
        c.hit({281., miniTop + 4., 44., 44.}, "player:toggle", m_player.playing ? "暂停" : "播放");
        c.hit({325., miniTop + 4., 44., 44.}, "player:next", "下一首");

        c.beginGlassSurface(tabRect, GlassTabHeight / 2.);
        constexpr double innerLeft = marginX + 4.;
        const double slotWidth = (barWidth - 8.) / routesNav.size();

        const int activeIndex = routesNav.indexOf(active);
        if (activeIndex >= 0) {
            const double pillX = tabIndicator("navigation", innerLeft + activeIndex * slotWidth);
            const QRectF pillRect(pillX, tabTop + 4., slotWidth, GlassTabHeight - 8.);
            c.roundedFill(pillRect, pillRect.height() / 2., {1., 1., 1., .12});
        }
        for (int index = 0; index < routesNav.size(); ++index) {
            const QRectF slot(innerLeft + index * slotWidth, tabTop, slotWidth, GlassTabHeight);
            const bool selected = active == routesNav[index];
            const QJsonArray fg = selected ? c.amber : QJsonArray{.91, .94, .99, .86};
            c.symbol(symbolsNav[index], slot.center().x(), tabTop + 21., 19., "medium", fg);
            c.centered(titles[index], slot.center().x(), tabTop + 44., 10.5,
                       selected ? "demibold" : "regular", fg);
            c.hit(slot, routesNav[index], titles[index]);
        }
        c.endGlassSurface();
        c.field("playerBounds", {0., miniTop, 393., m_height - miniTop});
        return;
    }

    // 列表的裁切终点随可见行数变化；普通模式的底栏仍固定在 110 + 底部安全区，不能跟着列表上移或缩短。
    const double top = !c.glass() && !immersive ? m_height - BottomGestureInset - 110. : c.contentBottom;
    if (!c.glass()) {
        c.fill({0, top, m_pageWidth, m_height - top}, c.paper);
        c.fill({0, top, m_pageWidth, .6}, c.line);
    } else {
        c.fillSurface({8, top, 377, immersive ? m_height - top + 30 : 62.}, c.raised, HudUi::Shape::Panel);
    }
    const double fraction =
        m_player.durationMs > 0 ? std::clamp(m_player.positionMs / m_player.durationMs, 0., 1.) : 0;
    if (immersive) {
        c.fill({26, top + 19, 341, 2}, c.line);
        c.fill({26, top + 19, 341 * fraction, 2}, c.amber);
        if (m_player.seekable) {
            c.field("seek", {26, top + 9, 341, 24});
        }
        bool showPlaybackError = false;
#ifdef Q_OS_WIN
        showPlaybackError = m_player.failed && !m_player.status.isEmpty();
#endif
        if (showPlaybackError) {
            c.text(m_player.status, 26, top + 32, 10, 341, "demibold");
        } else {
            c.text(MusicData::time(QJsonObject{{"duration", m_player.positionMs}}), 26, top + 32, 10, 100,
                   "regular", c.muted);
            c.text(MusicData::time(QJsonObject{{"duration", m_player.durationMs}}), 337, top + 32, 10, 40,
                   "regular", c.muted);
        }
        const QStringList icons{m_player.liked ? "heart-filled" : "heart", "prev", {}, "next", "queue"};
        const QStringList routes{"music:like-current", "player:prev", "player:toggle", "player:next",
                                 "player:open"};
        const int controlCount = routes.size();
        for (int index = 0; index < controlCount; ++index) {
            const double x = 26 + index * (292. / (controlCount - 1));
            if (queuePage && index == 4) {
                if (m_currentOffscreen) {
                    c.icon("waveform", x + 10., top + 79., 23., c.ink);
                    c.hit({x, top + 65., 44., 52.}, "mobile:locate-current", "定位当前歌曲");
                }
                continue;
            }
            if (index == 2) {
                PlayerBar::appendPlayButton(c.commands, m_player, {x + 22, top + 90}, 52, c.ink, c.paper);
            } else if (index == 0 && m_player.favoriteProgressTime) {
                PlayerBar::appendFavoriteProgress(c.commands, {x + 22., top + 90.}, 23., c.ink,
                                                  *m_player.favoriteProgressTime);
            } else {
                const auto color = index == 0 && m_player.liked && c.glass() ? c.likedColor() : c.ink;
                c.icon(icons[index], x + 10, top + 79, 23, color);
            }
            if (index != 0 || m_player.canLike) {
                c.hit({x, top + 65, 44, 52}, routes[index],
                      QStringList{"喜欢", "上一首", m_player.playing ? "暂停" : "播放", "下一首",
                                  "队列"}[index]);
            }
        }
    } else {
        // 普通页只保留当前歌曲摘要、播放/暂停和下一首；完整控制集中到歌曲页。
        if (!c.glass()) {
            c.fill({0, top, 393 * fraction, 2}, c.amber);
        } else {
            c.fill({38, top + 60, 317 * fraction, 2}, c.amber);
        }
        if (!m_player.cover.isEmpty()) {
            if (!c.glass()) {
                c.image(m_player.cover, {20, top + 15, 34, 34});
            } else {
                c.roundedImage(m_player.cover, {20, top + 15, 34, 34}, HudUi::Glass.corners.artwork);
            }
        } else {
            c.border({20, top + 15, 34, 34}, c.line);
        }
        c.text(m_player.title.isEmpty() ? "等待音轨" : m_player.title, 65, top + 13, 13, 202, "demibold");
        c.text(m_player.loading || m_player.failed ? m_player.status : m_player.artist, 65, top + 35, 10, 202,
               "regular", c.muted);
        c.hit({18, top + 8, 249, 48}, "player:detail", "打开当前歌曲播放页面");
        PlayerBar::appendPlayButton(c.commands, m_player, {295, top + 34}, 40, c.ink, c.paper);
        c.hit({273, top + 12, 44, 44}, "player:toggle", m_player.playing ? "暂停" : "播放");
        c.icon("next", 341, top + 24, 20);
        c.hit({329, top + 12, 44, 44}, "player:next", "下一首");
        const double nav = top + 67, cellWidth = 393. / routesNav.size();
        const double navHeight = std::max(0., m_height - BottomGestureInset - nav);
        if (!c.glass()) {
            c.fill({0, nav, m_pageWidth, .7}, c.line);
        } else {
            c.fillSurface({8, nav, 377, navHeight}, c.raised, HudUi::Shape::Capsule);
        }

        const int activeIndex = routesNav.indexOf(active);
        if (activeIndex >= 0) {
            if (!c.glass()) {
                c.fill({tabIndicator("navigation", activeIndex * cellWidth + 12), nav, cellWidth - 24, 2},
                       c.amber);
            } else {
                c.fillSurface({tabIndicator("navigation", activeIndex * cellWidth + 12), nav + 3,
                               cellWidth - 24, navHeight - 6},
                              c.line, HudUi::Shape::Capsule);
            }
        }
        for (int index = 0; index < routesNav.size(); ++index) {
            const QRectF cell(index * cellWidth, nav, cellWidth, navHeight);
            const bool selected = active == routesNav[index];
            if (index > 0 && !c.glass()) {
                c.fill({cell.x(), nav + 10, .6, 23}, c.line);
            }
            c.centered(titles[index], cell.center().x(), nav + 15, 13, selected ? "demibold" : "regular",
                       selected ? c.ink : c.muted);
            c.centered(captions[index], cell.center().x(), nav + 31, 7, "regular", c.muted);
            c.hit(cell, routesNav[index], titles[index]);
        }
    }
    c.field("playerBounds", {0, top, 393, m_height - top});
}
QJsonObject ResponsiveHudLayout::state(QJsonObject s) const {
    if (!m_compact) {
        return s;
    }
    s["compactLayout"] = true;
    s["compactMenu"] = blockingMenu();
    s["compactUnit"] = m_unit;
    s["lyricsControlsTop"] =
        (m_song ? m_songLayout.progressTop : m_height - BottomGestureInset - 250.) * m_unit;
    s["lyricsContentTop"] = (m_song ? m_songLayout.lyricsTop : TopSafeInset + 112.) * m_unit;
    s["archiveListY"] = m_archiveListY;
    s["archiveHeaderButton"] = m_fields.value("archiveHeaderButton");
    s["compactScrollRect"] = m_fields.contains("savedGestureRect") ? m_fields.value("savedGestureRect")
                                                                   : m_fields.value("compactScrollRect");
    s["discoverSwipeZones"] = m_discoverSwipeZones;
    QJsonObject discoverOffsets;
    for (auto it = m_discoverHorizontal.cbegin(); it != m_discoverHorizontal.cend(); ++it) {
        discoverOffsets[it.key()] = it.value();
    }
    s["discoverHorizontalOffsets"] = discoverOffsets;
    s["songPanelTop"] = m_fields.value("songPanelTop");
    s["songPanelTransition"] = m_fields.value("songPanelTransition");
    s["modalOffset"] = 0;
    for (const auto &name : {"playerBounds", "seek", "volume"}) {
        s[name] = m_fields.contains(name) ? m_fields.value(name) : QJsonValue(QJsonValue::Null);
    }
    s["settingsSearchRect"] =
        (s["modal"] == "settings" || s["modal"] == "tuning") && m_fields.contains("settingsSearch")
            ? m_fields.value("settingsSearch")
            : QJsonValue(QJsonValue::Null);
    s["settingsScrollRect"] =
        (s["modal"] == "settings" || s["modal"] == "tuning") && m_fields.contains("settingsScroll")
            ? m_fields.value("settingsScroll")
            : QJsonValue(QJsonValue::Null);
    if (s["compactAggregateSearch"].toBool()) {
        s["compactInputVisible"] = !s["searchBrowseDetail"].toBool();
        return s;
    }
    s["searchListWidth"] = 0;
    s["searchListHeight"] = 0;
    auto input = m_fields.value("input").toObject();
    if (input.isEmpty()) {
        for (const auto &name : {"account", "captcha", "submit"}) {
            if (m_fields.contains(name)) {
                input = m_fields[name].toObject();
                break;
            }
        }
    }
    s["inputX"] = input["x"];
    s["inputY"] = input["y"];
    s["inputWidth"] = input["width"];
    s["inputHeight"] = input["height"];
    const auto clip = m_fields.value("compactScrollRect").toObject();
    const QJsonObject window =
        clip.isEmpty() ? QJsonObject{{"x", 0.}, {"y", 0.}, {"width", 393. * m_unit}, {"height", 1080.}}
                       : clip;
    s["inputClip"] = window;
    const QRectF windowRect(window["x"].toDouble(), window["y"].toDouble(), window["width"].toDouble(),
                            window["height"].toDouble());
    const QRectF inputRect(input["x"].toDouble(), input["y"].toDouble(), input["width"].toDouble(),
                           input["height"].toDouble());
    s["compactInputVisible"] = !input.isEmpty() && !inputRect.intersected(windowRect).isEmpty();
    for (const auto &name : {QString("account"), QString("captcha"), QString("submit")}) {
        s["compact" + name] = m_fields.value(name);
    }
    return s;
}
/** 接近移动内容末尾时交回原控制器续载，不把分页状态复制到布局层。 */
bool ResponsiveHudLayout::nearEnd() const {
    if (m_archiveActive) {
        return m_archiveOffset >= std::max(0., (m_archiveCount - 3) * ArchiveRowHeight);
    }
    return m_scroll >= std::max(0., m_maximum - 160);
}

double ResponsiveHudLayout::archiveScrollMaximum() const {
    return std::max(0., (m_archiveCount - 1) * ArchiveRowHeight);
}

QRectF ResponsiveHudLayout::scrollViewport() const {
    if (m_archiveActive) {
        const double bottom = m_fields.value("playerBounds").toObject().value("y").toDouble();
        return {0., m_archiveListY, 393. * m_unit, std::max(0., bottom - m_archiveListY)};
    }
    const auto rect = m_fields.value(m_settings ? "settingsScroll" : "compactScrollRect").toObject();
    return {rect["x"].toDouble(), rect["y"].toDouble(), rect["width"].toDouble(), rect["height"].toDouble()};
}

double ResponsiveHudLayout::scrollMaximum(const QString &discoverRail) const {
    if (!discoverRail.isEmpty()) {
        return m_discoverHorizontalMaximum.value(discoverRail);
    }
    return m_archiveActive ? archiveScrollMaximum() : m_maximum;
}

double ResponsiveHudLayout::scrollOffset(const QString &discoverRail) const {
    if (!discoverRail.isEmpty()) {
        return m_discoverHorizontal.value(discoverRail);
    }
    if (m_archiveActive) {
        return m_archiveOffset;
    }
    return m_lyricsPage && m_followLyrics ? m_lyricScroll : m_scroll;
}

bool ResponsiveHudLayout::scroll(double distance, const QString &discoverRail) {
    if (!m_compact || blockingMenu() || !std::isfinite(distance)) {
        return false;
    }
    if (!discoverRail.isEmpty()) {
        scrollDiscoverRail(discoverRail, distance / m_unit);
        return true;
    }
    // 主界面列表保留连续位移；拖动结束后由绘制阶段吸附到最近一行。
    if (m_archiveActive) {
        m_archiveCurve.reset();
        m_archiveLastScroll = m_time;
        const double previousOffset = m_archiveOffset;
        m_archiveOffset = std::clamp(m_archiveOffset + distance / m_unit, 0., archiveScrollMaximum());
        m_archiveScrollTravel += (m_archiveOffset - previousOffset) / ArchiveRowHeight;
        const int selected = int(std::lround(m_archiveOffset / ArchiveRowHeight));
        if (selected != m_archiveSelected) {
            m_archiveSelected = selected;
            m_archiveSelection = selected;
        }
        return true;
    }
    // 跟随播放时先接管当前动画位置，拖动不会跳回旧偏移。
    if (m_lyricsPage) {
        m_lyricLineUpdates = 0;
        if (m_followLyrics) {
            m_scroll = m_lyricScroll;
            m_followLyrics = false;
        }
    }
    m_scrollCurve.reset();
    m_scroll = std::clamp(m_scroll + distance / m_unit, 0., m_maximum);
    return true;
}

void ResponsiveHudLayout::scrollDiscoverRail(const QString &group, double designDistance) {
    auto offset = m_discoverHorizontal.find(group);
    if (offset != m_discoverHorizontal.end() && std::isfinite(designDistance)) {
        const double maximum = m_discoverHorizontalMaximum.value(group);
        offset.value() = std::clamp(offset.value() + designDistance, 0., maximum);
    }
}

bool ResponsiveHudLayout::stopFlick() {
    if (!m_scrollFlick) {
        return false;
    }
    m_scrollFlick.reset();
    if (m_archiveActive) {
        m_archiveReleaseRequested = !m_reduced;
    }
    return true;
}

bool ResponsiveHudLayout::startFlick(double stageVelocity, const QString &discoverRail,
                                     std::optional<double> settingsOffset) {
    const bool settings = settingsOffset.has_value();
    if (!m_compact || m_reduced ||
        (!settings && !m_archiveActive && !m_fields.contains("compactScrollRect"))) {
        return false;
    }
    m_scrollCurve.reset();
    const double offset = settings ? *settingsOffset : scrollOffset(discoverRail);
    const double maximum = settings ? m_settingsMaximum : scrollMaximum(discoverRail);
    if (const auto curve = HudScroll::Flick::begin(offset, maximum, stageVelocity / m_unit, m_time)) {
        m_scrollFlick = ScrollFlick{*curve, discoverRail, settings};
        return true;
    }
    return false;
}

double ResponsiveHudLayout::advanceFlick(double *settingsOffset) {
    if (!m_scrollFlick || m_reduced || m_scrollFlick->settings != (settingsOffset != nullptr)) {
        stopFlick();
        return 0.;
    }
    const auto &flick = *m_scrollFlick;
    const bool vertical = !settingsOffset && flick.discoverRail.isEmpty();
    const double offset = settingsOffset ? *settingsOffset : scrollOffset(flick.discoverRail);
    const double maximum = settingsOffset ? m_settingsMaximum : scrollMaximum(flick.discoverRail);
    const double next = flick.curve.sample(m_time);
    const double position = std::clamp(next, 0., maximum);
    const double distance = position - offset;
    if (settingsOffset) {
        *settingsOffset = position;
    } else if (distance != 0.) {
        scroll(distance * m_unit, flick.discoverRail);
    }
    if (flick.curve.finished(m_time, next, maximum)) {
        stopFlick();
    }
    return vertical ? distance : 0.;
}

bool ResponsiveHudLayout::handleAction(const QString &action) {
    if (!m_compact) {
        return false;
    }
    if (action == "mobile:archive-begin") {
        m_archiveDragging = true;
        m_archiveCurve.reset();
        m_archiveReleaseRequested = false;
        return true;
    }
    if (action == "mobile:archive-release") {
        m_archiveDragging = false;
        m_archiveReleaseRequested = !m_reduced;
        if (m_reduced) {
            m_archiveOffset = std::round(m_archiveOffset / ArchiveRowHeight) * ArchiveRowHeight;
            m_archiveCurve.reset();
        }
        return true;
    }
    // 命中缓存时加载状态可能在一帧内恢复，不能只依赖 prepare() 的作用域切换来回顶。
    if (action == "comments:refresh" || action == "comments:retry") {
        scrollToTop();
    }
    // 分类或筛选切换会重建内容，先复位纵向与各横向轨道，再由原控制器加载。
    if (action.startsWith("discover:tab:") || action.startsWith("discover:area:") ||
        action.startsWith("discover:category:") || action == "discover:categories" ||
        action == "discover:categories-retry" || action.startsWith("discover:category-page:")) {
        m_scrollCurve.reset();
        m_scroll = 0;
        m_discoverHorizontal.clear();
        m_discoverHorizontalMaximum.clear();
        m_discoverSwipeZones = {};
    }
    if (action.startsWith("mobile:discover-scroll:")) {
        const auto parts = action.split(':');
        bool valid = false;
        const double delta = parts.value(3).toDouble(&valid);
        if (valid) {
            // 手指向左拖动（负位移）时轨道向右推进。
            scrollDiscoverRail(parts.value(2), -delta);
        }
        return true;
    }
    // 主界面列表点选：直接对齐到固定槽位，再由 takeArchiveSelection 交给音乐层。
    if (m_archiveActive && action.startsWith("mobile:archive:")) {
        const int index = action.mid(15).toInt();
        m_archiveOffset = std::clamp(index * ArchiveRowHeight, 0., archiveScrollMaximum());
        m_archiveCurve.reset();
        m_archiveSelection = index;
        m_archiveSelected = index;
        return true;
    }
    if (action == "mobile:mine") {
        m_savedOverview = true;
        return true;
    }
    if (action == "saved") {
        m_savedOverview = true;
    }
    if (action.startsWith("music:collection:")) {
        m_savedOverview = false;
    }
    if (action == "mobile:lyrics-options") {
        setMenu(Menu::Lyrics);
        return true;
    }
    if (action == "mobile:song-options" || action == "mobile:queue-modes" ||
        action == "mobile:queue-options" || action == "mobile:quality") {
        const Menu next = action == "mobile:song-options"    ? Menu::Song
                          : action == "mobile:queue-modes"   ? Menu::Mode
                          : action == "mobile:queue-options" ? Menu::Queue
                                                             : Menu::Quality;
        setMenu(m_menu == next && !m_menuClosing ? Menu::None : next);
        return true;
    }
    if (m_menu == Menu::Quality && !blockingMenu() && action.startsWith("player:") &&
        action != "player:lyrics-close") {
        setMenu(Menu::None);
    }
    if (action == "mobile:locate-current") {
        setMenu(Menu::None);
        stopFlick();
        m_locateCurrent = true;
        return true;
    }
    if (action == "mobile:menu-next") {
        ++m_menuPage;
        return true;
    }
    if (action == "mobile:menu-close" ||
        (m_menu != Menu::None && !m_menuClosing &&
         (action == "back" || action == "close-modal" || action == "player:lyrics-close"))) {
        setMenu(Menu::None);
        return true;
    }
    if (m_menu != Menu::None &&
        (action == "viewer" || action.startsWith("music:") || action.startsWith("tab:") ||
         action.startsWith("quality:set:") || action.startsWith("player:mode:") || action == "player:clear" ||
         action == "player:lyrics-sources" || action.startsWith("player:lyrics-source:"))) {
        setMenu(Menu::None);
    }
    if (action == "player:lyrics-follow" && !m_followLyrics) {
        m_followLyrics = true;
        m_lyricLineUpdates = 0;
        m_lyricScroll = m_scroll;
        m_lyricTarget.reset();
        m_lyricCurve.reset();
    }
    return false;
}

// 页头收起后列表从分类控件下方滑过。近方形窗口为首行保留空间。
double ResponsiveHudLayout::savedListTop() const {
    return SavedCompactTop + (m_height < 500. ? 0. : SavedHeaderTravel) - m_scroll;
}

double ResponsiveHudLayout::savedViewportTop() const {
    return std::max(SavedCompactTop, savedListTop());
}

QPair<int, int> ResponsiveHudLayout::resultWindow(int count, bool search, bool gallery, bool liked) const {
    if (!search && m_savedOverview) {
        const double top = savedListTop();
        const int first = std::clamp(int(std::floor((savedViewportTop() - top) / SavedRowHeight)), 0, count);
        const int last = std::clamp(int(std::ceil((m_height - top) / SavedRowHeight)), first, count);
        return {first, last};
    }
    const double top = search ? 266 : liked ? 413 : gallery ? 211 : 294;
    const int columns = gallery ? 2 : 1;
    const double stride = gallery ? 224 : 68;
    const int rows = (count + columns - 1) / columns;
    const int first = std::clamp(int(std::floor((m_scroll + (search ? 130 : 158) - top) / stride)), 0, rows);
    const double visibleBottom = m_appleGlass ? m_height : m_height - BottomGestureInset - 110;
    const int last = std::clamp(int(std::ceil((m_scroll + visibleBottom - top) / stride)), first, rows);
    return {first * columns, std::min(count, last * columns)};
}

/** 指示条共享位置插值；再次点击时从当前画面位置接续，不会跳回上一格。 */
double ResponsiveHudLayout::tabIndicator(const QString &group, double target) {
    if (!m_indicators.contains(group)) {
        m_indicators[group] = {target, target, m_time - .24};
    }
    auto &indicator = m_indicators[group];
    const auto sample = [&] {
        const double progress = std::clamp((m_time - indicator.start) / .24, 0., 1.);
        return indicator.from + (indicator.target - indicator.from) * (1 - std::pow(1 - progress, 3));
    };
    if (target != indicator.target) {
        indicator.from = sample();
        indicator.target = target;
        indicator.start = m_time;
    }
    return m_reduced ? target : sample();
}

// 绘制、命中、封面预取和栏目跳转共用同一份几何，避免多行栏目滚动后错位。
ResponsiveHudLayout::DiscoverRail
ResponsiveHudLayout::discoverRail(const DiscoverMusicCard::Section &section, bool glass) {
    if (section.entries.isEmpty()) {
        return {DiscoverRail::Standard, 0., 52.};
    }
    if (!glass) {
        return {DiscoverRail::Standard, section.featured ? 236. : 146., section.featured ? 306. : 210.};
    }
    const bool songs = std::all_of(section.entries.cbegin(), section.entries.cend(),
                                   [](const auto &entry) { return entry.kind == "song"; });
    if (songs && section.id != "recent") {
        const int rows = std::min(4, int(section.entries.size()));
        return {DiscoverRail::Tracks, 321., 56. * rows, rows, 34., 28.};
    }
    if (section.featured) {
        return {DiscoverRail::Spotlight, 324., 279., 1, 0., 30.};
    }
    if (section.id == "daily") {
        return {DiscoverRail::Personal, 244., 318., 1, 34., 30.};
    }
    return {DiscoverRail::Standard, 158., 205., 1, 34., 26.};
}

QVector<QPair<int, int>>
ResponsiveHudLayout::discoverVisibleEntries(const DiscoverMusicCard::Model &model) const {
    QVector<QPair<int, int>> result;
    if (!m_compact || !model.onePage) {
        return result;
    }
    const double bottomInset = m_appleGlass ? 0. : BottomGestureInset + MiniPlayerNavigationHeight;
    const double bottom = m_height - bottomInset;
    const double bleed = model.glass ? 20. : 0.;
    double y = 130. - m_scroll;
    for (int index = 0; index < model.sections.size(); ++index) {
        const auto &section = model.sections.at(index);
        const auto rail = discoverRail(section, model.glass);
        const double top = y + rail.heading;
        y += rail.sectionHeight();
        if (top >= bottom || top + rail.height <= 130. || section.entries.isEmpty()) {
            continue;
        }
        const auto offset = std::clamp(m_discoverHorizontal.value(section.id), 0.,
                                       rail.maximum(int(section.entries.size())));
        for (int i = 0; i < section.entries.size(); ++i) {
            const double left = (i / rail.rows) * rail.stride() - offset;
            if (left >= 353. + bleed) {
                break;
            }
            const double rowHeight = rail.height / rail.rows;
            const double rowTop = top + (i % rail.rows) * rowHeight;
            if (left + rail.width > -bleed && rowTop < bottom && rowTop + rowHeight > 130.) {
                result.append({index, i});
            }
        }
    }
    return result;
}

void ResponsiveHudLayout::focusDiscoverSection(const QString &id) {
    if (!m_discover) {
        return;
    }
    double cursor = 0.;
    std::optional<double> target;
    for (const auto &section : m_discover->sections) {
        if (section.id == id) {
            target = cursor - 8.;
        }
        cursor += discoverRail(section, m_discover->glass).sectionHeight();
    }
    if (target) {
        // 末栏不足一屏时，在请求封面前就对齐滚动终点，首帧无需再次归位。
        const double inset = m_appleGlass ? glassFooterHeight() : BottomGestureInset + MiniPlayerNavigationHeight;
        const double maximum = std::max(0., 130. + cursor + 20. - (m_height - inset));
        m_scroll = std::clamp(*target, 0., maximum);
    }
}

bool ResponsiveHudLayout::scrollToTop() {
    if (!m_compact) {
        return false;
    }
    if (m_archiveActive) {
        if (m_archiveCount <= 0 || m_archiveOffset <= .01) {
            return false;
        }
        stopFlick();
        m_archiveDragging = false;
        m_archiveReleaseRequested = false;
        if (m_reduced) {
            m_archiveCurve.reset();
            m_archiveOffset = 0.;
            m_archiveSelected = 0;
            m_archiveSelection = 0;
        } else {
            m_archiveCurve.emplace(m_archiveOffset, 0., 0., m_time, .32);
        }
        return true;
    }
    // 具体页面由控制器决定。发现、播放队列和评论共享当前滚动视口和回顶动画。
    if (!m_fields.contains("compactScrollRect") || blockingMenu() || m_queueDrag.active()) {
        return false;
    }
    stopFlick();
    if (m_scroll <= .01) {
        return false;
    }
    if (m_reduced) {
        m_scrollCurve.reset();
        m_scroll = 0.;
    } else {
        m_scrollCurve.emplace(m_scroll, 0., 0., m_time, .32);
    }
    return true;
}

bool ResponsiveHudLayout::archiveSnapPending() const {
    if (!m_archiveActive || m_reduced) {
        return false;
    }
    if (m_archiveReleaseRequested || m_archiveCurve) {
        return true;
    }
    const double target = std::round(m_archiveOffset / ArchiveRowHeight) * ArchiveRowHeight;
    return !m_archiveDragging && std::abs(m_archiveOffset - target) > .01;
}

bool ResponsiveHudLayout::archiveScrolling() const {
    return m_archiveActive && (m_archiveDragging || m_scrollFlick || archiveSnapPending());
}

bool ResponsiveHudLayout::animating(double time) const {
    if (!m_reduced && m_menu != Menu::None && (m_menuStart < 0. || time <= m_menuStart + MenuDuration)) {
        return true;
    }
    if (m_reduced || !m_compact) {
        return false;
    }
    if (m_queueDrag.animating() || m_scrollFlick || m_scrollCurve ||
        time < m_settingsTransitionStart + SettingsTransitionDuration) {
        return true;
    }
    for (const auto &indicator : m_indicators) {
        if (time < indicator.start + .24) {
            return true;
        }
    }
    if (m_lyricsPage && m_followLyrics && m_lyricCurve &&
        time < m_lyricCurve->start + m_lyricCurve->duration) {
        return true;
    }
    return archiveSnapPending();
}
