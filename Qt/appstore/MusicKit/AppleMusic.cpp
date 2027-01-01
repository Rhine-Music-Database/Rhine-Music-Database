#include "AppleMusic.h"
#include "AppleSource.h"
#include "Catalog.h"
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
#include "NativeSongRequests.h"
#include "Mutation.h"
#endif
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
void rhineMusicObserve(void (*)(), void (*)());
}

namespace AppleMusic {
QJsonObject descriptor() {
#if defined(USE_MUSICKIT_MOCK)
    constexpr auto mode = SourceMode::Mock;
#elif defined(USE_MUSICKIT_LOCAL)
    constexpr auto mode = SourceMode::Local;
#elif defined(Q_OS_IOS)
    constexpr auto mode = SourceMode::IOS;
#else
    constexpr auto mode = SourceMode::Mac;
#endif
    const QJsonObject strings{{"accountNote", "使用系统媒体账号授权，无需输入账号或密码。"},
                              {"checking", "正在检查 Apple Music 订阅…"},
                              {"vip", "Apple Music 订阅可用"},
                              {"none", "完整播放 Apple Music 曲库需要订阅"},
                              {"unknown", "订阅状态暂不可用"}};
    return sourceDescriptor(mode, "apple", strings);
}

#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
// 与本进程中的系统播放器同时释放。公开资料请求不走 MusicDataRequest，也不传递用户令牌。
static std::unique_ptr<NativeSongRequests> songRequests;
static std::unique_ptr<QObject> writeSession;

static void requestSong(const QString &operation, const QJsonArray &arguments,
                        std::function<void(QJsonObject)> reply) {
    if (!authorized()) {
        reply({{"code", 400}, {"authExpired", true}, {"message", "请先连接 Apple Music"}});
        return;
    }
    if (!songRequests) {
        songRequests = std::make_unique<NativeSongRequests>();
    }
    if (operation == "lyrics") {
        rhineMusicControl("cancelTranslation", 0);
    }
    songRequests->request(operation, arguments, [reply = std::move(reply)](QJsonValue value, QString error) {
        const bool expired = !authorized();
        if (expired || !error.isEmpty()) {
            reply({{"code", 400},
                   {"authExpired", expired},
                   {"message", expired ? QStringLiteral("请先连接 Apple Music") : error}});
        } else {
            reply({{"code", 200}, {"value", value}});
        }
    });
}
#endif

static void perform(const QString &operation, const QJsonArray &arguments,
                    std::function<void(QJsonObject)> reply) {
    Q_ASSERT(QThread::isMainThread());
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    if (SongInfo::supports(operation)) {
        requestSong(operation, arguments, std::move(reply));
        return;
    }
    if (operation == "translateLyrics" && songRequests) {
        songRequests->cancelLyrics();
    }
#endif
    static const Catalog catalog("apple");
    const auto invalid = [] {
        return QJsonObject{{"code", 400},
                           {"message", "Apple Music 返回的数据不完整，或该资源在当前地区不可用。"}};
    };
    if (operation == "resolveLink") {
        const auto link = catalog.resolveLink(arguments.at(0).toString());
        reply(link.isEmpty() ? invalid() : QJsonObject{{"code", 200}, {"value", link}});
        return;
    }
    using Completion = std::function<void(QJsonObject)>;
    Completion complete = [operation, arguments, invalid, reply = std::move(reply)](QJsonObject body) {
        if (body.value("code") == 200) {
            const auto value = catalog.present(operation, arguments, body.value("value"));
            if (value.isUndefined()) {
                reply(invalid());
                return;
            }
            body["value"] = value;
        }
        reply(body);
    };
    const QJsonObject message{{"operation", operation}, {"args", arguments}};
    const auto bytes = QJsonDocument(message).toJson(QJsonDocument::Compact);
    rhineMusicRequest(bytes.constData(), new Completion(std::move(complete)),
                      [](void *context, const char *json) {
                          std::unique_ptr<Completion> done(static_cast<Completion *>(context));
                          (*done)(QJsonDocument::fromJson(json).object());
                      });
}

void request(const QString &operation, const QJsonArray &arguments, std::function<void(QJsonObject)> reply) {
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    if (operation == "mutate") {
#ifdef Q_OS_IOS
        constexpr auto source = SourceMode::IOS;
#else
        constexpr auto source = SourceMode::Mac;
#endif
        if (!writeSession) {
            writeSession = std::make_unique<QObject>();
        }
        Mutation::run(writeSession.get(), source, arguments, perform, std::move(reply));
        return;
    }
#endif
    perform(operation, arguments, std::move(reply));
}

#ifdef USE_MUSICKIT_MOCK
// 使用模拟器中真实的 JSON 接口与随包测试音频。
static void smokeTest() {
    request("loginBegin", {}, [](QJsonObject login) {
        if (login["code"] != 200 || !authorized()) {
            qFatal("Mock authorization failed");
        }
        request("search", {"回声", "song", 0}, [](QJsonObject page) {
            const auto rows = page["value"].toObject()["items"].toArray();
            if (rows.size() != 1) {
                qFatal("Mock catalog failed");
            }
            request("playback", {rows.first(), 0, false, false}, [](QJsonObject result) {
                if (result["code"] != 200 || !state()["playing"].toBool()) {
                    qFatal("Mock audio failed");
                }
                control("pause", 0);
                control("seek", 11950);
                if (state()["position"].toInt() != 11950) {
                    qFatal("Mock seek failed");
                }
                setQueue({QJsonObject{{"id", "101"}}, QJsonObject{{"id", "102"}}}, "off");
                control("resume", 0);
                QTimer::singleShot(300, [] {
                    const auto report = state();
                    if (report["musicKitTrack"] != "102" || !report["playing"].toBool()) {
                        qFatal("Mock queue failed");
                    }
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
void observe(std::function<void()> notify, std::function<void()> subscription) {
    subscriptionListener = std::move(subscription);
    listener = std::move(notify);
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    if (!listener) {
        songRequests.reset();
        writeSession.reset();
    }
#endif
#ifdef USE_MUSICKIT_MOCK
    if (listener && qEnvironmentVariableIntValue("ECHO_MOCK_SMOKE")) {
        QTimer::singleShot(1000, smokeTest);
    }
#endif
    rhineMusicObserve(listener ? +[] {
        if (listener) {
            listener();
        }
    } : nullptr, subscriptionListener ? +[] {
        if (subscriptionListener) {
            subscriptionListener();
        }
    } : nullptr);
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
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    if (songRequests && action == "stop") {
        songRequests->cancelLyrics();
    }
    if (action == "clearLyricMatches") {
        if (songRequests) {
            songRequests->clear();
        }
        return;
    }
#endif
    rhineMusicControl(action.toUtf8().constData(), value);
}

bool authorized() {
    return rhineMusicAuthorized();
}

void reset() {
#if !defined(USE_MUSICKIT_MOCK) && !defined(USE_MUSICKIT_LOCAL)
    writeSession.reset();
    if (songRequests) {
        songRequests->clear();
    }
#endif
    rhineMusicReset();
}
}
