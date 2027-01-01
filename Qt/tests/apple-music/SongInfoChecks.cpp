#include "Lyrics.h"
#include "Recording.h"
#include "SongInfo.h"
#include "../../community/MusicKitJS/WebSongLabels.h"
#include <QCoreApplication>
#include <QJsonDocument>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            qCritical() << "song info failed" << __LINE__ << #condition;                                     \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

namespace AppleMusic {
struct SongInfoTestAccess {
    static qint64 cooldown(const SongInfo &info) {
        return info.m_limited.remainingTime();
    }
    static void expire(SongInfo &info) {
        info.m_limited = QDeadlineTimer(0);
    }
};
}

namespace {
using AppleMusic::SongInfo;
using AppleMusic::SongInfoTestAccess;

AppleMusic::SongLabels labels(const QString &provider) {
    return provider == "apple" ? AppleMusic::SongLabels{} : webSongLabels();
}

QJsonObject song(const QString &provider) {
    return {{"provider", provider},      {"kind", "song"},
            {"catalogId", "123"},        {"id", "library-i.private"},
            {"title", "Example + Song"}, {"artist", "Example Band"},
            {"album", "Album"},          {"duration", 180000},
            {"libraryId", "private"},    {"secret", "private"}};
}

// 替换传输并保存真实请求。测试必须显式推进每一步才能检查串行回退、合并和过期响应。
struct Network {
    QList<QNetworkRequest> sent;
    QList<SongInfo::Received> replies;
    SongInfo::Fetch transport() {
        return [this](const QNetworkRequest &request, SongInfo::Received reply) {
            const auto url = request.url();
            if (url.scheme() != "https" || url.toString().contains("private") ||
                request.hasRawHeader("Authorization") || request.hasRawHeader("Cookie") ||
                request.attribute(QNetworkRequest::CookieLoadControlAttribute).toInt() !=
                    QNetworkRequest::Manual ||
                request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() !=
                    QNetworkRequest::ManualRedirectPolicy ||
                (url.host() == "lrclib.net") != request.hasRawHeader("Lrclib-App-Id") ||
                (url.host() == "music.163.com") != request.hasRawHeader("Referer")) {
                qFatal("Unexpected metadata request");
            }
            sent.append(request);
            replies.append(std::move(reply));
        };
    }
    void answer(int status, const QByteArray &bytes = {}) {
        if (replies.isEmpty()) {
            qFatal("Missing pending response");
        }
        replies.takeFirst()(status, bytes);
    }
    QString field(const QString &key) const {
        return QUrlQuery(sent.last().url()).queryItemValue(key, QUrl::FullyDecoded);
    }
};

struct Result {
    int count = 0;
    QJsonValue value;
    QString error;
    SongInfo::Reply done() {
        return [this](QJsonValue data, QString message) {
            ++count;
            value = data;
            error = message;
        };
    }
};

bool sources(const QString &provider) {
    const auto track = song(provider);
    const QStringList mirrors{
        "https://amlldb.bikonoo.com/am-lyrics/123.ttml",
        "https://amll.mirror.dimeta.top/api/db/am-lyrics/123.ttml",
        "https://amll-ttml-db.gbclstudio.cn/am-lyrics/123.ttml",
        "https://raw.githubusercontent.com/amll-dev/amll-ttml-db/main/am-lyrics/123.ttml"};
    const auto xml = QByteArrayLiteral(R"(<tt><head><amll:meta key="appleMusicId" value="123"/></head>
        <body><p begin="1.25" end="3.2"><span begin="1.25" end="2">Test</span> <span begin="2" end="3">line</span><span ttm:role="x-bg">背景</span><span ttm:role="x-translation" xml:lang="zh-CN">测试</span></p><p begin="0:00:04.123">Sample</p></body></tt>)");
    for (int hit = 0; hit <= mirrors.size(); ++hit) {
        Network net;
        Result result;
        SongInfo info(provider, net.transport(), labels(provider));
        info.request("lyrics", {track, "auto"}, result.done());
        for (int i = 0; i < mirrors.size() && i <= hit; ++i) {
            CHECK(net.replies.size() == 1 && net.sent.size() == i + 1);
            CHECK(net.sent.last().url().toString() == mirrors[i]);
            if (i == hit) {
                net.answer(200, xml);
            } else if (i == 0 || i == 1) {
                net.answer(i == 0 ? 0 : 404);
            } else {
                net.answer(200, i == 2 ? QByteArray("<html/>") : QByteArray(xml).replace("123", "999"));
            }
        }
        if (hit == mirrors.size()) {
            CHECK(net.sent.last().url().host() == "lrclib.net");
            CHECK(net.sent.last().url().toEncoded().contains("%2B"));
            CHECK(net.sent.last().rawHeader("Lrclib-App-Id").size() > 32);
            net.answer(
                200,
                R"([{"trackName":"Example Song","artistName":"Example Band","duration":181,"syncedLyrics":"[offset:-80]\n[00:10.20][00:02.03]Demo","albumName":"Album"}])");
            CHECK(result.value.toObject()["offsetMs"] == -80);
            CHECK(result.value.toObject()["lines"].toArray().first().toObject()["startMs"] == 2030);
        } else {
            const auto lines = result.value.toObject()["lines"].toArray();
            CHECK(lines.size() == 2 && lines.first().toObject()["text"] == "Test line");
            CHECK(lines.first().toObject()["translation"] == "测试");
            CHECK(lines.last().toObject()["startMs"] == 4123);
        }
        CHECK(result.count == 1 && result.error.isEmpty() && net.replies.isEmpty());
    }
    QJsonObject candidate{{"trackName", "Example Song"},
                          {"artistName", "Example Band"},
                          {"duration", 181},
                          {"syncedLyrics", "[00:01]示例"},
                          {"albumName", "Album"}};
    for (const auto &change :
         {QJsonObject{{"duration", 192}}, QJsonObject{{"artistName", "Other Band"}},
          QJsonObject{{"trackName", "Example Song (Live)"}}, QJsonObject{{"instrumental", true}}}) {
        auto invalid = candidate;
        invalid[change.keys().first()] = change.begin().value();
        CHECK(AppleMusic::Song::bestLyrics(track, {invalid}).isEmpty());
    }
    candidate["trackName"] = "Example Songs";
    CHECK(!AppleMusic::Song::bestLyrics(track, {candidate}).isEmpty());
    return true;
}

bool manual(const QString &provider) {
    for (const auto *choice : {"amll", "lrclib"}) {
        Network net;
        Result result;
        SongInfo info(provider, net.transport(), labels(provider));
        info.request("lyrics", {song(provider), choice}, result.done());
        const int count = QString(choice) == "amll" ? 4 : 1;
        for (int i = 0; i < count; ++i) {
            CHECK(net.replies.size() == 1 && net.sent.last().url().host() != "music.163.com");
            CHECK((net.sent.last().url().host() == "lrclib.net") == (count == 1));
            net.answer(404);
        }
        CHECK(result.error.isEmpty() && result.count == 1 && result.value.toObject().isEmpty());
    }
    Network net;
    Result result;
    SongInfo info(provider, net.transport(), labels(provider));
    auto track = song(provider);
    track["catalogId"] = "";
    info.request("lyrics", {track, "auto"}, result.done());
    CHECK(net.sent.size() == 1 && net.sent.last().url().host() == "lrclib.net");
    net.answer(200, "[]");
    for (int i = 0; i < 2; ++i) {
        CHECK(net.replies.size() == 1 && net.sent.last().url().host() == "music.163.com");
        net.answer(200, R"({"result":{"songCount":0}})");
    }
    CHECK(result.error.isEmpty() && result.count == 1 && net.replies.isEmpty());
    track["provider"] = provider == "apple" ? "apple.web" : "apple";
    info.request("lyrics", {track, "netease"}, result.done());
    CHECK(result.count == 2 && !result.error.isEmpty() && net.replies.isEmpty());
    return true;
}

bool creditLyrics(const QString &provider) {
    Network net;
    Result result;
    SongInfo info(provider, net.transport(), labels(provider));
    auto track = song(provider);
    track.remove("artist");
    track["artists"] = QJsonArray{QJsonObject{{"name", " "}}, QJsonObject{{"name", " Example Band "}}};
    info.request("lyrics", {track, "lrclib"}, result.done());
    CHECK(net.sent.size() == 1 && net.field("artist_name") == "Example Band");
    net.answer(200, R"([{"trackName":"Example Song","artistName":"Example Band","duration":180,
                         "syncedLyrics":"[00:04.00]Example","albumName":"Album"}])");
    CHECK(result.count == 1 && result.error.isEmpty() &&
          !result.value.toObject()["lines"].toArray().isEmpty());
    track["title"] = "Example + Song (Single)";
    const auto fallback = AppleMusic::Song::queries(track);
    CHECK(fallback.value(0) == "Example + Song (Single) Example Band");
    CHECK(fallback.value(1) == "Example + Song Example Band");
    track["artist"] = "Direct Credit";
    CHECK(AppleMusic::Song::queries(track).value(0) == "Example + Song (Single) Direct Credit");
    track.remove("artist");
    track.remove("artists");
    CHECK(AppleMusic::Song::queries(track).isEmpty());
    return true;
}

bool comments(const QString &provider, bool creditsOnly) {
    Network net;
    Result wiki;
    Result hot;
    Result lyrics;
    Result latest;
    Result floor;
    SongInfo info(provider, net.transport(), labels(provider));
    auto track = song(provider);
    track["title"] = "飛鳥 (feat. 阿夏)";
    track["artist"] = "北风";
    track["duration"] = 220000;
    track["artists"] = QJsonArray{QJsonObject{{"id", "private"}}};
    if (creditsOnly) {
        // 真实目录可能只在 relationships.artists 中给出名字，首条关系也可能没有名称。
        track["artist"] = "  ";
        auto credits = track["artists"].toArray();
        credits.append(QJsonObject{{"name", " 北风 "}});
        track["artists"] = credits;
    }
    info.request("wiki", {track}, wiki.done());
    info.request("comments", {track, "private", "hot", 0, ""}, hot.done());
    info.request("lyrics", {track, "netease"}, lyrics.done());
    CHECK(net.sent.size() == 1 && net.sent.first().url().path() == "/api/search/get/web");
    net.answer(0);
    CHECK(net.sent.size() == 2 && net.field("s") == "飞鸟 北风");
    net.answer(
        200,
        R"({"result":{"songs":[{"id":"77","name":"飞鸟","ar":[{"name":"北风"}],"dt":220100,"al":{"name":"Archive"}}]}})");
    CHECK(net.replies.size() == 3 && net.sent.size() == 5);
    CHECK(QUrlQuery(net.sent.at(2).url()).queryItemValue("songId") == "77");
    net.answer(
        200,
        R"({"data":{"blocks":[{"code":"SONG_PLAY_ABOUT_SONG_BASIC","creatives":[{"creativeType":"songTag","uiElement":{"mainTitle":{"title":"曲风"}},"resources":[{"uiElement":{"mainTitle":{"title":"流行"}}}]},{"creativeType":"bpm","uiElement":{"mainTitle":{"title":"BPM"},"textLinks":[{"text":"120"}]}}]}]}})");
    const auto query = QUrlQuery(net.sent[3].url());
    CHECK(query.queryItemValue("threadId") == "R_SO_4_77");
    CHECK(query.queryItemValue("sortType") == "2" &&
          query.queryItemValue("cursor", QUrl::FullyDecoded) == "normalHot#0");
    net.answer(
        200,
        R"({"data":{"totalCount":30,"hasMore":true,"cursor":"next#2","comments":[{"commentId":9007199254740993,"user":{"nickname":"R","userId":"private"},"content":"test","replyCount":2},{"commentId":4,"content":" ","contentStickerExt":{}},{"commentId":5,"contentStickerExt":[]}]}})");
    CHECK(net.field("id") == "77");
    net.answer(200, R"({"lrc":{"lyric":"[00:00.50]test"},"tlyric":{"lyric":"[00:00.50]译文"}})");
    CHECK(wiki.count == 1 && lyrics.count == 1 && hot.count == 1);
    CHECK(wiki.value.toString() == QStringLiteral("曲风：流行\nBPM：120\n") +
                                       (provider == "apple" ? "资料来源：网络" : "来源：网易云音乐百科"));
    CHECK(lyrics.value.toObject()["sourceTrackId"] == "77");
    CHECK(lyrics.value.toObject()["lines"].toArray().first().toObject()["translation"] == "译文");
    const auto page = hot.value.toObject();
    CHECK(!QJsonDocument(page).toJson().contains("private"));
    CHECK(page["hasMore"] == true && page["totalCount"] == 30);
    const auto rows = page["comments"].toArray();
    CHECK(rows.first().toObject()["id"] == "9007199254740993" && rows.first().toObject()["nickname"] == "R");
    CHECK(rows.at(1).toObject()["content"] == "图片评论" && rows.at(2).toObject()["content"] == "图片评论");
    info.request("comments", {track, "private", "new", 1, page["cursor"]}, latest.done());
    CHECK(net.field("pageNo") == "2" && net.field("sortType") == "3" && net.field("cursor") == "next#2");
    net.answer(200, R"({"data":{"comments":[{"commentId":10}],"hasMore":true,"cursor":"next#2"}})");
    CHECK(latest.value.toObject()["hasMore"] == false);
    info.request("commentReplies", {track, "private", rows.first().toObject()["id"], "-1", 20}, floor.done());
    CHECK(net.field("threadId") == "R_SO_4_77" && net.field("parentCommentId") == "9007199254740993");
    net.answer(200,
               R"({"data":{"comments":[{"commentId":2,"content":"reply"}],"hasMore":true,"time":1234}})");
    CHECK(floor.value.toObject()["time"] == "1234" && floor.value.toObject()["hasMore"] == true);
    CHECK(net.sent.size() == 7 && net.replies.isEmpty());
    return true;
}

bool cancellation(const QString &provider) {
    Network net;
    Result wiki;
    Result lyrics;
    SongInfo info(provider, net.transport(), labels(provider));
    const auto track = song(provider);
    info.request("lyrics", {track, "netease"}, lyrics.done());
    info.cancelLyrics();
    net.answer(0);
    CHECK(lyrics.count == 1 && !lyrics.error.isEmpty() && net.sent.size() == 1);
    info.request("wiki", {track}, wiki.done());
    info.request("lyrics", {track, "netease"}, lyrics.done());
    info.cancelLyrics();
    CHECK(net.replies.size() == 1 && lyrics.count == 2);
    net.answer(
        200,
        R"({"result":{"songs":[{"id":88,"name":"Example + Song","artists":[{"name":"Example Band"}]}]}})");
    CHECK(net.replies.size() == 1 && net.field("songId") == "88");
    net.answer(200, R"({"data":{"blocks":[]}})");
    CHECK(wiki.count == 1 && wiki.error.isEmpty() && lyrics.count == 2);
    info.request("lyrics", {track, "netease"}, lyrics.done());
    CHECK(net.field("id") == "88");
    info.clear();
    net.answer(200, R"({"lrc":{"lyric":"[00:01]test"}})");
    CHECK(lyrics.count == 3 && !lyrics.error.isEmpty() && net.replies.isEmpty());
    return true;
}

bool limits(const QString &provider) {
    for (const int status : {405, 406, 429}) {
        Network net;
        Result first;
        Result second;
        SongInfo info(provider, net.transport(), labels(provider));
        auto track = song(provider);
        info.request("lyrics", {track, "netease"}, first.done());
        net.answer(200, QJsonDocument(QJsonObject{{"code", status}}).toJson());
        const auto cooldown = SongInfoTestAccess::cooldown(info);
        CHECK(first.count == 1 && !first.error.isEmpty() && cooldown > 59000 && cooldown <= 60000);
        info.clear();
        track["title"] = "Other";
        info.request("comments", {track, "", "hot", 0, ""}, second.done());
        CHECK(first.error == second.error && second.count == 1 && net.sent.size() == 1);
        if (provider == "apple") {
            CHECK(second.error == "网络来源请求频繁，请稍后重试");
        } else {
            CHECK(second.error == "网易云音乐请求受限，请稍后重试");
        }
        SongInfoTestAccess::expire(info);
        info.request("wiki", {track}, second.done());
        CHECK(net.sent.size() == 2);
        net.answer(status);
        CHECK(second.count == 2 && second.error == first.error);
    }
    return true;
}

bool retry(const QString &provider) {
    Network net;
    Result result;
    SongInfo info(provider, net.transport(), labels(provider));
    auto track = song(provider);
    track["title"] = "Rain";
    track["artist"] = "Group";
    const auto search = [&](int id) {
        auto rows = QByteArrayLiteral(
            R"({"result":{"songs":[{"id":77,"name":"Rain","artists":[{"name":"Group"}],"duration":180000}]}})");
        net.answer(200, rows.replace("77", QByteArray::number(id)));
    };
    info.request("lyrics", {track, "netease"}, result.done());
    net.answer(0);
    search(77);
    net.answer(200, R"({"uncollected":true})");
    CHECK(result.count == 1 && result.value.toObject().isEmpty());
    for (int id : {78, 78, 79, 80}) {
        if (id == 80) {
            info.clear();
        }
        info.request("lyrics", {track, "netease", id == 79}, result.done());
        if (result.count != 2) {
            CHECK(net.sent.last().url().path() == "/api/search/get/web");
            search(id);
        }
        CHECK(net.field("id") == QString::number(id));
        net.answer(200, R"({"lrc":{"lyric":"[00:00.11]test"}})");
        CHECK(result.error.isEmpty() &&
              result.value.toObject()["sourceTrackId"].toString() == QString::number(id));
    }
    CHECK(net.sent.size() == 10);
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    for (const auto &provider : {QStringLiteral("apple"), QStringLiteral("apple.web")}) {
        if (!sources(provider) || !manual(provider) || !creditLyrics(provider) ||
            !comments(provider, false) || !comments(provider, true) || !cancellation(provider) ||
            !limits(provider) || !retry(provider)) {
            return 1;
        }
        qInfo() << provider << "lyrics, wiki, comments, replies, cancellation, cooldown and retry passed";
    }
    return 0;
}
