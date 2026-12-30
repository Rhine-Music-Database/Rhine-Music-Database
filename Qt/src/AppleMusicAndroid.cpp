#include "../appstore/MusicKit/AppleMusic.h"

#include <QCoreApplication>
#include <QJniObject>
#include <QJsonDocument>
#include <QMetaObject>
#include <QThread>
#include <QtCore/private/qandroidextras_p.h>
#include <QtGlobal>
#include <jni.h>
#include <memory>
#include <utility>

#ifndef Q_OS_ANDROID
#error "AppleMusicAndroid.cpp must only be compiled for Android"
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

namespace PlatformFeatures {
int musicAuthorization() {
    // 0 = 尚未决定；阶段 A 的桥接桩不会发起授权流程。
    return 0;
}
} // namespace PlatformFeatures

namespace {
constexpr auto kBridgeClass = "rhine/music/database/AppleMusicBridge";

// Kotlin -> C++ 回调注册表。Android 的 MusicKit SDK 回调可能在任意线程触发，
// 这里只保存函数指针，真正转发到 Qt 主线程由桥接层负责。
struct Callbacks {
    void (*request)(void *, const char *) = nullptr;
    void *requestContext = nullptr;
    void (*importUpdate)(const char *) = nullptr;
    void (*changed)() = nullptr;
    void (*subscriptionChanged)() = nullptr;
    void (*libraryChanged)() = nullptr;
};

Callbacks &callbacks() {
    static Callbacks value;
    return value;
}

std::function<void()> &changedListener() {
    static std::function<void()> value;
    return value;
}
std::function<void()> &subscriptionListener() {
    static std::function<void()> value;
    return value;
}
std::function<void()> &libraryListener() {
    static std::function<void()> value;
    return value;
}
std::function<void(QJsonObject)> &importListener() {
    static std::function<void(QJsonObject)> value;
    return value;
}

QJniObject androidContext() {
    return QJniObject(QNativeInterface::QAndroidApplication::context());
}

QString callString(const char *method, const char *signature, const QJniObject &argument) {
    const QJniObject result = QJniObject::callStaticObjectMethod(
        kBridgeClass, method, signature, androidContext().object<jobject>(), argument.object<jobject>());
    return result.isValid() ? result.toString() : QStringLiteral("{}");
}
} // namespace

namespace AppleMusic {
QJsonObject descriptor() {
    return QJsonDocument::fromJson(R"json({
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
}

void request(const QString &operation, const QJsonArray &arguments,
             std::function<void(QJsonObject)> reply) {
    const QJsonObject message{{"operation", operation}, {"args", arguments}};
    const QByteArray bytes = QJsonDocument(message).toJson(QJsonDocument::Compact);
    using Completion = std::function<void(QJsonObject)>;
    rhineMusicRequest(bytes.constData(), new Completion(std::move(reply)),
                      [](void *context, const char *json) {
                          std::unique_ptr<Completion> done(static_cast<Completion *>(context));
                          (*done)(QJsonDocument::fromJson(json).object());
                      });
}

void observe(std::function<void()> notify, std::function<void()> subscription,
             std::function<void()> library) {
    changedListener() = std::move(notify);
    subscriptionListener() = std::move(subscription);
    libraryListener() = std::move(library);
    rhineMusicObserve(
        changedListener() ? +[] { if (changedListener()) changedListener(); } : nullptr,
        subscriptionListener() ? +[] { if (subscriptionListener()) subscriptionListener(); } : nullptr,
        libraryListener() ? +[] { if (libraryListener()) libraryListener(); } : nullptr);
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

void startImport(const QJsonObject &options, std::function<void(QJsonObject)> onUpdate) {
    importListener() = std::move(onUpdate);
    const QByteArray bytes = QJsonDocument(options).toJson(QJsonDocument::Compact);
    rhineMusicStartImport(bytes.constData(), +[](const char *json) {
        if (importListener()) {
            importListener()(QJsonDocument::fromJson(json).object());
        }
    });
}

void cancelImport() {
    rhineMusicCancelImport();
}
} // namespace AppleMusic

extern "C" {

void rhineMusicRequest(const char *json, void *context, void (*reply)(void *, const char *)) {
    callbacks().request = reply;
    callbacks().requestContext = context;
    const auto argument = QJniObject::fromString(QString::fromUtf8(json ? json : "{}"));
    const QJniObject ignored = QJniObject::callStaticObjectMethod(
        kBridgeClass, "request", "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",
        androidContext().object<jobject>(), argument.object<jstring>());
    // 阶段 A 的桥接是同步的：Kotlin 返回 JSON 后直接回调，和 Swift 的同步回调语义一致。
    // 接入真实 MediaPlayback 后，request 改为异步回调由 JNI 入口触发。
    const QByteArray bytes = ignored.isValid() ? ignored.toString().toUtf8() : QByteArrayLiteral("{}");
    if (callbacks().request) {
        callbacks().request(callbacks().requestContext, bytes.constData());
    }
}

void rhineMusicState(void *context, void (*reply)(void *, const char *)) {
    const QJniObject result = QJniObject::callStaticObjectMethod(
        kBridgeClass, "state", "(Landroid/content/Context;)Ljava/lang/String;",
        androidContext().object<jobject>());
    const QByteArray bytes = result.isValid() ? result.toString().toUtf8() : QByteArrayLiteral("{}");
    if (reply) {
        reply(context, bytes.constData());
    }
}

void rhineMusicQueue(const char *tracks, const char *mode) {
    const auto tracksValue = QJniObject::fromString(QString::fromUtf8(tracks ? tracks : "[]"));
    const auto modeValue = QJniObject::fromString(QString::fromUtf8(mode ? mode : "off"));
    QJniObject::callStaticMethod<void>(
        kBridgeClass, "setQueue", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)V",
        androidContext().object<jobject>(), tracksValue.object<jstring>(), modeValue.object<jstring>());
}

void rhineMusicControl(const char *action, double value) {
    const auto actionValue = QJniObject::fromString(QString::fromUtf8(action ? action : ""));
    QJniObject::callStaticMethod<void>(
        kBridgeClass, "control", "(Landroid/content/Context;Ljava/lang/String;D)V",
        androidContext().object<jobject>(), actionValue.object<jstring>(), jdouble(value));
}

bool rhineMusicAuthorized() {
    return QJniObject::callStaticMethod<jboolean>(
        kBridgeClass, "authorized", "(Landroid/content/Context;)Z", androidContext().object<jobject>());
}

void rhineMusicReset() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "reset", "(Landroid/content/Context;)V",
                                       androidContext().object<jobject>());
}

void rhineMusicObserve(void (*changed)(), void (*subscription)(), void (*library)()) {
    callbacks().changed = changed;
    callbacks().subscriptionChanged = subscription;
    callbacks().libraryChanged = library;
    QJniObject::callStaticMethod<void>(kBridgeClass, "observe", "(Landroid/content/Context;)V",
                                       androidContext().object<jobject>());
}

void rhineMusicStartImport(const char *options, void (*update)(const char *)) {
    callbacks().importUpdate = update;
    const auto value = QJniObject::fromString(QString::fromUtf8(options ? options : "{}"));
    QJniObject::callStaticMethod<void>(
        kBridgeClass, "startImport", "(Landroid/content/Context;Ljava/lang/String;)V",
        androidContext().object<jobject>(), value.object<jstring>());
}

void rhineMusicCancelImport() {
    QJniObject::callStaticMethod<void>(kBridgeClass, "cancelImport", "(Landroid/content/Context;)V",
                                       androidContext().object<jobject>());
}

// Kotlin -> C++ 的通知入口。JNI 符号名与 AppleMusicBridge.kt 的 native 声明一一对应。
JNIEXPORT void JNICALL Java_rhine_music_database_AppleMusicBridge_nativeNotify(JNIEnv *, jclass) {
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [] {
            if (callbacks().changed) {
                callbacks().changed();
            }
        },
        Qt::QueuedConnection);
}

JNIEXPORT void JNICALL Java_rhine_music_database_AppleMusicBridge_nativeSubscriptionChanged(JNIEnv *,
                                                                                           jclass) {
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [] {
            if (callbacks().subscriptionChanged) {
                callbacks().subscriptionChanged();
            }
        },
        Qt::QueuedConnection);
}

JNIEXPORT void JNICALL Java_rhine_music_database_AppleMusicBridge_nativeLibraryChanged(JNIEnv *, jclass) {
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [] {
            if (callbacks().libraryChanged) {
                callbacks().libraryChanged();
            }
        },
        Qt::QueuedConnection);
}

JNIEXPORT void JNICALL Java_rhine_music_database_AppleMusicBridge_nativeImportUpdate(JNIEnv *env, jclass,
                                                                                      jstring json) {
    const QByteArray bytes = QJniObject(json).toString().toUtf8();
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [bytes] {
            if (callbacks().importUpdate) {
                callbacks().importUpdate(bytes.constData());
            }
        },
        Qt::QueuedConnection);
}

} // extern "C"
