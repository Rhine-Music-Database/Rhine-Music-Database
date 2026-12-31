#include "WebMusic.h"

// 沿用桌面 Apple Music 的交互契约，按 Web API 的能力开放操作。没有插件清单或媒体下载地址。
QJsonObject WebMusic::descriptor() {
    const QJsonObject display{{"name", "Apple Music"},
                              {"label", "Apple Music"},
                              {"detail", "Apple Music 曲库与资料库"},
                              {"sessionLabel", "Apple Music"},
                              {"order", 10}};
    const QJsonObject library{
        {"columns", QJsonArray{"搜索结果", "资料库歌曲", "我的歌单", "收藏歌单", "资料库专辑"}},
        {"sourceOrder", QJsonArray{1, 2, 3, 4, 0}},
        {"lanes", 5},
        {"likedModel", "likedSongs"},
        {"playlistEditableRule", "none"},
        {"playlistNameMaxLength", 100}};
    const QJsonObject method{{"id", "web"}, {"type", "web"}, {"label", "授权 Apple Music"}};
    const QJsonObject quality{
        {"default", "system"},
        {"options", QJsonArray{QJsonObject{{"id", "system"}, {"label", "跟随 Apple Music"}}}}};
    const QJsonObject strings{{"loginHint", "请在 Apple 官方窗口中完成登录"},
                              {"accountNote", "通过 Apple 官方页面授权，播放需要有效订阅"},
                              {"unknown", "已连接 · 播放和音质由 Apple Music 控制"}};
    const QJsonArray tabs{QJsonObject{{"id", "playlists"}, {"label", "热门歌单"}},
                          QJsonObject{{"id", "daily"}, {"label", "为你推荐"}},
                          QJsonObject{{"id", "charts"}, {"label", "歌曲榜"}},
                          QJsonObject{{"id", "albums"}, {"label", "专辑榜"}},
                          QJsonObject{{"id", "recent"}, {"label", "最近播放"}},
                          QJsonObject{{"id", "history"}, {"label", "本机历史"}}};
    QJsonObject capabilities;
    for (const auto *name : {"account", "search", "suggest", "resolveLink", "detail", "userPlaylists",
                             "likedSongs", "likedAlbums", "playback", "discover", "categories", "lyrics"}) {
        capabilities[name] = true;
    }
    auto operations = capabilities;
    for (const auto *name : {"loginBegin", "songs", "trackPage", "artistAlbums", "likedState",
                             "subscriptionStatus", "mutate", "wiki", "comments", "commentReplies"}) {
        operations[name] = true;
    }
    capabilities["login"] = true;
    for (const auto *name : {"preview", "officialPlayback", "mv", "rehearsalAnalysis"}) {
        capabilities[name] = false;
    }
    capabilities["mutations"] = QJsonObject{{"likeSong", true},
                                            {"subscribeAlbum", true},
                                            {"subscribePlaylist", true},
                                            {"subscribeArtist", true},
                                            {"updatePlaylistTracks", true}};
    capabilities["playlistManagement"] =
        QJsonObject{{"createPlaylist", true}, {"updatePlaylistTracks", true}};
    return {{"schemaVersion", 2},
            {"id", Id},
            {"display", display},
            {"library", library},
            {"operations", operations},
            {"login", QJsonObject{{"methods", QJsonArray{method}}}},
            {"quality", quality},
            {"strings", strings},
            {"discover", QJsonObject{{"tabs", tabs}}},
            {"capabilities", capabilities},
            {"media", QJsonObject{{"coverHosts", QJsonArray{"*.mzstatic.com"}}}}};
}
