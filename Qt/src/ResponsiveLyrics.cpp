#include "ResponsiveHudLayout.h"
#include "MusicData.h"
#include "PlatformFeatures.h"
#include "LyricsController.h"
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebMusic.h"
#endif
#include <algorithm>
#include <cmath>

/** 歌词阅读：复用桌面歌词面板的字号、行距、强调与滚动曲线，只把宽度换成手机画布。 */
double ResponsiveHudLayout::lyrics(ResponsiveHudCanvas &c, Glyphs &glyphs, const QJsonObject &source,
                                   double viewTop, double viewBottom) {
    const auto controls = source["lyricControls"].toArray();
    const double width = controls.isEmpty() ? 353. : 300.;
    const auto fontScale = source["lyricsFontScale"].toDouble(1.);
    const auto document = source["lyricDocument"].toObject();
    const auto timedLines = document["lines"].toArray();
    const bool timed = !timedLines.isEmpty();
    const auto lines = timed ? timedLines : source["cantonesePlainLines"].toArray();
    if (lines.isEmpty()) {
        const auto plain = document["plainText"].toString();
        auto message = source["lyricMessage"].toString();
        if (message.isEmpty()) {
            message = plain.isEmpty() ? "播放歌曲后显示歌词" : plain;
        }
        const auto rows = c.wrap(message, width, (plain.isEmpty() ? 15 : 16) * fontScale, "regular");
        double y = viewTop - m_scroll + 24;
        for (const auto &row : rows) {
            if (y + 24 >= viewTop && y <= viewBottom) {
                c.text(row, 20, y, 15 * fontScale, width, "regular", c.muted);
            }
            y += 26 * fontScale;
        }
        return y + m_scroll + 40;
    }
    const auto annotations = source["lyricAnnotations"].toArray();
    const bool showTranslation = source["lyricTranslationVisible"].toBool(true);
    if (document != m_lyricDocument || annotations != m_lyricAnnotations ||
        showTranslation != m_lyricTranslationVisible || width != m_lyricTextWidth ||
        fontScale != m_lyricFontScale) {
        m_lyricDocument = document;
        m_lyricAnnotations = annotations;
        m_lyricTranslationVisible = showTranslation;
        m_lyricTextWidth = width;
        m_lyricFontScale = fontScale;
        m_lyricRows.clear();
        double y = 0;
        for (qsizetype index = 0; index < lines.size(); ++index) {
            auto row = LyricPronunciation::layoutRow(glyphs, lines.at(index).toObject(),
                                                     annotations.at(index), width, true, showTranslation,
                                                     fontScale);
            row.top = y;
            y += row.height + row.gap;
            m_lyricRows.append(std::move(row));
        }
        m_lyricContentHeight = y;
        m_lyricLastIndex = timed ? source["lyricIndex"].toInt(-1) : -1;
        m_lyricPrefetchIndex = -1;
        m_lyricLineUpdates = 0;
        m_lyricTarget.reset();
        m_lyricCurve.reset();
        m_lyricScroll = 0;
    }
    const int active = timed ? source["lyricIndex"].toInt(-1) : -1;
    if (timed && active != m_lyricPrefetchIndex) {
        m_lyricPrefetchIndex = active;
        // 手机歌词同样提前 16 行在后台排版，滚动时只做绘制。
        LyricPronunciation::prefetchRows(glyphs, m_lyricRows, active + 1, 16);
    }
    if (active != m_lyricLastIndex) {
        m_lyricLastIndex = active;
        if (!m_followLyrics && active >= 0 && ++m_lyricLineUpdates >= 2) {
            m_lyricLineUpdates = 0;
            m_followLyrics = true;
            m_lyricTarget.reset();
            m_lyricCurve.reset();
        }
    }
    constexpr double focusOffset = 32.;
    const bool hasActive = active >= 0 && active < m_lyricRows.size();
    const double activeTop = hasActive ? m_lyricRows[active].top : 0.;
    const double normalMaximum = std::max(0., m_lyricContentHeight - (viewBottom - viewTop) + 60);
    // 末尾没有后续歌词时仍允许继续滚动，让当前句停在阅读区首行。
    const double maximum = std::max(normalMaximum, activeTop);
    const bool follow = timed && m_followLyrics;
    if (follow) {
        const double target = activeTop;
        if (!m_lyricTarget || target != *m_lyricTarget) {
            m_lyricTarget = target;
            if (m_reduced) {
                m_lyricScroll = target;
                m_lyricCurve.reset();
            } else {
                const auto sample =
                    m_lyricCurve ? m_lyricCurve->sample(m_time) : std::array<double, 2>{m_lyricScroll, 0};
                m_lyricScroll = sample[0];
                m_lyricCurve.emplace(sample[0], target, sample[1], m_time, .42);
            }
        } else if (m_lyricCurve) {
            m_lyricScroll = m_lyricCurve->sample(m_time)[0];
        }
        m_lyricScroll = std::clamp(m_lyricScroll, 0., maximum);
        m_scroll = m_lyricScroll;
    } else {
        m_lyricScroll = m_scroll;
    }
    const double scroll = m_lyricScroll;
    const double inactiveOpacity = follow ? .28 : .78;
    const bool blurFollowing = source["lyricsBlur"].toBool(true);
    for (int index = 0; index < m_lyricRows.size(); ++index) {
        const auto &row = m_lyricRows[index];
        const double y = viewTop + row.top - scroll + focusOffset;
        const double height = row.height;
        if (y + height < viewTop - 12 || y > viewBottom + 12) {
            continue;
        }
        const bool isActive = index == active;
        const double edge =
            std::clamp(std::min((y + height - viewTop) / 36., (viewBottom - y) / 36.), 0., 1.);
        auto color = c.ink;
        color[3] = (isActive ? 1. : inactiveOpacity) * edge;
        const bool blur = blurFollowing && follow && hasActive && index > active;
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
            if (isActive && original && source["playingProvider"] == WebMusic::Id && document["timing"] == "word") {
#else
            if (isActive && original) {
#endif
                const auto time = source["lyricPositionMs"].toDouble(m_player.positionMs) +
                                  source["lyricOffsetMs"].toDouble() + document["offsetMs"].toDouble();
                const auto fill = LyricPronunciation::sungWidth(glyphs, lines.at(index).toObject(), run, time, cursor);
                if (fill >= 0) {
                    auto dim = runColor;
                    dim[3] = edge * .4;
                    c.text(run.text, 20 + run.x, y + run.y, run.size, width - run.x, weight, dim);
                    if (fill > 0) {
                        c.save();
                        c.clip({20 + run.x, y + run.y - run.size, fill, run.size * 3});
                        c.text(run.text, 20 + run.x, y + run.y, run.size, width - run.x, weight, runColor);
                        c.restore();
                    }
                    continue;
                }
            }
#endif
            if (blur) {
                c.blurText(run.text, 20 + run.x, y + run.y, run.size, width - run.x, weight, runColor,
                           original ? 1.8 : 1.2);
            } else {
                c.text(run.text, 20 + run.x, y + run.y, run.size, width - run.x, weight, runColor);
            }
        }
        if (timed && m_player.seekable) {
            const double hitTop = std::max(viewTop, y - 7);
            const double hitBottom = std::min(viewBottom, y + height + 14);
            if (hitBottom - hitTop > 8) {
                const auto label = lines.at(index).toObject()["text"].toString();
                c.hit({12, hitTop, width + 16, hitBottom - hitTop},
                      "player:lyric-line:" + QString::number(index), label.isEmpty() ? "间奏" : label);
            }
        }
    }
    const double bottom = std::min(viewBottom, m_height - BottomGestureInset) - 8;
    constexpr double diameter = 40;
    constexpr double buttonStep = 47;
    double controlY = std::max(viewTop + 4, bottom - controls.size() * buttonStep + (buttonStep - diameter));
    for (const auto &value : controls) {
        const auto toggle = value.toObject();
        const QRectF rect{333, controlY, diameter, diameter};
        if (rect.bottom() > bottom) {
            break;
        }
        const bool selected = toggle["selected"].toBool();
        auto color = c.ink;
        color[3] = selected ? 1. : .55;
        auto border = color;
        border[3] = selected ? .56 : .24;
        c.ellipseOutline(rect, border, 1.2);
        c.centered(toggle["glyph"].toString(), rect.center().x(), rect.center().y(), 19, "regular", color);
        c.hit(rect, toggle["action"].toString(), toggle["label"].toString());
        controlY += buttonStep;
    }
    return viewTop + m_lyricContentHeight + 80;
}

int ResponsiveHudLayout::modeIndex(const QString &mode) {
    for (int i = 0; i < int(std::size(PlaybackModes)); ++i) {
        if (mode == PlaybackModes[i].key) {
            return i;
        }
    }
    return 0;
}

QString ResponsiveHudLayout::modeLabel(const QString &mode) {
    return QString::fromUtf8(PlaybackModes[modeIndex(mode)].title);
}

void ResponsiveHudLayout::setMenu(Menu menu) {
    if (menu == Menu::None && (m_menu == Menu::None || m_menuClosing)) {
        return;
    }
    stopFlick();
    // 空闲页面的上一帧时间可能已经过期，从下一次实际绘制开始计时。
    m_menuStart = -1.;
    m_menuClosing = !m_reduced && menu == Menu::None;
    if (!m_menuClosing) {
        m_menu = menu;
        m_menuPage = 0;
    }
}

// 弹层接管命中，避免背景进度条、歌词滚动、队列侧滑抢走同一次触摸。
void ResponsiveHudLayout::drawMenu(ResponsiveHudCanvas &c, const QJsonObject &source, bool queuePage) {
    if (m_menuStart < 0.) {
        m_menuStart = m_time;
    }
    const double t = m_reduced ? 1. : std::clamp((m_time - m_menuStart) / MenuDuration, 0., 1.);
    const double visible = m_menuClosing ? 1. - t * t : 1. - std::pow(1. - t, 3.);
    if (!blockingMenu()) {
        // 系统管理的音质只有说明。复用时间行与播控之间的留白，不遮住进度条和按钮。
        const auto &layout = m_songLayout;
        const bool shortPage = layout.compact && !c.glass();
        const double top = shortPage ? layout.compactProgressTop : layout.progressTop;
        const double opacity = m_lyricsPage ? source["lyricsControlsOpacity"].toDouble(1.) : 1.;
        c.save();
        c.alpha(visible * opacity);
        c.translate(0., (m_lyricsPage ? source["lyricsControlsOffset"].toDouble() : 0.) -
                            (m_reduced ? 0. : 4. * (1. - visible)));
        const double baseline = top + (shortPage ? 48. : c.glass() && !layout.compact ? 63. : 58.);
        c.centered("音质由系统管理，可在「音乐」设置中调整", 196.5, baseline, 13., "regular", c.ink);
        c.restore();
        // 放在所有实际操作之后响应空白区域，避免挡住进度、播放或翻页。
        if (!m_menuClosing) {
            c.hit({0., TopSafeInset, 393., m_height - TopSafeInset}, "mobile:menu-close", "收起音质说明");
            c.hits.prepend(c.hits.takeAt(c.hits.size() - 1));
        }
        return;
    }
    c.hits = {};
    for (const auto *field : {"seek", "volume", "compactScrollRect"}) {
        c.fields.remove(field);
    }
    c.hit({0., TopSafeInset, 393., m_height - TopSafeInset}, "mobile:menu-close", "收起菜单");
    c.save();
    c.alpha(visible);
    c.fill({0., 0., m_pageWidth, m_height}, {0., 0., 0., .17});
    const double offset = (m_menu == Menu::Quality ? 8. : -8.) * (1. - visible);
    c.translate(0., offset);
    actionMenu(c, queuePage, source);
    c.restore();
    if (c.appleGlass()) {
        // 原生材质单独合成，跟随菜单的位移与透明度，避免图标先于底板出现。
        auto &menu = c.glassSurfaces.last();
        menu.fadeAsGroup = true;
        menu.opacity = visible;
        menu.offsetY = offset * c.unit;
        menu.acceptsInput = !m_menuClosing && visible >= .5;
    }
    if (m_menuClosing || visible < .5) {
        c.hits = {};
    }
}

void ResponsiveHudLayout::actionMenu(ResponsiveHudCanvas &c, bool queuePage, const QJsonObject &source) {
    const bool inlineQueue = source["queueMode"].toBool();
    const bool localSummary = m_menu == Menu::Song && m_song && m_song->local;
    const bool lyrics = m_menu == Menu::Lyrics;
    const bool currentTrack = m_lyricsPage || source["selectedSongIsCurrent"].toBool();
    const bool timed = currentTrack && !source["lyricDocument"].toObject()["lines"].toArray().isEmpty();
    const bool cantonese = currentTrack && source["canSetCantonese"].toBool();
    const auto provider = source["playingProvider"].toString(source["provider"].toString());
    const bool canSelect = currentTrack && m_player.hasTrack && LyricsController::canSelectSource(provider);
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    const bool sourceHeading = lyrics && canSelect && provider == WebMusic::Id;
#else
    const bool sourceHeading = lyrics && canSelect && provider == "apple";
#endif
    struct Entry {
        QString title;
        QString route;
        bool selected = false;
        QString symbol = {};
    };
    QVector<Entry> entries;
    QString heading;
    QString explanation;
    double width = 244.;
    double left = 373. - width;
    if (m_menu == Menu::Mode) {
        const int active = modeIndex(queuePage ? m_queue.mode : m_player.mode);
        for (int i = 0; i < int(std::size(PlaybackModes)); ++i) {
            const auto &mode = PlaybackModes[i];
            entries.append(
                Entry{mode.title, QStringLiteral("player:mode:") + mode.key, i == active, mode.symbol});
        }
    } else if (lyrics) {
        width = 332.;
        left = 373. - width;
        if (sourceHeading) {
            const auto selected = source["appleLyricSource"].toString("auto");
            for (const auto &[id, name] : LyricsController::appleSources()) {
                entries.append(Entry{name, "player:lyrics-source:" + id, selected == id});
            }
        } else if (canSelect) {
            entries.append(Entry{"歌词来源", "player:lyrics-sources", false, "text.magnifyingglass"});
        }
        if (cantonese) {
            entries.append(
                Entry{source["cantoneseOverride"].toBool() ? "恢复本曲语言自动识别" : "本曲按粤语注音",
                      "player:lyrics-cantonese"});
        }
    } else if (m_menu == Menu::Queue) {
        width = 303.;
        left = 373. - width;
        entries.append(Entry{m_queue.current.isEmpty() ? "清空队列" : "清空队列，保留当前歌曲",
                             "player:clear", false, "trash"});
    } else if (m_menu == Menu::Quality) {
        width = 268.;
        left = (393. - width) * .5;
        heading = "音质偏好";
        explanation = QStringLiteral("当前播放 · ") + m_quality.actual;
        for (const auto &option : m_quality.options) {
            entries.append(Entry{option.title, "quality:set:" + option.id, option.id == m_quality.selected});
        }
    } else if (m_menu == Menu::Song) {
        entries.append(Entry{"播放模式", "mobile:queue-modes"});
        if (timed || canSelect || cantonese) {
            entries.append(Entry{"歌词设置", "mobile:lyrics-options"});
        }
    }
    if (m_menu == Menu::Song && m_song) {
        if (inlineQueue && m_currentOffscreen) {
            entries.append(Entry{"定位当前播放位置", "mobile:locate-current", false, "scope"});
        }
        const auto &actions = m_song->actions;
        auto add = [&](const SongDetailCard::Action &action, const QString &symbol) {
            if (action.route.isEmpty() || action.route == "music:comments") {
                return;
            }
            // 共用的横屏标签自带文本图标，竖屏菜单将图标放在统一的尾列。
            auto label = action.label;
            if (label.startsWith("＋ ") || label.startsWith("▷ ") || label.startsWith("↗ ")) {
                label.remove(0, 2);
            }
            entries.append(Entry{label, action.route, false, symbol});
        };
        add(actions.playlist, "text.badge.plus");
        for (const auto &action : actions.extra) {
            add(action, action.route == "music:play-next" ? "text.insert" : "text.append");
        }
        add(actions.artist, "person");
        add(actions.album, "square.stack");
        entries.append(Entry{"查看封面", "viewer", false, "photo"});
        if (!m_song->local && source["officialPlayback"].toBool()) {
            entries.append(Entry{"官方客户端", "music:official", false, "arrow.up.right"});
        }
        if (inlineQueue && m_queue.tracks.size() > 1) {
            width = 276.;
            left = 373. - width;
            entries.append(Entry{"清空队列，保留当前歌曲", "player:clear", false, "trash"});
        }
        if (localSummary) {
            // 保留本地音频的四行文件摘要，避免操作菜单变窄后截掉采样率、日期或版权。
            width = 353.;
            left = 20.;
            heading = "歌曲操作";
            explanation = source["detailBody"].toString();
        }
    }
    // 由内容确定菜单高度。矮窗口和档位较多的音源仍能到达每一项。
    const double row = std::max(46., m_settingsTouchSize);
    const double detailSize = localSummary ? 12. : 13.;
    const int lines =
        heading.isEmpty() ? 0 : int(c.wrap(explanation, width - 32., detailSize, "regular").size());
    double header = 0.;
    if (lyrics) {
        header = 48. + (timed ? 86. : 0.) + (sourceHeading ? 30. : 0.);
    } else if (!heading.isEmpty()) {
        header = 41. + 18. * (localSummary ? std::min(4, lines) : lines);
    }
    const double room = m_height - BottomGestureInset - TopSafeInset;
    const int capacity = std::max(2, int((room - header - 12.) / row));
    const bool paged = entries.size() > capacity;
    const int perPage = paged ? capacity - 1 : capacity;
    const int pages = std::max(1, (int(entries.size()) + perPage - 1) / perPage);
    const int first = (m_menuPage % pages) * perPage;
    const int count = std::min(perPage, int(entries.size()) - first);
    const double height = 12. + header + (count + (paged ? 1 : 0)) * row;
    // 播放模式与歌曲操作共用右上角“更多”的锚点，音质选择靠近对应徽标。
    const double anchor = m_menu == Menu::Quality ? m_menuAnchorY - height - 42. : TopSafeInset + 52.;
    const double top =
        std::clamp(anchor, TopSafeInset, std::max(TopSafeInset, m_height - BottomGestureInset - height));
    const QRectF panel(left, top, width, height);
    if (c.appleGlass()) {
        c.beginGlassSurface(panel, 24.);
    } else {
        auto surface = c.surface;
        surface[3] = 1.;
        if (c.glass()) {
            surface = {.12, .16, .21, .99};
        }
        c.roundedFill(panel.adjusted(-.75, -.75, .75, .75), 19., c.line);
        c.roundedFill(panel, 18., surface);
    }
    if (lyrics) {
        if (c.appleGlass()) {
            c.symbol("chevron.left", left + 22., top + 27., 14., "semibold", c.ink);
        } else {
            c.icon("back", left + 13., top + 18., 20.);
        }
        c.text("歌词设置", left + 39., top + 18., 16., width - 55., "demibold");
        c.hit({left, top + 4., width, 46.}, "mobile:song-options", "返回歌曲操作");
        if (timed) {
            const double offset = source["lyricOffsetMs"].toDouble();
            QString value = QStringLiteral("0.0 s");
            if (offset != 0.) {
                value = (offset > 0. ? QStringLiteral("已提前 ") : QStringLiteral("已延后 ")) +
                        QString::number(std::abs(offset) / 1000., 'f', 1) + " s";
            }
            const double y = top + 54.;
            c.text("歌词偏移", left + 16., y, 14., 140., "demibold");
            c.rightText(value, panel.right() - 16., y, 13., "regular", c.muted);
            if (c.appleGlass()) {
                c.fill({left + 126., y + 38., .6, 20.}, c.line);
                c.fill({left + 245., y + 38., .6, 20.}, c.line);
            }
            c.button({left + 10., y + 26., 113., 44.}, "提前 0.2 s", "player:lyrics-earlier");
            c.button({left + 129., y + 26., 113., 44.}, "延后 0.2 s", "player:lyrics-later");
            c.button({left + 248., y + 26., 74., 44.}, "重置", "player:lyrics-reset");
        }
        if (sourceHeading) {
            c.text("歌词来源", left + 16., top + header - 22., 14., width - 32., "demibold");
        }
    }
    if (!heading.isEmpty()) {
        c.text(heading, left + 16., top + 14., 15., width - 32., "demibold");
        c.paragraph(explanation, left + 16., top + 38., detailSize, width - 32., c.muted, "regular",
                    localSummary ? 4 : 0, 18. / detailSize);
    }
    for (int i = 0; i < count + (paged ? 1 : 0); ++i) {
        const auto item = i < count
                              ? entries[first + i]
                              : Entry{QStringLiteral("更多选项  %1 / %2").arg(first / perPage + 1).arg(pages),
                                      "mobile:menu-next"};
        const double y = top + 6. + header + i * row;
        if (i || header > 0.) {
            c.fill({left + 16., y, width - 32., .6}, c.line);
        }
        const auto color = item.route == "player:clear" ? c.likedColor() : c.ink;
        const bool mode = m_menu == Menu::Mode && i < count;
        const double center = y + row * .5;
        if (mode) {
            if (c.appleGlass()) {
                c.symbol(item.symbol, left + 26., center, 15., "medium", color);
            } else {
                c.icon(QStringLiteral("mode-") + PlaybackModes[first + i].key, left + 16., center - 10., 20.,
                       color);
            }
        }
        c.text(item.title, left + (mode ? 48. : 16.), center - 9., 16., width - (mode ? 90. : 58.),
               item.selected ? "demibold" : "regular", color);
        auto label = item.title;
        if (item.route == "mobile:queue-modes") {
            const auto current = modeLabel(m_player.mode);
            c.rightText(current, panel.right() - 36., center - 8., 14., "regular", c.muted);
            label += "，" + current;
        }
        if (item.route == "mobile:queue-modes" || item.route == "mobile:lyrics-options") {
            if (c.appleGlass()) {
                c.symbol("chevron.right", panel.right() - 22., center, 12., "semibold", c.muted);
            } else {
                c.icon("chevron-right", panel.right() - 30., center - 8., 16., c.muted);
            }
        } else if (item.selected) {
            if (c.appleGlass()) {
                c.symbol("checkmark", panel.right() - 25., center, 15., "semibold", c.ink);
            } else {
                c.centered("✓", panel.right() - 25., center, 17., "demibold");
            }
            label += "，已选择";
        } else if (!mode && c.appleGlass() && !item.symbol.isEmpty()) {
            c.symbol(item.symbol, panel.right() - 26., center, 16., "regular", color);
        }
        c.hit({left, y, width, row}, item.route, label);
    }
    if (c.appleGlass()) {
        c.endGlassSurface();
    }
}
