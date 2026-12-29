#include "AppleMusic.h"
#include <QJsonDocument>
#include <QThread>
#include <memory>
#ifdef USE_MUSICKIT_MOCK
#include <QTimer>
#endif

extern "C" {
using Callback = void (*)(void *, const char *);
void rhineMusicRequest(const char *, void *, Callback);
void rhineMusicState(void *, Callback);
void rhineMusicQueue(const char *, const char *);
void rhineMusicControl(const char *, double);
bool rhineMusicAuthorized();
void rhineMusicReset();
void rhineMusicObserve(void (*)(), void (*)(), void (*)());
void rhineMusicStartImport(const char *, void (*)(const char *));
void rhineMusicCancelImport();
}

namespace AppleMusic {
QJsonObject descriptor() {
    auto descriptor = QJsonDocument::fromJson(R"json({
        "schemaVersion":2, "id":"apple",
        "display":{"name":"Apple Music","label":"Apple Music","detail":"Apple Music 曲库与资料库",
                   "sessionLabel":"Apple Music","default":true,"order":0},
        "media":{"coverHosts":["*.mzstatic.com"]},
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
                   "checking":"正在检查 Apple Music 订阅…","vip":"Apple Music 订阅可用","none":"完整播放 Apple Music 曲库需要订阅","unknown":"订阅状态暂不可用"},
        "login":{"methods":[{"id":"apple","type":"system","label":"授权 Apple Music"}]},
        "discover":{"tabs":[{"id":"playlists","label":"热门歌单"},{"id":"daily","label":"为你推荐"},
                            {"id":"charts","label":"歌曲榜"},{"id":"albums","label":"专辑榜"},
                            {"id":"recent","label":"最近播放"},{"id":"history","label":"本机历史"}]},
        "quality":{"default":"system","options":[{"id":"system","label":"跟随 Apple Music"}]}
    })json")
                                .object();
    Q_ASSERT(!descriptor.isEmpty());
#ifndef USE_MUSICKIT_LOCAL
    for (const auto &key : {"capabilities", "operations"}) {
        auto fields = descriptor[key].toObject();
        fields["categories"] = true;
        descriptor[key] = fields;
    }
#endif
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    auto operations = descriptor["operations"].toObject();
    for (const auto *operation : {"wiki", "comments", "commentReplies"}) {
        operations[operation] = true;
    }
    descriptor["operations"] = operations;
#endif
#if defined(Q_OS_IOS) && !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    auto capabilities = descriptor["capabilities"].toObject();
    auto management = capabilities["playlistManagement"].toObject();
    management["reorderPlaylistTracks"] = true;
    capabilities["playlistManagement"] = management;
    descriptor["capabilities"] = capabilities;
#elif defined(Q_OS_MACOS) && !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    auto capabilities = descriptor["capabilities"].toObject();
    auto management = capabilities["playlistManagement"].toObject();
    management["renamePlaylist"] = false;
    capabilities["playlistManagement"] = management;
    descriptor["capabilities"] = capabilities;
#endif
#if defined(USE_MUSICKIT_MOCK) || defined(USE_MUSICKIT_LOCAL)
    #ifdef USE_MUSICKIT_LOCAL
    auto capabilities = descriptor["capabilities"].toObject();
    capabilities.remove("mutations");
    capabilities.remove("playlistManagement");
    capabilities["resolveLink"] = false;
    descriptor["capabilities"] = capabilities;
    #endif
    auto display = descriptor["display"].toObject();
#ifdef USE_MUSICKIT_MOCK
    display["label"] = "Echo Mock";
#else
    display["label"] = "本机资料库";
#endif
    descriptor["display"] = display;
#endif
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

#ifdef USE_MUSICKIT_MOCK
// Exercise the actual JSON ABI and bundled audio on the iOS simulator.
static void smokeTest() {
    request("loginBegin", {}, [](QJsonObject login) {
        if (login["code"] != 200 || !authorized()) qFatal("Mock authorization failed");
        request("search", {"回声", "song", 0}, [](QJsonObject page) {
            const auto rows = page["value"].toObject()["items"].toArray();
            if (rows.size() != 1) qFatal("Mock catalog failed");
            request("playback", {rows.first(), 0, false, false}, [](QJsonObject result) {
                if (result["code"] != 200 || !state()["playing"].toBool()) qFatal("Mock audio failed");
                control("pause", 0);
                control("seek", 11950);
                if (state()["position"].toInt() != 11950) qFatal("Mock seek failed");
                setQueue({QJsonObject{{"id", "101"}}, QJsonObject{{"id", "102"}}}, "off");
                control("resume", 0);
                QTimer::singleShot(300, [] {
                    const auto report = state();
                    if (report["musicKitTrack"] != "102" || !report["playing"].toBool())
                        qFatal("Mock queue failed");
                    reset();
                    fprintf(stderr, "Echo MusicKit bridge smoke passed\n");
                    fflush(stderr);
                });
            });
        });
    });
}
#endif

static std::function<void()> listener;
static std::function<void()> subscriptionListener;
static std::function<void()> libraryListener;
void observe(
    std::function<void()> notify,
    std::function<void()> subscription,
    std::function<void()> library
) {
    subscriptionListener = std::move(subscription);
    libraryListener = std::move(library);
    listener = std::move(notify);
#ifdef USE_MUSICKIT_MOCK
    if (listener && qEnvironmentVariableIntValue("ECHO_MOCK_SMOKE")) QTimer::singleShot(1000, smokeTest);
#endif
    rhineMusicObserve(
        listener ? +[] { if (listener) listener(); } : nullptr,
        subscriptionListener ? +[] { if (subscriptionListener) subscriptionListener(); } : nullptr,
        libraryListener ? +[] { if (libraryListener) libraryListener(); } : nullptr
    );
}

QVariantMap state() {
    QVariantMap result;
    rhineMusicState(&result, [](void *context, const char *json) {
        *static_cast<QVariantMap *>(context) = QJsonDocument::fromJson(json).object().toVariantMap();
    });
    return result;
}

void setQueue(const QJsonArray &tracks, const QString &mode) {
    setEncodedQueue(QJsonDocument(tracks).toJson(QJsonDocument::Compact), mode);
}

void setEncodedQueue(const QByteArray &tracks, const QString &mode) {
    Q_ASSERT(QThread::isMainThread());
    rhineMusicQueue(tracks.constData(), mode.toUtf8().constData());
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

static std::function<void(QJsonObject)> importListener;

void startImport(const QJsonObject &options, std::function<void(QJsonObject)> onUpdate) {
    Q_ASSERT(QThread::isMainThread());
    importListener = std::move(onUpdate);
    const auto bytes = QJsonDocument(options).toJson(QJsonDocument::Compact);
    rhineMusicStartImport(bytes.constData(), +[](const char *json) {
        if (!importListener) {
            return;
        }
        importListener(QJsonDocument::fromJson(json).object());
    });
}

void cancelImport() {
    rhineMusicCancelImport();
}
}
