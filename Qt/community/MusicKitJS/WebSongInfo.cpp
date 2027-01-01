#include "WebSongInfo.h"
#include "WebSongLabels.h"
#include "WebMusic.h"

WebSongInfo::WebSongInfo(Fetch fetch) : SongInfo(WebMusic::Id, std::move(fetch), webSongLabels()) {
}

WebSongInfo::~WebSongInfo() {
    clear();
}

// SDK 目录和第三方歌曲信息使用同一个社区版缓存入口，但只有后者进入网易云队列。
void WebSongInfo::dispatch(WebMusic &music, CacheManager *manager, const QString &operation,
                           const QJsonObject &values, WebResponseCache::Reply reply) {
    const auto args = values["args"].toArray();
    const bool force = values["_bypassCache"].toBool() || (operation == "lyrics" && args.at(2).toBool());
    if (operation == "lyrics" && (force || !responses.pendingLyrics(music.verifiedProfile(), args))) {
        responses.cancelLyrics();
        cancelLyrics();
    }
    auto start = [this, web = QPointer(&music), manager, operation, args,
                  force](WebResponseCache::Reply deliver) {
        if (supports(operation)) {
            auto params = args;
            if (force && operation == "lyrics") {
                params = {args.at(0), args.at(1), true};
            }
            request(
                operation, params,
                [deliver](QJsonValue value, QString error) {
                    if (!error.isEmpty()) {
                        deliver(
                            {{"failureLayer", "upstream"}, {"failureReason", "upstream.invalid-response"}},
                            error);
                        return;
                    }
                    deliver({{"body", QJsonObject{{"code", 200}, {"value", value}}}}, {});
                },
                force);
            return;
        }
        if (!web) {
            deliver({}, QStringLiteral("请求已取消"));
            return;
        }
        web->request(
            operation, args,
            [owner = QPointer(this), manager, operation, deliver](QJsonObject result, QString error) {
                if (operation == "mutate" && owner) {
                    owner->responses.invalidateCatalog(manager);
                }
                deliver(result, error);
            });
    };
    responses.request(manager, music.verifiedProfile(), operation, args, force, std::move(start),
                      std::move(reply));
}

void WebSongInfo::forgetAccount(CacheManager *manager) {
    clear();
    responses.clearCatalog();
    if (manager) {
        manager->clear(WebResponseCache::Lyrics, [](QJsonObject) {});
        manager->clear(WebResponseCache::Metadata, [](QJsonObject) {});
    }
}

void WebSongInfo::clear() {
    responses.clearLyrics();
    SongInfo::clear();
}
