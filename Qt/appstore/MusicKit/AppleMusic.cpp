#include "AppleMusic.h"
#include <QJsonDocument>
#include <QThread>
#include <memory>

extern "C" {
using Callback = void (*)(void *, const char *);
void rhineMusicRequest(const char *, void *, Callback);
void rhineMusicState(void *, Callback);
void rhineMusicUpcoming(const char *);
void rhineMusicControl(const char *, double);
bool rhineMusicAuthorized();
void rhineMusicReset();
}

namespace AppleMusic {
QJsonObject descriptor() {
    const auto descriptor = QJsonDocument::fromJson(R"json({
        "schemaVersion":2, "id":"apple",
        "display":{"name":"Apple Music","label":"Apple Music","detail":"Apple Music 曲库与资料库",
                   "sessionLabel":"Apple Music","default":true,"order":0},
        "capabilities":{
            "search":true,"suggest":true,"resolveLink":true,"detail":true,"playback":true,
            "account":true,"login":true,"vip":true,"discover":true,"userPlaylists":true,
            "likedSongs":true,"likedAlbums":true,"lyrics":true,"preview":false,
            "alternativeSource":false,"mv":false,"officialPlayback":false,
            "mutations":{"likeSong":true,"subscribeAlbum":true,"subscribePlaylist":true,
                         "subscribeArtist":true,"updatePlaylistTracks":true},
            "playlistManagement":{"createPlaylist":true,"renamePlaylist":true,
                                  "updatePlaylistTracks":true,"deletePlaylist":false}
        },
        "operations":{"lyrics":true,"translateLyrics":true,"search":true,"suggest":true,"resolveLink":true,"detail":true,"songs":true,
                      "artistAlbums":true,"trackPage":true,"playback":true,"account":true,"vip":true,
                      "loginBegin":true,"discover":true,"userPlaylists":true,"likedSongs":true,
                      "likedAlbums":true,"likedState":true,"subscriptionStatus":true,"mutate":true},
        "library":{"columns":["搜索结果","资料库歌曲","我的歌单","收藏歌单","资料库专辑"],
                   "sourceOrder":[1,2,3,4,0],"lanes":5,"likedModel":"likedSongs",
                   "playlistEditableRule":"owned","playlistNameMaxLength":100},
        "strings":{"accountNote":"使用系统媒体账号授权，无需输入账号或密码。",
                   "vip":"Apple Music 订阅可用","none":"当前订阅无法播放完整曲库","unknown":"订阅状态暂不可用"},
        "login":{"methods":[{"id":"apple","type":"system","label":"授权 Apple Music"}]},
        "discover":{"tabs":[{"id":"playlists","label":"热门歌单"},{"id":"daily","label":"为你推荐"},
                            {"id":"charts","label":"歌曲榜"},{"id":"albums","label":"专辑榜"},
                            {"id":"recent","label":"最近播放"},{"id":"history","label":"本机历史"}]},
        "quality":{"default":"system","options":[{"id":"system","label":"系统管理"}]}
    })json")
                                .object();
    Q_ASSERT(!descriptor.isEmpty());
    return descriptor;
}

void request(const QString &operation, const QJsonArray &arguments, std::function<void(QJsonObject)> reply) {
    Q_ASSERT(QThread::isMainThread());
    using Completion = std::function<void(QJsonObject)>;
    const QJsonObject message{{"operation", operation}, {"args", arguments}};
    const auto bytes = QJsonDocument(message).toJson(QJsonDocument::Compact);
    rhineMusicRequest(bytes.constData(), new Completion(std::move(reply)),
                      [](void *context, const char *json) {
                          std::unique_ptr<Completion> done(static_cast<Completion *>(context));
                          (*done)(QJsonDocument::fromJson(json).object());
                      });
}

QVariantMap state() {
    QVariantMap result;
    rhineMusicState(&result, [](void *context, const char *json) {
        *static_cast<QVariantMap *>(context) = QJsonDocument::fromJson(json).object().toVariantMap();
    });
    return result;
}

void setUpcoming(const QString &id) {
    rhineMusicUpcoming(id.toUtf8().constData());
}

void control(const QString &action, double value) {
    rhineMusicControl(action.toUtf8().constData(), value);
}

bool authorized() {
    return rhineMusicAuthorized();
}

void reset() {
    rhineMusicReset();
}
}
