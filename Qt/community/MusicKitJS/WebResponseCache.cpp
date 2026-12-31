#include "WebResponseCache.h"
#include "WebMusic.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <algorithm>
#include <utility>

namespace {
int lifetime(const QString &op, const QJsonObject &item) {
    if (op == "lyrics") {
        return 86400000;
    }
    if (op == "wiki" || op == "artistAlbums" || op == "trackPage" || op == "songs") {
        return 300000;
    }
    if (op == "detail") {
        return item["kind"] == "playlist" && item["lastModifiedDate"].toString().isEmpty() ? 30000 : 300000;
    }
    if (op == "search" || op == "userPlaylists" || op == "likedAlbums" || op == "likedSongs" ||
        op == "comments" || op == "commentReplies") {
        return 30000;
    }
    return 0;
}

QByteArray identity(const QString &op, QJsonArray args) {
    const auto row = args.at(0).toObject();
    if (op == "lyrics" || op == "wiki" || op == "comments" || op == "commentReplies") {
        QJsonArray song{row["provider"], row["kind"],  row["id"],       row["catalogId"], row["title"],
                        row["artist"],   row["album"], row["duration"], row["artists"]};
        if (op == "lyrics") {
            args = {song, args.at(1).toString("auto")};
        } else if (op == "wiki") {
            args = {song};
        } else {
            args = {song, args.at(2), args.at(3), args.at(4)};
        }
    } else if (op == "detail") {
        args = {row["kind"], row["id"], row["libraryId"], row["appleFavorites"].toBool(),
                row["lastModifiedDate"]};
    }
    return QCryptographicHash::hash(QJsonDocument(QJsonArray{op, args}).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256);
}
}

void WebResponseCache::discard(const QByteArray &key) {
    if (auto flight = m_pending.take(key)) {
        for (const auto &reply : std::as_const(flight->waiting)) {
            reply({}, QStringLiteral("请求已取消"));
        }
    }
}

bool WebResponseCache::pendingLyrics(const QString &profile, const QJsonArray &args) const {
    const auto active = m_pending.value(m_currentLyrics);
    return profile == m_profile && active && active->cacheable && m_currentLyrics == identity("lyrics", args);
}

void WebResponseCache::cancelLyrics() {
    discard(std::exchange(m_currentLyrics, {}));
}

void WebResponseCache::trim() {
    m_lyrics.clear();
    m_catalog.clear();
}

void WebResponseCache::clearLyrics() {
    m_lyrics.clear();
    cancelLyrics();
}

// 写操作会改变歌单和资料库。已在途的读取仍须结算，但其旧快照不能回填缓存。
void WebResponseCache::invalidateCatalog(CacheManager *manager) {
    m_catalog.clear();
    m_playlists.clear();
    for (const auto &flight : std::as_const(m_pending)) {
        if (flight->disk.request != m_currentLyrics) {
            flight->cacheable = false;
        }
    }
    if (manager) {
        manager->clear(Metadata, [](QJsonObject) {});
    }
}

void WebResponseCache::clearCatalog() {
    m_catalog.clear();
    m_playlists.clear();
    const auto keys = m_pending.keys();
    for (const auto &key : keys) {
        if (key != m_currentLyrics) {
            discard(key);
        }
    }
}

void WebResponseCache::request(CacheManager *manager, const QString &profile, const QString &op,
                               const QJsonArray &args, bool bypass, Start start, Reply reply) {
    if (profile != m_profile) {
        m_profile = profile;
        clearLyrics();
        clearCatalog();
    }
    const auto item = args.at(0).toObject();
    const auto ttl = lifetime(op, item);
    const bool lyrics = op == "lyrics";
    if (!ttl || ((lyrics || op == "detail") && item["id"].toString().isEmpty())) {
        start(std::move(reply));
        return;
    }
    const auto key = identity(op, args);
    if (lyrics) {
        m_currentLyrics = key;
    }
    auto &memory = lyrics ? m_lyrics : m_catalog;
    if (!bypass) {
        if (auto entry = memory.object(key); entry && !entry->expires.hasExpired()) {
            reply({{"body", entry->body}, {"_metadataCacheHit", true}}, {});
            return;
        }
        if (auto active = m_pending.value(key); active && active->cacheable) {
            active->waiting.append(std::move(reply));
            return;
        }
    }
    memory.remove(key);
    discard(key);
    auto flight = std::make_shared<Flight>();
    flight->waiting.append(std::move(reply));
    flight->ttl = ttl;
    flight->disk.request = key;
    m_pending.insert(key, flight);
    // 个人列表、搜索、评论及百科仅驻内存。资料库详情须由当前账号列表确认。
    const bool library = item["id"].toString().startsWith("library-");
    const auto ids = args.at(0).toArray();
    const bool publicSongs = op == "songs" && std::none_of(ids.begin(), ids.end(), [](const QJsonValue &id) {
                                 return id.toString().startsWith("library-");
                             });
    const bool persist = manager && !profile.isEmpty() &&
                         (lyrics || publicSongs || op == "artistAlbums" || op == "trackPage" ||
                          (op == "detail" && (!library || m_playlists.contains(item["id"].toString()))));
    if (persist) {
        flight->disk = {lyrics ? Lyrics : Metadata, WebMusic::Id, profile, "response-v1", key};
        flight->generation = manager->generation(flight->disk.nameSpace);
    }
    const auto receive = [self = QPointer(this), manager, flight, op](QJsonObject response, QString error) {
        if (!self || self->m_pending.value(flight->disk.request) != flight) {
            return;
        }
        if (flight->cacheable && op == "userPlaylists" && response["body"].toObject()["code"] == 200) {
            const auto rows = response["body"].toObject()["value"].toObject()["items"].toArray();
            for (const auto &row : rows) {
                self->m_playlists.insert(row.toObject()["id"].toString());
            }
        }
        self->finish(flight, manager, response, error);
    };
    if (!persist || bypass) {
        start(receive);
        return;
    }
    manager->lookup(flight->disk, flight->generation,
                    [self = QPointer(this), manager, flight, start = std::move(start),
                     receive](std::optional<QJsonObject> result) {
                        if (!self || self->m_pending.value(flight->disk.request) != flight) {
                            return;
                        }
                        if (result) {
                            const auto expires = result->take("expires").toInteger();
                            const auto remaining = expires - QDateTime::currentMSecsSinceEpoch();
                            if (remaining > 0 && remaining <= flight->ttl && result->value("code") == 200 &&
                                result->contains("value")) {
                                self->finish(flight, manager,
                                             {{"body", *result}, {"_metadataCacheHit", true}}, {}, expires);
                                return;
                            }
                        }
                        start(receive);
                    });
}

void WebResponseCache::finish(const Pending &flight, CacheManager *manager, QJsonObject response,
                              QString error, qint64 expires) {
    const auto &key = flight->disk.request;
    m_pending.remove(key);
    auto body = response["body"].toObject();
    const auto value = body.value("value");
    if (flight->cacheable && error.isEmpty() && body["code"] == 200 && !value.isUndefined() &&
        !value.isNull() && !(value.isString() && value.toString().isEmpty()) &&
        !(value.isObject() && (value.toObject().isEmpty() || value.toObject()["incomplete"].toBool()))) {
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto &memory = key == m_currentLyrics ? m_lyrics : m_catalog;
        const auto cost = QJsonDocument(body).toJson(QJsonDocument::Compact).size() + 256;
        if (cost <= memory.maxCost()) {
            memory.insert(
                key, new Entry{body, QDeadlineTimer(expires ? qMax<qint64>(0, expires - now) : flight->ttl)},
                cost);
        }
        if (!expires && manager && !flight->disk.nameSpace.isEmpty()) {
            body["expires"] = now + flight->ttl;
            manager->store(flight->disk, flight->generation, body, flight->ttl);
        }
    }
    for (const auto &reply : std::as_const(flight->waiting)) {
        reply(response, error);
    }
}
