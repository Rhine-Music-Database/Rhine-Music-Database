#include "AppleSource.h"
#include <QJsonArray>

namespace AppleMusic {
namespace {
QJsonObject sourceCapabilities(SourceMode mode, QJsonObject &operations) {
    const bool web = mode == SourceMode::Web;
    const bool local = mode == SourceMode::Local;
    const bool mock = mode == SourceMode::Mock;
    QJsonObject capabilities;
    for (const auto *name : {"account", "search", "suggest", "resolveLink", "detail", "userPlaylists",
                             "likedSongs", "likedAlbums", "playback", "discover", "lyrics"}) {
        capabilities[name] = true;
    }
    if (!local) {
        capabilities["categories"] = true;
    }
    if (!web) {
        capabilities["vip"] = true;
    }
    operations = capabilities;
    for (const auto *name :
         {"loginBegin", "songs", "trackPage", "artistAlbums", "likedState", "subscriptionStatus", "mutate"}) {
        operations[name] = true;
    }
    if (!mock && !local) {
        for (const auto *name : {"wiki", "comments", "commentReplies", "importTracks"}) {
            operations[name] = true;
        }
    }
    if (web) {
        capabilities["rehearsalAnalysis"] = false;
    } else {
        operations["translateLyrics"] = true;
    }
    capabilities["login"] = true;
    for (const auto *name : {"preview", "officialPlayback", "mv"}) {
        capabilities[name] = false;
    }
    if (local) {
        capabilities["resolveLink"] = false;
    } else {
        capabilities["mutations"] = QJsonObject{{"likeSong", true},
                                                {"subscribeAlbum", true},
                                                {"subscribePlaylist", true},
                                                {"subscribeArtist", true},
                                                {"updatePlaylistTracks", true}};
        QJsonObject management{{"createPlaylist", true}, {"updatePlaylistTracks", true}};
        if (!web) {
            management["deletePlaylist"] = false;
            management["renamePlaylist"] = mode != SourceMode::Mac;
            if (mode == SourceMode::IOS) {
                management["reorderPlaylistTracks"] = true;
            }
        }
        capabilities["playlistManagement"] = management;
    }
    return capabilities;
}
}

QJsonObject sourceDescriptor(SourceMode mode, const QString &id, const QJsonObject &strings) {
    const bool web = mode == SourceMode::Web;
    const bool local = mode == SourceMode::Local;
    const bool mock = mode == SourceMode::Mock;
    QJsonObject display{{"name", "Apple Music"},
                        {"label", "Apple Music"},
                        {"detail", "Apple Music 曲库与资料库"},
                        {"sessionLabel", "Apple Music"},
                        {"order", web ? 10 : 0}};
    if (!web) {
        display["default"] = true;
        if (mock || local) {
            display["label"] = mock ? "Echo Mock" : "本机资料库";
        }
    }
    const QJsonObject library{
        {"columns", QJsonArray{"搜索结果", "资料库歌曲", "我的歌单", "收藏歌单", "资料库专辑"}},
        {"sourceOrder", QJsonArray{1, 2, 3, 4, 0}},
        {"lanes", 5},
        {"likedModel", "likedSongs"},
        {"playlistEditableRule", web ? "none" : "owned"},
        {"playlistNameMaxLength", 100}};
    const QJsonObject method{
        {"id", web ? "web" : "apple"}, {"type", web ? "web" : "system"}, {"label", "授权 Apple Music"}};
    const QJsonObject quality{
        {"default", "system"},
        {"options", QJsonArray{QJsonObject{{"id", "system"}, {"label", "跟随 Apple Music"}}}}};
    const QJsonArray tabs{QJsonObject{{"id", "playlists"}, {"label", "热门歌单"}},
                          QJsonObject{{"id", "daily"}, {"label", "为你推荐"}},
                          QJsonObject{{"id", "charts"}, {"label", "歌曲榜"}},
                          QJsonObject{{"id", "albums"}, {"label", "专辑榜"}},
                          QJsonObject{{"id", "recent"}, {"label", "最近播放"}},
                          QJsonObject{{"id", "history"}, {"label", "本机历史"}}};
    QJsonObject operations;
    const auto capabilities = sourceCapabilities(mode, operations);
    return {{"schemaVersion", 2},
            {"id", id},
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
}
