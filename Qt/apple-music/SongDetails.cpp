#include "SongDetails.h"
#include "Recording.h"
#include <QSet>

namespace AppleMusic::Song {
namespace {
QString title(const QJsonObject &row) {
    return row["uiElement"].toObject()["mainTitle"].toObject()["title"].toString().trimmed();
}

// 不把上游账户标识、头像、图片链接等原始字段带到播放快照或显示层。
QJsonObject comment(const QJsonObject &row) {
    auto content = row["content"].toString().left(4000);
    if (content.trimmed().isEmpty() &&
        (!row["contentPicUrl"].toString().isEmpty() || row["contentStickerExt"].isObject() ||
         row["contentStickerExt"].isArray())) {
        content = "图片评论";
    }
    return {{"id", number(row["commentId"])},
            {"content", content},
            {"nickname", row["user"].toObject()["nickname"].toString().left(100)},
            {"time", row["time"].toInteger()}};
}
}

QString wiki(const QJsonArray &blocks, const QString &source) {
    static const QSet<QString> fields{"songTag",   "songBizTag",    "language",  "bpm",
                                      "songAward", "entertainment", "songAuthor"};
    QStringList lines;
    for (const auto &block : blocks) {
        if (block.toObject()["code"] != "SONG_PLAY_ABOUT_SONG_BASIC") {
            continue;
        }
        for (const auto &entry : block.toObject()["creatives"].toArray()) {
            const auto field = entry.toObject();
            const auto label = title(field);
            if (!fields.contains(field["creativeType"].toString()) || label.isEmpty()) {
                continue;
            }
            QStringList values;
            for (const auto &resource : field["resources"].toArray()) {
                const auto text = title(resource.toObject());
                if (!text.isEmpty()) {
                    values.append(text);
                }
            }
            if (values.isEmpty()) {
                for (const auto &link : field["uiElement"].toObject()["textLinks"].toArray()) {
                    const auto text = link.toObject()["text"].toString().trimmed();
                    if (!text.isEmpty()) {
                        values.append(text);
                    }
                }
            }
            if (!values.isEmpty()) {
                lines.append(label + "：" + values.join(" / "));
            }
        }
        break;
    }
    return lines.isEmpty() ? QStringLiteral("暂无歌曲百科。基础歌曲信息仍可查看。")
                           : lines.join('\n') + '\n' + source;
}

QJsonObject comments(const QJsonObject &page, bool replies, const QString &previous) {
    QJsonArray items;
    for (const auto &value : page["comments"].toArray()) {
        const auto row = value.toObject();
        auto item = comment(row);
        item["location"] = row["ipLocation"].toObject()["location"].toString().left(100);
        item["likedCount"] = row["likedCount"].toInt();
        item["replyCount"] = row["replyCount"].toInt();
        QJsonArray quotes;
        for (const auto &quoted : row["beReplied"].toArray()) {
            quotes.append(comment(quoted.toObject()));
            if (quotes.size() == 2) {
                break;
            }
        }
        item["inlineReplies"] = quotes;
        item["replyTo"] = quotes.at(0).toObject()["nickname"];
        items.append(item);
        if (items.size() == 20) {
            break;
        }
    }
    const auto cursor = page["cursor"].toString(number(page["cursor"])).left(512);
    const auto time = number(page["time"]);
    const auto next = replies ? time : cursor;
    return {{"comments", items},
            {"cursor", cursor},
            {"time", time},
            {"totalCount", page["totalCount"].toInt()},
            {"hasMore", page["hasMore"].toBool() && !items.isEmpty() && !next.isEmpty() && next != previous}};
}
}
