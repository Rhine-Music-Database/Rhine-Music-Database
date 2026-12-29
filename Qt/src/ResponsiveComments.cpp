#include "ResponsiveHudLayout.h"
#include <QJsonArray>
#include <QStringList>
#include <QVector>
#include <algorithm>

namespace {
QString replyText(const QJsonObject &reply) {
    auto prefix = reply["nickname"].toString();
    const auto target = reply["replyTo"].toString();
    if (!target.isEmpty()) {
        prefix += QStringLiteral(" 回复 @") + target;
    }
    return prefix + QStringLiteral("：") + reply["content"].toString();
}
}

// 评论列表单独滚动，页头始终保留歌曲名与排序入口。
void ResponsiveHudLayout::commentsHeader(ResponsiveHudCanvas &c, const QJsonObject &comments) {
    const double touch = std::max(48., m_settingsTouchSize);
    c.icon("back", 19., 72., 24.);
    c.hit({31. - touch / 2., 84. - touch / 2., touch, touch}, "music:comments-close", "返回");
    c.text("歌曲评论", 59., 63., 21., 90., "bold");
    if (comments["total"].toInt() > 0) {
        c.text(comments["totalLabel"].toString(), 152., 69., 13., 62., "regular", c.muted);
    }
    c.text(comments["trackName"].toString(), 59., 91., 13., 150., "regular", c.muted);

    const bool newest = comments["sort"] == "new";
    const QRectF group{216., 68., 112., 34.};
    c.fillSurface(group, c.raised, HudUi::Shape::Capsule);
    for (int i = 0; i < 2; ++i) {
        const bool selected = newest == (i == 1);
        const QString title = i ? "最新" : "热门";
        const double x = group.left() + 28. + i * 56.;
        if (selected) {
            c.fillSurface({x - 26., 70., 52., 30.}, c.glass() ? QJsonArray{1., 1., 1., .19} : c.paper,
                          HudUi::Shape::Capsule);
        }
        c.centered(title, x, 85., 13., selected ? "demibold" : "regular", selected ? c.ink : c.muted);
        c.hit({x - 28., 85. - touch / 2., 56., touch}, i ? "comments:sort:new" : "comments:sort:hot",
              title + (selected ? "，已选择" : ""));
    }
    if (c.appleGlass()) {
        c.symbol("arrow.clockwise", 356., 85., 17., "medium", c.ink);
    } else {
        c.centered("刷新", 356., 85., 13., "demibold");
    }
    c.hit({329., 85. - touch / 2., 55., touch}, "comments:refresh", "刷新评论");
    c.fill({20., CommentsListTop - 1., 353., .6}, c.line);
}

double ResponsiveHudLayout::commentsPage(ResponsiveHudCanvas &c, const QJsonObject &source) {
    const auto comments = source["comments"].toObject();
    const auto items = comments["items"].toArray();
    const auto status = comments["status"].toString();
    double y = c.contentTop() + 16. - m_scroll;
    if (status == "loading" || status == "idle") {
        const auto message = comments["message"].toString().isEmpty() ? QStringLiteral("正在读取评论…")
                                                                     : comments["message"].toString();
        y = c.paragraph(message, 20, y + 8, 13, 353, c.muted, "regular", 0) + 16;
        return y + m_scroll + 20;
    }
    if (status == "error" || status == "empty") {
        const auto message = comments["message"].toString().isEmpty() ? QStringLiteral("暂无评论")
                                                                     : comments["message"].toString();
        y = c.paragraph(message, 20, y + 8, 13, 353, c.muted, "regular", 0) + 16;
        c.button({20, y, 353, 44}, "重新加载", "comments:retry");
        y += 60;
        return y + m_scroll + 20;
    }

    for (const auto &value : items) {
        const auto item = value.toObject();
        const auto id = item["id"].toString();
        const QRectF avatar{20, y, 30, 30};
        const auto avatarKey = item["avatarKey"].toString();
        if (!avatarKey.isEmpty()) {
            if (c.glass()) {
                c.roundedImage(avatarKey, avatar, avatar.width() / 2);
            } else {
                c.image(avatarKey, avatar);
            }
        } else {
            c.fillSurface(avatar, c.raised, HudUi::Shape::Capsule);
            c.border(avatar, c.line);
            c.centered(item["nickname"].toString().left(1), 35, y + 16, 12, "demibold", c.ink);
        }
        c.text(item["nickname"].toString(), 58, y + 1, 13, 220, "demibold");
        const auto time = item["timeLabel"].toString();
        if (!time.isEmpty()) {
            c.rightText(time, 373, y + 3, 11, "regular", c.muted);
        }

        const auto expanded = item["expanded"].toBool();
        auto lines = c.wrap(item["content"].toString(), 315, 13);
        const bool truncated = !expanded && lines.size() > 6;
        const int shown = truncated ? 6 : int(lines.size());
        double contentY = y + 24;
        for (int index = 0; index < shown; ++index) {
            c.text(lines.at(index), 58, contentY, 13, 315);
            contentY += 23;
        }
        double metaY = contentY + 5;
        c.text(QStringLiteral("♥ ") + item["likedLabel"].toString(), 58, metaY, 12, 90, "regular",
               c.muted);
        const auto replyCount = item["replyCount"].toInt();
        const auto repliesExpanded = item["repliesExpanded"].toBool();
        if (replyCount > 0) {
            const auto label = repliesExpanded ? QStringLiteral("收起回复 ↑")
                                               : QString::number(replyCount) + QStringLiteral(" 条回复 ↓");
            c.text(label, 152, metaY, 12, 130, "regular", c.muted);
            c.hit({144, metaY - 12, 150, 44}, "comments:replies:" + id, label);
        }
        if (truncated || expanded) {
            const auto label = expanded ? QStringLiteral("收起") : QStringLiteral("展开全文");
            c.text(label, 313, metaY, 12, 60, "regular", c.muted);
            c.hit({305, metaY - 12, 68, 44}, "comments:expand:" + id, label);
        }

        double afterMeta = metaY + 24;
        const auto replies =
            repliesExpanded ? item["replies"].toArray() : item["inlineReplies"].toArray();
        if (!replies.isEmpty() || item["repliesLoading"].toBool() ||
            !item["repliesError"].toString().isEmpty()) {
            const double blockTop = afterMeta + 2;
            QVector<QStringList> wrapped;
            double blockHeight = 12;
            for (const auto &replyValue : replies) {
                const auto replyLines = c.wrap(replyText(replyValue.toObject()), 297, 12);
                wrapped.append(replyLines);
                blockHeight += replyLines.size() * 20 + 6;
            }
            QString statusText;
            QString statusAction;
            if (item["repliesLoading"].toBool()) {
                statusText = QStringLiteral("正在加载回复…");
            } else if (!item["repliesError"].toString().isEmpty()) {
                statusText = QStringLiteral("回复加载失败，点击重试");
                statusAction = "comments:replies:" + id;
            } else if (replyCount > replies.size() && !repliesExpanded) {
                statusText = QStringLiteral("查看全部 %1 条回复 ↓").arg(replyCount);
                statusAction = "comments:replies:" + id;
            } else if (repliesExpanded && item["repliesHasMore"].toBool()) {
                statusText = QStringLiteral("查看更多回复 ↓");
                statusAction = "comments:replies-more:" + id;
            }
            if (!statusText.isEmpty()) {
                blockHeight += 24;
            }
            c.fillSurface({58, blockTop, 315, blockHeight}, c.surface);
            double replyY = blockTop + 8;
            for (const auto &replyLines : wrapped) {
                for (const auto &line : replyLines) {
                    c.text(line, 68, replyY, 12, 297, "regular", c.muted);
                    replyY += 20;
                }
                replyY += 6;
            }
            if (!statusText.isEmpty()) {
                c.text(statusText, 68, replyY + 1, 12, 293, "regular", c.muted);
                if (!statusAction.isEmpty()) {
                    c.hit({58, replyY - 12, 315, 40}, statusAction, statusText);
                }
            }
            afterMeta = blockTop + blockHeight + 10;
        }

        const auto rowBottom = afterMeta + 6;
        c.fill({20, rowBottom, 353, .6}, c.line);
        y = rowBottom + 12;
    }

    if (comments["hasMore"].toBool()) {
        if (comments["loadingMore"].toBool()) {
            c.centered("正在加载更多…", 196.5, y + 22, 12, "regular", c.muted);
        } else {
            c.button({20, y, 353, 44}, "加载更多评论 ↓", "comments:load-more");
        }
        y += 56;
    } else if (!items.isEmpty()) {
        c.centered("已显示全部评论", 196.5, y + 18., 12., "regular", c.muted);
        y += 56;
    }
    return y + m_scroll + 20;
}
