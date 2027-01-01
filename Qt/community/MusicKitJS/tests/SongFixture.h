#pragma once
#include "PlaybackService.h"
#include "WebSongInfo.h"
#include <QJsonDocument>
#include <QTimer>

// 只替换公开元数据的 HTTP 传输。控制器、服务 IPC、歌曲匹配与文档解析全部使用产品实现。
struct WebMusicTestAccess {
    static WebMusic &web(Host &host) {
        return *host.m_webMusic;
    }

    static inline QHash<QString, int> requests;
    static int count(const QString &path) {
        return requests.value(path);
    }
    static void install(PlaybackService &service) {
        install(service.m_host);
        service.m_player.history = {QJsonObject{{"provider", "local"}, {"kind", "song"}, {"id", "other"}}};
    }

    static void install(Host &host) {
        host.m_webSongInfo = std::make_unique<WebSongInfo>([](const auto &request, auto received) {
            const auto url = request.url();
            const auto path = url.path();
            ++requests[path];
            const auto query = QUrlQuery(url);
            const auto field = [&](const QString &key) {
                return query.queryItemValue(key, QUrl::FullyDecoded);
            };
            if (url.scheme() != "https" || request.hasRawHeader("Authorization") ||
                request.hasRawHeader("Music-User-Token") || request.hasRawHeader("Cookie") ||
                url.toString().contains("library-") || url.toString().contains("private") ||
                request.attribute(QNetworkRequest::RedirectPolicyAttribute) !=
                    QNetworkRequest::ManualRedirectPolicy) {
                qFatal("Unexpected public metadata request");
            }
            QByteArray body;
            if (path.startsWith("/am-lyrics/")) {
                body =
                    R"(<tt><body><p begin="0:01" end="0:03"><span begin="0:01" end="0:02">测试</span><span ttm:role="x-translation">译文</span></p></body></tt>)";
            } else if (url.host() == "lrclib.net" && path == "/api/search") {
                body =
                    R"([{"trackName":"Fixture 101","artistName":"Artist","duration":120,"plainLyrics":"无时间测试文本"}])";
            } else if (url.host() == "music.163.com" && path == "/api/search/get/web") {
                body =
                    R"({"result":{"songs":[{"id":88,"name":"Fixture 101","duration":120000,"artists":[{"name":"Artist"}]}]}})";
            } else if (path == "/api/song/lyric" && field("id") == "88") {
                body = R"({"lrc":{"lyric":"[00:01]原文"},"tlyric":{"lyric":"[00:01]译文"}})";
            } else if (path == "/api/song/play/about/block/page" && field("songId") == "88") {
                body =
                    R"({"data":{"blocks":[{"code":"SONG_PLAY_ABOUT_SONG_BASIC","creatives":[{"creativeType":"songTag","uiElement":{"mainTitle":{"title":"分类"},"textLinks":[{"text":"测试"}]}}]}]}})";
            } else if (path == "/api/v2/resource/comments" && field("threadId") == "R_SO_4_88") {
                if (field("sortType") == "3" && field("cursor") == "0") {
                    body = R"({"data":{"comments":[{"commentId":30,"content":"最新测试评论"}]}})";
                } else if (field("pageNo") == "2" && field("cursor") == "next") {
                    body =
                        R"({"data":{"comments":[{"commentId":20,"content":"第二页"}],"cursor":"next","hasMore":true}})";
                } else if (field("sortType") == "2" && field("cursor") == "normalHot#0") {
                    body =
                        R"({"data":{"comments":[{"commentId":10,"content":"热门测试评论","likedCount":2,"replyCount":1,"user":{"nickname":"测试","avatarUrl":"https://invalid.invalid/private","userId":42}}],"totalCount":2,"hasMore":true,"cursor":"next"}})";
                }
            } else if (path == "/api/resource/comment/floor/get" && field("parentCommentId") == "10" &&
                       field("threadId") == "R_SO_4_88" && field("time") == "-1") {
                body = R"({"data":{"comments":[{"commentId":11,"content":"回复测试"}],"time":99}})";
            }
            if (body.isEmpty()) {
                qFatal("Unrecognized metadata fixture operation");
            }
            QTimer::singleShot(0, [received, body] { received(200, body); });
        });
    }
};
