#pragma once
#include "Probe.h"
#include <QDateTime>
#include <QTest>
#include <QTemporaryDir>
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebResponseCache.h"
#else
#include "AppleResponseCache.h"
#endif

namespace AppleProbe {
// 直接注入旧版本的 SQLite 键和有效期，避免读写两侧同时改变仍让往返测试通过。
inline bool diskCompatibility() {
    QTemporaryDir directory;
    if (!directory.isValid()) {
        return false;
    }
    CacheManager manager(directory.filePath("cache.sqlite"));
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    WebResponseCache cache;
    const CacheKey key{
        "apple.web.lyrics", "apple.web", "fixture", "response-v1",
        QByteArray::fromHex("ffbf73a14d6b6c8507022a952aab77f3ea6bbfa3e2b964e9dceb0780da81dabe")};
#else
    AppleResponseCache cache;
    const CacheKey key{
        "lyrics", "apple", "mock", "response-v1",
        QByteArray::fromHex("00c37e0e4504c1b3966104270e567101bffe86763d4ec05f89b85a30ce7caff08c")};
#endif
    manager.registerNamespace(key.nameSpace, 65536);
    const auto generation = manager.generation(key.nameSpace);
    const QJsonArray args{QJsonObject{{"id", "9001"}, {"kind", "song"}}, "auto"};
    const QJsonObject good{{"source", "fixture"}};
    const QJsonArray payloads{good, QJsonValue::Null, "", QJsonObject{}, QJsonObject{{"incomplete", true}},
                              good};
    bool passed = true;
    for (qsizetype i = 0; i < payloads.size(); ++i) {
        const bool hit = RHINE_SQL_CACHE && i == 0;
        // 最后一项模拟墙钟回拨，剩余时间超过歌词最长有效期。
        const auto ttl = i + 1 == payloads.size() ? 86460000 : 60000;
        const QJsonObject body{
            {"code", 200}, {"value", payloads.at(i)}, {"expires", QDateTime::currentMSecsSinceEpoch() + ttl}};
        manager.store(key, generation, body, ttl);
        bool done = false;
        bool matched = false;
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        cache.trim();
        cache.request(
            &manager, "fixture", "lyrics", args, false, [](auto reply) { reply({}, "miss"); },
            [&](QJsonObject response, QString error) {
                matched = hit ? response["_metadataCacheHit"].toBool() &&
                                    response["body"].toObject()["value"] == good && error.isEmpty()
                              : error == "miss" && response.isEmpty();
                done = true;
            });
#else
        cache.trimMemory();
        const auto read = cache.lookup(&manager, 1, "lyrics", args, false);
        cache.resolve(&manager, read, false, [&](const auto &result) {
            matched = hit ? result.hit["value"] == good : result.hit.isEmpty();
            done = true;
        });
#endif
        if (!QTest::qWaitFor([&] { return done; }, 3000) || !matched) {
            qCritical() << "legacy key or malformed cached response" << i;
            passed = false;
        }
    }
    bool started = false;
    bool drained = false;
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    cache.request(
        &manager, "fixture", "lyrics", args, false, [&](auto) { started = true; }, [](auto, auto) {});
    cache.clearLyrics();
#else
    const auto pending = cache.lookup(&manager, 1, "lyrics", args, false);
    cache.resolve(&manager, pending, false, [&](auto) { started = true; });
    cache.clear();
#endif
    // 同一个数据库线程上的屏障。迟到的查询不能重新触发已取消的网络请求。
    manager.lookup(key, generation, [&](auto) { drained = true; });
    if (!QTest::qWaitFor([&] { return drained; }, 3000) || started) {
        qCritical() << "late disk lookup survived cache clear";
        passed = false;
    }
    return passed;
}

// 两个实际响应缓存执行同一组操作。独立数据库只包含合成数据，退出后核对落盘白名单和过期时间。
inline bool cacheChecks() {
    QTemporaryDir temporary;
    const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT", temporary.path());
    if (root.isEmpty()) {
        return false;
    }
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    WebResponseCache cache;
    const QString edition = "web";
    const QString prefix = "apple.web.";
#else
    AppleResponseCache cache;
    const QString edition = "native";
    const QString prefix;
#endif
    CacheManager db(root + "/" + edition + ".sqlite");
    db.registerNamespace(prefix + "lyrics", 65536);
    db.registerNamespace(prefix + "metadata", 65536);
    const QJsonObject song{{"id", "9001"}, {"kind", "song"}};
    const QJsonObject album{{"id", "9002"}, {"kind", "album"}};
    const QJsonObject list{{"id", "library-p.a"}, {"kind", "playlist"}, {"lastModifiedDate", "v1"}};
    const QJsonObject plain{{"id", "pl.b"}, {"kind", "playlist"}};
    const QJsonObject page{{"items", QJsonArray{list}}};
    const auto request = [&](const QString &op, const QJsonArray &args, const QString &label,
                             bool expectedHit, bool force = false) {
        const QJsonObject body{{"code", 200},
                               {"value", op == "userPlaylists" ? page : QJsonObject{{"label", label}}}};
        bool finished = false;
        bool ok = false;
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        cache.request(
            &db, "fixture", op, args, force, [body](auto reply) { reply({{"body", body}}, {}); },
            [&](QJsonObject response, QString error) {
                ok = error.isEmpty() && response["_metadataCacheHit"].toBool() == expectedHit &&
                     response["body"] == body;
                finished = true;
            });
#else
        const auto ticket = cache.lookup(&db, 1, op, args, force);
        cache.resolve(&db, ticket, force, [&](const auto &read) {
            ok = expectedHit ? read.hit == body : read.hit.isEmpty();
            if (read.hit.isEmpty()) {
                cache.finish(&db, read, body);
            }
            finished = true;
        });
#endif
        if ((!finished && !QTest::qWaitFor([&] { return finished; }, 5000)) || !ok) {
            qCritical() << edition << "unexpected cache response" << op << label << expectedHit;
            return false;
        }
        return true;
    };
    // 首次确认前均不得命中。确认后原生可复用先前的内存响应，Web 要重新取一次。
    if (!request("detail", {list}, "unconfirmed", false) ||
        !request("detail", {list}, "unconfirmed", false) ||
        !request("userPlaylists", {"fixture", 0}, "listing", false) ||
        !request("detail", {list}, "unconfirmed", edition == "native") ||
        !request("detail", {list}, "versioned", false, true) || !request("detail", {plain}, "plain", false) ||
        !request("detail", {album}, "album", false) || !request("lyrics", {song, "auto"}, "auto", false) ||
        !request("lyrics", {song, "netease"}, "manual", false) ||
        !request("search", {"needle"}, "private", false) || !request("search", {"needle"}, "private", true) ||
        !request("detail", {song}, "old", false) || !request("detail", {song}, "fresh", false, true) ||
        !request("detail", {song}, "fresh", true)) {
        return false;
    }
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    cache.trim();
#else
    cache.trimMemory();
#endif
    // 没有 SQLite 时，内存命中、强制读和清理仍须生效，淘汰后则应重新请求。
    if (!request("detail", {song}, "fresh", RHINE_SQL_CACHE) ||
        !request("lyrics", {song, "auto"}, "auto", RHINE_SQL_CACHE) ||
        !request("search", {"needle"}, "private", false)) {
        return false;
    }
    // 沿用 P0 的预热和采样顺序。额外的故障注入使用独立数据库，在计时后执行。
    return measure(edition + ".cache", 100, [&] { return request("detail", {song}, "fresh", true); }) &&
           diskCompatibility();
}
}
