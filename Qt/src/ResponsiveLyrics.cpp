#include "ResponsiveHudLayout.h"
#include "MusicData.h"
#include "LyricsController.h"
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
#ifdef RHINE_MUSICKIT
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
#ifdef RHINE_MUSICKIT
            if (isActive && original) {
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

/** 右上“更多”面板：歌曲页沿用原歌曲卡片动作，歌词页只保留歌词相关操作。 */
void ResponsiveHudLayout::optionsSheet(ResponsiveHudCanvas &c, const QJsonObject &source) {
    c.fields.remove("seek");
    c.fields.remove("volume");
    const bool timed = m_lyricsPage && !source["lyricDocument"].toObject()["lines"].toArray().isEmpty();
    const bool cantonese = m_lyricsPage && source["canSetCantonese"].toBool();
    const auto provider = source["playingProvider"].toString(source["provider"].toString());
    const bool canSelect = m_lyricsPage && m_player.hasTrack && LyricsController::canSelectSource(provider);
    const bool apple = canSelect && provider == "apple";
    const auto &sources = LyricsController::appleSources();
    const auto rows = (sources.size() + 1) / 2;
    double sheetHeight = 416.;
    if (m_lyricsPage) {
        sheetHeight = 56. + (timed ? 92. : 0.) + (cantonese ? 60. : 0.);
        if (canSelect) {
            sheetHeight += apple ? 36. + rows * 52. : 60.;
        }
        sheetHeight = std::max(116., sheetHeight);
    }
    const double sheetTop = std::max(m_lyricsPage ? 0. : 118., m_height - BottomGestureInset - sheetHeight);
    const double dismissTop = std::min(118., sheetTop);
    c.hit({0, dismissTop, m_pageWidth, m_height - dismissTop}, "mobile:song-options", "收起操作");
    if (c.glass()) {
        c.roundedFill({0, sheetTop, m_pageWidth, m_height - sheetTop + 24}, 24, c.surface);
        c.roundedFill({178, sheetTop + 6, 37, 4}, 2, c.muted);
    } else {
        c.fill({0, sheetTop, m_pageWidth, m_height - sheetTop}, c.surface);
        c.fill({20, sheetTop, 353, 1}, c.line);
    }
    c.text(m_lyricsPage ? "歌词操作" : "歌曲操作", 20, sheetTop + 18, 18, 300, "demibold");
    double y = sheetTop + 56;
    if (m_lyricsPage) {
        if (timed) {
            const double offset = source["lyricOffsetMs"].toDouble();
            QString value = QStringLiteral("0.0 s");
            if (offset != 0.) {
                value = (offset > 0. ? QStringLiteral("已提前 ") : QStringLiteral("已延后 ")) +
                        QString::number(std::abs(offset) / 1000., 'f', 1) + " s";
            }
            c.text("歌词偏移", 20, y, 14, 180, "demibold");
            c.rightText(value, 373, y, 13, "regular", c.muted);
            c.button({20, y + 28, 124, 44}, "提前 0.2 s", "player:lyrics-earlier");
            c.button({153, y + 28, 124, 44}, "延后 0.2 s", "player:lyrics-later");
            c.button({286, y + 28, 87, 44}, "重置", "player:lyrics-reset");
            y += 92;
        }
        if (apple) {
            c.text("歌词来源", 20, y, 14, 353, "demibold");
            const auto selected = source["appleLyricSource"].toString("auto");
            for (int index = 0; index < sources.size(); ++index) {
                const auto &[id, name] = sources.at(index);
                const bool active = selected == id;
                c.button({20 + (index % 2) * 181., y + 28 + (index / 2) * 52., 172, 44},
                         active ? QStringLiteral("✓ ") + name : name, "player:lyrics-source:" + id, false, active);
            }
            y += 36 + rows * 52;
        } else if (canSelect) {
            c.button({20, y, 353, 44}, "歌词来源", "player:lyrics-sources");
            y += 60;
        }
        if (cantonese) {
            c.button({20, y, 353, 44}, source["cantoneseOverride"].toBool() ? "恢复本曲语言自动识别" : "本曲按粤语注音",
                     "player:lyrics-cantonese");
        } else if (!timed && !canSelect) {
            c.text("暂无可用的歌词操作", 20, y, 14, 353, "regular", c.muted);
        }
        return;
    }

    QVector<SongDetailCard::Action> actions;
    if (m_song) {
        const auto &m = *m_song;
        if (!m.actions.playlist.route.isEmpty()) {
            actions.append(m.actions.playlist);
        }
        actions += m.actions.extra;
        for (const auto &action : {m.actions.artist, m.actions.album}) {
            if (!action.route.isEmpty()) {
                actions.append(action);
            }
        }
        // 竖屏没有横屏详情页那个「查看封面」按钮，入口放进歌曲操作面板。
        actions.append(SongDetailCard::Action{"查看封面 ↗", "viewer"});
        if (!m.local && source["officialPlayback"].toBool()) {
            actions.append(SongDetailCard::Action{"官方客户端 ↗", "music:official"});
        }
        if (source["commentsAvailable"].toBool()) {
            actions.append(SongDetailCard::Action{"查看评论", "music:comments"});
        }
    }
    for (int index = 0; index < actions.size(); ++index) {
        c.button({20 + (index % 2) * 181., y + (index / 2) * 52., 172, 44}, actions[index].label,
                 actions[index].route);
    }
    y += ((actions.size() + 1) / 2) * 52 + 12;
    if (m_song) {
        c.text(m_song->album + " / " + m_song->duration, 20, y, 12, 353, "regular", c.muted);
        c.paragraph(source["detailBody"].toString(), 20, y + 25, 12, 353, c.muted, "regular", 4);
    }
}
