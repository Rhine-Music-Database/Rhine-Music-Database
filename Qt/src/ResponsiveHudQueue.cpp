#include "ResponsiveHudLayout.h"
#include "MusicData.h"
#include "PlaybackQueue.h"
#include <algorithm>
#include <cmath>
#include <numeric>

void ResponsiveHudLayout::setQueue(const PlaybackQueueCard::Model &model) {
    const bool indexChanged = m_queue.currentIndex != model.currentIndex;
    const bool tracksChanged = m_queue.tracks != model.tracks;
    // 删除历史行时，下标和总数同步减少。随机重排也可能合并重复项，仍需定位待播段。
    const bool shuffleChanged = (m_queue.mode == "shuffle") != (model.mode == "shuffle");
    const auto removed = m_queue.tracks.size() - model.tracks.size();
    const bool removedHistory = removed > 0 && m_queue.currentIndex - model.currentIndex == removed;
    if (m_song && (shuffleChanged || (indexChanged && !removedHistory) ||
                   PlaybackQueue::identity(m_queue.current) != PlaybackQueue::identity(model.current))) {
        m_locateCurrent = true;
    }
    if (indexChanged || tracksChanged) {
        ++m_queueRevision;
        if (indexChanged || !m_queueDrag.dropping || m_queue.tracks.size() != model.tracks.size()) {
            m_queueDrag = {};
        }
    }
    m_queue = model;
}

bool ResponsiveHudLayout::queueMatches(quint64 revision, const QJsonArray &tracks, int current) const {
    return !blockingMenu() && revision == m_queueRevision && current == m_queue.currentIndex &&
           tracks == m_queue.tracks;
}

void ResponsiveHudLayout::previewQueueMove(int from, int to, double centerY) {
    // 和歌单共用让位动画。只对待播段编号，历史和当前歌曲不参加拖动。
    const int first = m_queue.currentIndex + 1;
    if (from < first || to < first || from >= m_queue.tracks.size() || to >= m_queue.tracks.size()) {
        m_queueDrag = {};
        return;
    }
    auto &drag = m_queueDrag;
    if (drag.dropping || drag.source != from - first) {
        drag = {};
    }
    drag.centerY = centerY;
    if (drag.target == to - first) {
        return;
    }
    QVector<int> order(m_queue.tracks.size() - first);
    std::iota(order.begin(), order.end(), 0);
    order.move(from - first, to - first);
    drag.retarget(std::move(order), from - first, to - first, 1);
}

void ResponsiveHudLayout::finishQueueMove(bool commit) {
    auto &drag = m_queueDrag;
    if (!commit || !drag.active() || m_reduced) {
        drag = {};
        return;
    }
    // 队列已经采用新顺序，落点动画继续使用剩余位移。
    drag.dropping = true;
    drag.source = drag.landing;
    std::iota(drag.order.begin(), drag.order.end(), 0);
}

namespace {
// 和歌曲信息共用左右边界、文字起点及喜欢按钮的中线。
constexpr double QueueInset = 20.;
constexpr double QueueWidth = 393. - 2. * QueueInset;
constexpr double QueueRight = QueueInset + QueueWidth;
constexpr double QueueGap = 12.;
constexpr double QueueTitleX = QueueInset + 48. + QueueGap;
constexpr double GripCenter = QueueRight - 24.;

QJsonArray queueTint(QJsonArray ink, double opacity) {
    ink[3] = opacity;
    return ink;
}

void queueArtwork(ResponsiveHudCanvas &c, const QString &image, const QRectF &r, double radius) {
    if (!image.isEmpty()) {
        c.roundedImage(image, r, radius, true);
        return;
    }
    c.roundedFill(r, radius, queueTint(c.ink, .11));
    if (c.appleGlass()) {
        c.symbol("music.note", r.center().x(), r.center().y(), r.height() * .42, "medium",
                 queueTint(c.ink, .52));
    } else {
        c.icon("music-note-list", r.x() + r.width() / 4., r.y() + r.height() / 4., r.width() / 2., c.muted);
    }
}
} // namespace

// 播放模式放在与歌词共用的歌曲信息下方。极矮窗口仍可从右上角更多菜单切换。
double ResponsiveHudLayout::queueModes(ResponsiveHudCanvas &c, const QJsonObject &s, double bottom) {
    const double top = m_songLayout.lyricsTop;
    if (bottom - top < MinInlineQueueHeight) {
        return TopSafeInset + NavigationHitHeight;
    }
    if (c.appleGlass()) {
        c.ink = {1., 1., 1., 1.};
    }
    constexpr double pillWidth = (QueueWidth - 3. * QueueGap) / 4.;
    constexpr double pillHeight = 37.;
    const double touch = m_settingsTouchSize;
    const double modeY = m_songLayout.infoTop + SongInfoHeight + QueueInset + pillHeight * .5;
    const auto palette = s["queueModeColors"].toObject();
    const auto selectedFill = palette["fill"].toArray();
    const auto selectedInk = palette["ink"].toArray();
    const auto pill = [&](int column, const QString &symbol, const QString &icon, const QString &action,
                          const QString &label, bool selected) {
        const double x = QueueInset + pillWidth * .5 + column * (pillWidth + QueueGap);
        const double press = !action.isEmpty() && action == s["pressedSongAction"].toString()
                                 ? std::clamp(s["songPress"].toDouble(), 0., 1.)
                                 : 0.;
        const double zoom = 1. + (m_reduced ? 0. : press * .05);
        c.save();
        c.translate(x, modeY);
        c.commands.append(QJsonArray{"scale", zoom, zoom});
        const bool tinted = selected && selectedFill.size() == 4 && selectedInk.size() == 4;
        const auto face = tinted ? selectedFill : queueTint(c.ink, (selected ? .76 : .115) + press * .12);
        c.roundedFill({-pillWidth * .5, -pillHeight * .5, pillWidth, pillHeight}, pillHeight * .5, face);
        const auto contrast =
            c.ink[0].toDouble() >= .5 ? QJsonArray{0., 0., 0., .62} : QJsonArray{1., 1., 1., .95};
        const auto tint = tinted     ? selectedInk
                          : selected ? contrast
                                     : queueTint(c.ink, action.isEmpty() ? (column == 2 ? .55 : .10) : 1.);
        if (column == 3) {
            c.ellipseOutline({-10., -5.5, 11., 11.}, tint, 2.2);
            c.ellipseOutline({-.8, -4.5, 9., 9.}, tint, 4.6);
        } else if (c.appleGlass()) {
            c.symbol(symbol, 0., 0., column == 2 ? 15.5 : 15., "bold", tint);
        } else if (column == 2) {
            c.centered("∞", 0., 0., 24., "demibold", tint);
        } else {
            c.icon(icon, -11., -11., 22., tint);
        }
        c.restore();
        c.hit({x - pillWidth * .5, modeY - touch * .5, pillWidth, touch}, action, label);
    };
    const auto &mode = m_queue.mode;
    const bool shuffle = mode == "shuffle";
    const bool one = mode == "one";
    const bool repeat = mode == "all";
    pill(0, "shuffle", "mode-shuffle", shuffle ? "player:mode:off" : "player:mode:shuffle",
         shuffle ? "关闭随机播放" : "随机播放", shuffle);
    pill(1, one ? "repeat.1" : "repeat", one ? "mode-one" : "mode-all",
         one      ? "player:mode:off"
         : repeat ? "player:mode:one"
                  : "player:mode:all",
         one      ? "关闭单曲循环"
         : repeat ? "切换为单曲循环"
                  : "列表循环",
         repeat || one);
    // 当前播放源没有接续推荐接口，不把无限播放误接到列表循环。
    pill(2, "infinity", {}, {}, {}, false);
    const auto transition = s["queueTransition"];
    const bool on = transition.toBool();
    pill(3, {}, {},
         !transition.isBool() ? QString()
         : on                 ? "setting:apple-smart-transition:off"
                              : "setting:apple-smart-transition:on",
         on ? "关闭智能过渡" : "开启智能过渡", on);
    // 标题首行字形距裁剪区顶端约 6.75 pt，按字形上沿计算按钮下方的留白。
    return modeY + pillHeight * .5 + QueueInset - 6.75;
}

double ResponsiveHudLayout::upcomingQueue(ResponsiveHudCanvas &c, const QJsonObject &s) {
    const int total = int(m_queue.tracks.size());
    const int current = m_queue.currentIndex;
    const bool pinned = current >= 0 && current < total;
    const int before = pinned ? current : 0;
    const int next = pinned ? current + 1 : 0;
    const double top = c.contentTop();
    const double viewport = std::max(0., c.interactionBottom() - top);
    constexpr double coverSide = 44.;
    constexpr double swipe = 78.;
    const double heading = viewport >= 108. ? 46.25 : viewport >= 82. ? 26. : 0.;
    // 标准高度下排五张完整封面，末张结束于进度条上方。矮屏保持行距，滚动查看余下歌曲。
    const double fiveRows = (c.contentBottom - top - heading - coverSide * .5) / 4.5;
    const double row = std::max(m_settingsTouchSize, std::clamp(fiveRows, 51., 55.));
    const double gripWidth = std::max(48., m_settingsTouchSize);
    const double gripLeft = GripCenter - gripWidth * .5;
    const double anchor = before ? heading + before * row : 0.;
    // 首屏固定从下一首开始。即使只剩一首也不把历史顶上来，回滚仍能访问之前的歌曲。
    const double after = next < total ? heading + (total - next) * row : 0.;
    const double length = anchor + (after > 0. ? std::max(viewport, after) : 0.);
    if (m_locateCurrent) {
        m_scroll = anchor;
        m_locateCurrent = false;
    }
    m_scroll = HudScroll::clampOffset(m_scroll, length, viewport);
    const double target = after > 0. ? anchor : std::max(0., anchor - row);
    m_currentOffscreen = pinned && (target + row <= m_scroll || target >= m_scroll + viewport);
    if (total <= int(pinned)) {
        c.centered("暂无其他待播歌曲", 196.5, top + viewport * .45, 16., "demibold");
        return top;
    }
    const auto source = s["queueSourceName"].toString(s["providerName"].toString());
    if (c.appleGlass()) {
        c.ink = {1., 1., 1., 1.};
    }
    const auto muted = queueTint(c.ink, .63);
    const bool canMove = s["queueCanReorder"].toBool(true) && total - next > 1;
    auto &drag = m_queueDrag;
    if (!canMove) {
        drag = {};
    } else if (drag.active()) {
        drag.advance(m_time, m_reduced);
    }
    const auto swipeToken = s["swipeToken"].toString();
    const auto tokenFor = [&](int index) {
        return "queue:" + QString::number(index) + ":" +
               PlaybackQueue::identity(m_queue.tracks.at(index).toObject());
    };
    const auto distance = [&](int index) {
        return !swipeToken.isEmpty() && swipeToken == tokenFor(index)
                   ? std::clamp(s["swipeDistance"].toDouble(), 0., swipe + 26.)
                   : 0.;
    };
    const auto paintRow = [&](int index, double cy, bool lifted) {
        const auto track = m_queue.tracks.at(index).toObject();
        const auto url = track["cover"].toString();
        const auto image = m_queue.image && !url.isEmpty() ? m_queue.image(url) : url;
        const auto title = track["title"].toString();
        const bool movable = index >= next && canMove;
        const double reveal = distance(index);
        const double y = cy - row * .5;
        const bool fading = !lifted && !reveal && m_scroll + viewport < length - .1;
        c.save();
        if (lifted) {
            CollectionDetailCard::appendLift(c.commands, {16., y, 361., row}, drag, c.ink[0].toDouble() > .5,
                                             c.glass());
        } else if (fading) {
            c.alpha(std::clamp((c.contentBottom - y) / 68., .14, 1.));
        }
        // 完全展开时封面刚好滑出，标题在左侧保留一个图文间距。
        c.translate(-reveal * (QueueTitleX - QueueGap) / swipe, 0.);
        queueArtwork(c, image, {QueueInset, cy - coverSide * .5, coverSide, coverSide}, 5.);
        const auto artist = track["artist"].toString();
        const double textWidth = (movable ? gripLeft : QueueRight) - QueueTitleX;
        c.textElided(title, QueueTitleX, cy - (artist.isEmpty() ? 10. : 18.75), 16., textWidth);
        const double fade = fading ? std::clamp((c.contentBottom - cy) / 41., .18, 1.) : 1.;
        c.textElided(artist, QueueTitleX, cy + 2.25, 12.5, textWidth, "regular",
                     queueTint(c.ink, .63 * fade));
        if (movable) {
            for (int bar = -1; bar <= 1; ++bar) {
                c.roundedFill({GripCenter - 10.5, cy + bar * 5. - .65, 21., 1.3}, .65,
                              queueTint(c.ink, lifted ? .72 : .32));
            }
        }
        c.restore();
        if (reveal > .1) {
            const QRectF remove{393. - reveal, cy - coverSide * .5, std::max(0., reveal - QueueInset),
                                coverSide};
            const QJsonArray red{1., .255, .275, 1.};
            if (remove.width() > 0.) {
                c.roundedFill(remove, std::min(coverSide, remove.width()) * .5, red);
            }
            if (reveal >= 44.) {
                const double x = remove.center().x();
                c.roundedFill({x - 9., cy - 9., 18., 18.}, 9., {1., 1., 1., 1.});
                c.roundedFill({x - 4.5, cy - 1., 9., 2.}, 1., red);
            }
        }
    };
    const auto section = [&](int start, int count, double y, bool history) {
        if (count == 0) {
            return;
        }
        if (heading > 0.) {
            c.text(history ? "之前的歌曲" : "继续播放", QueueInset, y + 3.5, 16., QueueWidth, "demibold");
            if (heading > 40. && !source.isEmpty()) {
                c.textElided("来自" + source, QueueInset, y + 24., 12.5, QueueWidth, "regular", muted);
            }
        }
        const double rowsTop = y + heading;
        const auto [first, last] = c.visibleRows(rowsTop, row, count);
        // 屏底露出大半行时，用前一行的留白补足点击区。共用分界避免热区交叠或侵入进度条。
        const auto hitEdge = [&](double edge) {
            constexpr double touch = 44.;
            const double remaining = c.interactionBottom() - edge;
            return remaining >= row * .5 && remaining < touch
                       ? std::max(edge - (row - touch), c.interactionBottom() - touch)
                       : edge;
        };
        // 热区固定在原始槽位。邻行让位时，手指下的落点始终按原始行号计算。
        for (int i = first; i < last; ++i) {
            const int index = start + i;
            const double rowY = rowsTop + i * row;
            const auto title = m_queue.tracks.at(index).toObject()["title"].toString();
            const auto token = tokenFor(index);
            const double hitTop = hitEdge(rowY);
            const double hitHeight = hitEdge(rowY + row) - hitTop;
            const bool movable = !history && canMove;
            const double reveal = distance(index);
            if (reveal >= 44.) {
                c.hit({393. - reveal, hitTop, reveal, hitHeight}, "mobile:swipe-queue:" + token,
                      "移除 " + title);
            } else if (movable && reveal < .1) {
                c.hit({gripLeft, hitTop, gripWidth, hitHeight},
                      "queue:grip:" + QString::number(m_queueRevision) + ":" + QString::number(index),
                      "调整顺序，" + title);
            }
            c.hit({0., hitTop, (movable ? gripLeft : 393.) - reveal, hitHeight},
                  "player:queue:" + QString::number(index), title,
                  {{"queueItem", token}, {"swipeToken", token}, {"swipeWidth", swipe}});
            if (history || !drag.active()) {
                paintRow(index, rowY + row * .5, false);
            }
        }
        if (!history && drag.active()) {
            for (const auto &place : drag.placements(first, last, rowsTop, row, c.unit)) {
                paintRow(start + place.index, place.top + row * .5, place.floating);
            }
        }
    };
    section(0, before, top - m_scroll, true);
    section(next, total - next, top + anchor - m_scroll, false);
    return top + length;
}

double ResponsiveHudLayout::queue(ResponsiveHudCanvas &c, bool newScope, const QJsonObject &s) {
    const int total = int(m_queue.tracks.size());
    const int current = m_queue.currentIndex;
    const double top = c.contentTop();
    const double viewport = std::max(0., c.interactionBottom() - top);
    constexpr double row = QueueRow;
    const bool volume = m_player.applicationVolume && total > 0;
    const double length = total * row + (volume ? 78. : 0.);
    const double anchor = std::max(0, current) * row;
    if (newScope || m_locateCurrent) {
        m_scroll = anchor;
        m_locateCurrent = false;
    }
    m_scroll = HudScroll::clampOffset(m_scroll, length, viewport);
    const double firstY = top - m_scroll;
    const double currentY = firstY + anchor;
    m_currentOffscreen = current >= 0 && (currentY + row <= top || currentY >= c.interactionBottom());
    if (total == 0) {
        c.centered("播放队列为空", 196.5, top + viewport * .45, 20., "demibold");
        c.centered("播放歌曲后，可以在这里查看和调整队列", 196.5, top + viewport * .45 + 35., 14., "regular",
                   c.muted);
        return top;
    }
    const auto [first, last] = c.visibleRows(firstY, row, total);
    for (int index = first; index < last; ++index) {
        const double y = firstY + index * row;
        const double cy = y + row * .5;
        const auto track = m_queue.tracks[index].toObject();
        const auto url = track["cover"].toString();
        const auto image = m_queue.image && !url.isEmpty() ? m_queue.image(url) : url;
        const auto title = track["title"].toString();
        const auto number = QString::number(index);
        const bool active = index == current;
        const QString token = "queue:" + number + ":" + PlaybackQueue::identity(track);
        const double reveal = !active && token == s["swipeToken"].toString()
                                  ? std::clamp(s["swipeDistance"].toDouble(), 0., 90.)
                                  : 0.;
        c.save();
        c.translate(-reveal, 0.);
        constexpr double size = 50.;
        const QRectF artwork{20., cy - size * .5, size, size};
        c.roundedFill(artwork, 8., c.raised);
        if (image.isEmpty()) {
            c.icon("music-note-list", artwork.center().x() - 11., cy - 11., 22., c.muted);
        } else {
            c.roundedImage(image, artwork, 8.);
        }
        if (active) {
            c.roundedFill(artwork, 8., {0., 0., 0., .48});
            if (m_queue.playing) {
                for (int bar = 0; bar < 3; ++bar) {
                    const double height = bar == 1 ? 22. : bar == 2 ? 15. : 10.;
                    c.roundedFill({36. + bar * 7., y + 34. - height * .5, 4., height}, 2., {1., 1., 1., 1.});
                }
            } else {
                for (const double x : {37., 47.}) {
                    c.roundedFill({x, y + 24., 6., 20.}, 2., {1., 1., 1., 1.});
                }
            }
        }
        const double textX = artwork.right() + 12.;
        const double available = (active ? 310. : 272.) - textX;
        c.text(title, textX, cy - 20., 16., available, active ? "bold" : "demibold");
        c.text(track["artist"].toString(), textX, cy + 3., 13., available, "regular", c.muted);
        c.rightText(MusicData::time(track), active ? 372. : 323., cy - 9., 12., "regular", c.muted);
        if (!active && !reveal) {
            c.icon("close", 343., cy - 9., 18., c.muted);
        }
        c.restore();
        c.fill({textX, y + row - 1., 373. - textX, .6}, c.line);
        QJsonObject gesture{{"queueItem", token}};
        if (!active) {
            gesture["swipeToken"] = token;
            gesture["swipeWidth"] = 80.;
            if (reveal > .1) {
                c.roundedFill({393. - reveal, y + 4., reveal, row - 8.}, 12., {.76, .14, .18, 1.});
                if (reveal >= 44.) {
                    c.centered("移除", 393. - reveal * .5, cy, 15., "demibold", {1., 1., 1., 1.});
                    const double hitHeight = row - 8.;
                    c.hit({393. - reveal, cy - hitHeight * .5, reveal, hitHeight},
                          "mobile:swipe-queue:" + token, "移除 " + title);
                }
            } else {
                c.hit({326., y, 54., row}, "player:remove:" + number, "移除 " + title,
                      {{"queueItem", token}});
            }
        }
        const QString status = active ? (m_queue.playing ? "正在播放，" : "当前歌曲，已暂停，") : "";
        c.hit({14., y, (active ? 363. : 310.) - reveal, row}, "player:queue:" + number, status + title,
              gesture);
    }
    double y = firstY + total * row + 12.;
    if (volume) {
        const auto volume = std::clamp(m_player.volume, 0., 1.);
        c.text(c.glass() ? "音量" : "OUTPUT / 音量", 20, y, c.glass() ? 12 : 9, 353, "regular", c.muted);
        c.fill({20, y + 31, 300, 2}, c.line);
        c.fill({20, y + 31, 300 * volume, 2}, c.ink);
        c.text(QString::number(int(std::lround(volume * 100))) + "%", 328, y + 25, 11, 45, "regular",
               c.muted);
        c.field("volume", {20, y + 16, 300, 32});
        y += 62;
    }
    return top + length;
}
