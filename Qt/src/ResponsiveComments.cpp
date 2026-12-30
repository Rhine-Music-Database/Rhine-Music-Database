#include "ResponsiveHudLayout.h"
#include <QJsonArray>
#include <QTextBoundaryFinder>
#include <algorithm>

namespace {
constexpr double Left = 20.;
constexpr double Right = 393. - Left;
constexpr double Avatar = 36.;
constexpr double BodyX = Left + Avatar + 12.;
constexpr double BodyWidth = Right - BodyX;

QJsonArray tinted(QJsonArray ink, double opacity) {
    ink[3] = opacity;
    return ink;
}

// 裁剪边缘的文字和头像逐渐淡去，列表滚动到末尾时最后一条仍能完整读到。
double edgeOpacity(const ResponsiveHudCanvas &c, double center) {
    return std::clamp(std::min((center - c.contentTop()) / 18., (c.contentBottom - center) / 34.), 0., 1.);
}

QString replyText(const QJsonObject &reply) {
    auto prefix = reply["nickname"].toString();
    const auto target = reply["replyTo"].toString();
    if (!target.isEmpty()) {
        prefix += QStringLiteral(" 回复 @") + target;
    }
    return prefix + QStringLiteral("：") + reply["content"].toString();
}

// 头像和署名使用同一基线组，右侧的赞数仅用于阅读，不生成操作热区。
void authorLine(ResponsiveHudCanvas &c, const QJsonObject &item, double y) {
    if (y + Avatar < c.contentTop() || y >= c.contentBottom) {
        return;
    }
    c.save();
    c.alpha(edgeOpacity(c, y + Avatar * .5));
    auto nickname = item["nickname"].toString().trimmed();
    // 某些平台的彩色表情没有字形轮廓，头像使用昵称中首个可绘制的完整字素。
    QTextBoundaryFinder glyph(QTextBoundaryFinder::Grapheme, nickname);
    QString initial;
    for (qsizetype start = 0, end = glyph.toNextBoundary(); end > start;
         start = end, end = glyph.toNextBoundary()) {
        const auto part = nickname.mid(start, end - start);
        if (!part.trimmed().isEmpty() && !c.textBounds(part, 15., Avatar, "demibold").isEmpty()) {
            initial = part;
            nickname.remove(0, start);
            break;
        }
    }
    const auto avatarKey = item["avatarKey"].toString();
    const QRectF avatar{Left, y, Avatar, Avatar};
    if (!avatarKey.isEmpty()) {
        c.roundedImage(avatarKey, avatar, Avatar * .5, true);
    } else {
        c.roundedFill(avatar, Avatar * .5, tinted(c.ink, .115));
        if (initial.isEmpty() && c.appleGlass()) {
            c.symbol("person.fill", avatar.center().x(), avatar.center().y(), 15., "medium", c.muted);
        } else {
            c.centered(initial.isEmpty() ? QStringLiteral("♪") : initial, avatar.center().x(),
                       avatar.center().y(), 15., "demibold", tinted(c.ink, .85));
        }
    }
    const auto secondary = tinted(c.ink, .63);
    const auto count = item["likedLabel"].toString();
    const auto time = item["timeLabel"].toString();
    const double timeWidth = time.isEmpty() ? 0. : c.measure(time, 12.) + 9.;
    double nameLimit = BodyWidth - timeWidth;
    if (!count.isEmpty() && count != "0") {
        const double iconX = Right - c.measure(count, 12.) - 12.;
        if (c.appleGlass()) {
            c.symbol("hand.thumbsup", iconX, y + 9., 12., "regular", secondary);
        } else {
            c.icon("heart", iconX - 7., y + 2., 14., secondary);
        }
        c.rightText(count, Right, y + 2., 12., "regular", secondary);
        nameLimit -= Right - iconX + 20.;
    }
    const double width = c.textElided(nickname, BodyX, y, 14., nameLimit, "demibold", tinted(c.ink, .86));
    if (!time.isEmpty()) {
        c.text(time, BodyX + width + 9., y + 2., 12., timeWidth, "regular", secondary);
    }
    c.restore();
}

double repliesBlock(ResponsiveHudCanvas &c, const QJsonArray &replies, double y) {
    if (replies.isEmpty()) {
        return y;
    }
    constexpr double inset = 12.;
    constexpr double width = BodyWidth - 2. * inset;
    QVector<QStringList> paragraphs;
    double height = 12.;
    for (const auto &reply : replies) {
        const auto lines = c.wrap(replyText(reply.toObject()), width, 13.);
        paragraphs.append(lines);
        height += lines.size() * 20. + 6.;
    }
    if (y + height > c.contentTop() && y < c.contentBottom) {
        const double visibleHeight = std::min(y + height, c.contentBottom) - std::max(y, c.contentTop());
        c.roundedFill({BodyX, y, BodyWidth, height}, 11.,
                      tinted(c.ink, .075 * std::min(1., visibleHeight / 30.)));
        double lineY = y + 10.;
        for (const auto &lines : paragraphs) {
            for (const auto &line : lines) {
                c.text(line, BodyX + inset, lineY, 13., width, "regular",
                       tinted(c.ink, .79 * edgeOpacity(c, lineY + 9.)));
                lineY += 20.;
            }
            lineY += 6.;
        }
    }
    return y + height;
}

double commentRow(ResponsiveHudCanvas &c, const QJsonObject &item, double y, double touch) {
    authorLine(c, item, y);
    const auto id = item["id"].toString();
    const bool expanded = item["expanded"].toBool();
    const auto lines = c.wrap(item["content"].toString(), BodyWidth, 15.);
    const int shown = expanded ? int(lines.size()) : std::min(6, int(lines.size()));
    y += 24.;
    for (int index = 0; index < shown; ++index) {
        if (y + 22. > c.contentTop() && y < c.contentBottom) {
            const auto color = tinted(c.ink, edgeOpacity(c, y + 10.));
            if (index + 1 == shown && shown < lines.size()) {
                c.textElided(lines[index] + "…", BodyX, y, 15., BodyWidth, "regular", color);
            } else {
                c.text(lines[index], BodyX, y, 15., BodyWidth, "regular", color);
            }
        }
        y += 22.;
    }
    const auto count = item["replyCount"].toInt();
    const bool open = item["repliesExpanded"].toBool();
    const auto loaded = item["replies"].toArray();
    const auto replies = open ? loaded : item["inlineReplies"].toArray();
    if (!replies.isEmpty()) {
        y = repliesBlock(c, replies, y + 7.);
    }

    // 预览与完整楼层只保留一个展开入口，重试和翻页使用各自的控制器动作。
    const bool canExpand = lines.size() > shown || expanded;
    const bool loading = item["repliesLoading"].toBool();
    const bool failed = !item["repliesError"].toString().isEmpty();
    const bool more = item["repliesHasMore"].toBool();
    // 预览也可能是该评论引用的上文，不能拿预览条数抵扣实际楼层回复。
    const bool toggle = open || count > 0 || !loaded.isEmpty();
    const auto link = [&](double x, double width, const QString &label, const QString &action) {
        if (y + touch <= c.contentTop() || y >= c.contentBottom) {
            return;
        }
        const double center = y + touch * .5;
        c.text(label, x, center - 10., 13., width, "demibold",
               tinted(c.ink, (action.isEmpty() ? .6 : .8) * edgeOpacity(c, center)));
        c.hit({x - 6., y, width + 6., touch}, action, label);
    };
    if (loading || failed || toggle || canExpand) {
        if (open) {
            link(BodyX, 134., "收起回复", "comments:replies:" + id);
            if (loading) {
                link(BodyX + 144., 80., "加载中…", {});
            } else if (more) {
                link(BodyX + 144., 80., failed ? "重试加载" : "更多回复", "comments:replies-more:" + id);
            }
        } else if (loading && loaded.isEmpty()) {
            link(BodyX, 148., "正在加载回复…", {});
        } else if (failed && loaded.isEmpty()) {
            link(BodyX, 148., "回复加载失败，重试", "comments:replies:" + id);
        } else if (toggle) {
            link(BodyX, 134., QStringLiteral("查看 %1 条回复").arg(count), "comments:replies:" + id);
        }
        if (canExpand) {
            link(Right - 62., 62., expanded ? "收起全文" : "展开全文", "comments:expand:" + id);
        }
        y += touch;
    } else {
        y += 14.;
    }
    return y;
}
} // namespace

// 内嵌评论直接复用歌曲信息，排序栏与队列模式等高、等距，滚动只移动正文。
double ResponsiveHudLayout::commentsHeader(ResponsiveHudCanvas &c, const QJsonObject &source) {
    const auto comments = source["comments"].toObject();
    const bool embedded = m_song.has_value();
    const double touch = std::max(48., m_settingsTouchSize);
    const double center = embedded ? m_songLayout.infoTop + SongInfoHeight + 20. + 18.5 : 85.;
    const double refreshX = embedded ? Right - touch * .5 : 356.;
    const double groupX = embedded ? Right - touch - 124. : 216.;
    if (embedded) {
        if (c.appleGlass()) {
            c.ink = {1., 1., 1., 1.};
        }
        c.text("评论", Left, center - 12., 19., 64., "demibold");
    } else {
        c.icon("back", 19., 72., 24.);
        c.hit({31. - touch / 2., 84. - touch / 2., touch, touch}, "music:comments-close", "返回");
        c.text("歌曲评论", 59., 63., 21., 90., "bold");
        c.text(comments["trackName"].toString(), 59., 91., 13., 150., "regular", c.muted);
    }
    if (comments["total"].toInt() > 0) {
        const double x = embedded ? Left + c.measure("评论", 19., "demibold") + 9. : 152.;
        c.text(comments["totalLabel"].toString(), x, embedded ? center - 7. : 69., 13., groupX - x - 4.,
               "regular", tinted(c.ink, .62));
    }
    const bool newest = comments["sort"] == "new";
    const QRectF group{groupX, center - 17., 112., 34.};
    c.roundedFill(group, 17., tinted(c.ink, .11));
    const double selectorX = tabIndicator("comment-sort", groupX + (newest ? 56. : 0.));
    c.roundedFill({selectorX + 2., center - 15., 52., 30.}, 15., tinted(c.ink, .22));
    for (int i = 0; i < 2; ++i) {
        const bool selected = newest == (i == 1);
        const QString title = i ? "最新" : "热门";
        const double x = groupX + 28. + i * 56.;
        c.centered(title, x, center, 13., selected ? "demibold" : "regular",
                   selected ? c.ink : tinted(c.ink, .73));
        c.hit({x - 28., center - touch * .5, 56., touch}, i ? "comments:sort:new" : "comments:sort:hot",
              title + (selected ? "，已选择" : ""));
    }
    if (c.appleGlass()) {
        const double press =
            source["pressedSongAction"] == "comments:refresh" ? source["songPress"].toDouble() : 0.;
        c.symbol("arrow.clockwise", refreshX, center, 17. + (m_reduced ? 0. : press), "medium",
                 tinted(c.ink, .88));
    } else {
        c.centered("刷新", refreshX, center, 13., "demibold");
    }
    const double refreshWidth = embedded ? touch : 55.;
    c.hit({refreshX - refreshWidth * .5, center - touch * .5, refreshWidth, touch}, "comments:refresh",
          "刷新评论");
    return embedded ? center + touch * .5 + 3.5 : PlaybackListTop;
}

double ResponsiveHudLayout::commentsPage(ResponsiveHudCanvas &c, const QJsonObject &source) {
    const auto comments = source["comments"].toObject();
    const auto items = comments["items"].toArray();
    const auto status = comments["status"].toString();
    const auto message = comments["message"].toString();
    double y = c.contentTop() + 11. - m_scroll;
    const double touch = std::max(44., m_settingsTouchSize);
    const auto action = [&](const QString &title, const QString &route) {
        const double width = std::clamp(c.measure(title, 14., "demibold") + 40., 124., Right - Left);
        const QRectF button{196.5 - width * .5, y, width, touch};
        c.roundedFill(button, touch * .5, tinted(c.ink, .115));
        c.centered(title, 196.5, y + touch * .5, 14., "demibold");
        c.hit(button, route, title);
        y += touch + 12.;
    };
    if (items.isEmpty()) {
        const bool loading = status == "loading" || status == "idle";
        const auto fallback = loading             ? QStringLiteral("正在读取评论…")
                              : status == "error" ? QStringLiteral("暂时无法加载评论")
                                                  : QStringLiteral("暂无评论");
        const auto lines = c.wrap(message.isEmpty() ? fallback : message, Right - Left - 32., 15.);
        const double space = c.contentBottom - c.contentTop() - lines.size() * 23. - (loading ? 0. : 60.);
        y += std::max(0., space * .4);
        for (const auto &line : lines) {
            c.centered(line, 196.5, y + 11., 15., "regular", tinted(c.ink, .74));
            y += 23.;
        }
        if (!loading) {
            y += 16.;
            action("重新加载", "comments:retry");
        }
        return y + m_scroll + 16.;
    }
    for (qsizetype index = 0; index < items.size(); ++index) {
        y = commentRow(c, items.at(index).toObject(), y, touch);
        if (index + 1 < items.size()) {
            c.fill({BodyX, y, BodyWidth, .5}, tinted(c.ink, .13));
        }
        y += 15.;
    }
    if (comments["hasMore"].toBool() && !comments["loadingMore"].toBool()) {
        action(message.isEmpty() ? "加载更多评论" : "加载失败，点按重试", "comments:load-more");
    } else {
        c.centered(comments["loadingMore"].toBool() ? "正在加载更多…" : "已显示全部评论", 196.5, y + 12., 12.,
                   "regular", tinted(c.ink, .54));
        y += 28.;
    }
    return y + m_scroll + 12.;
}
