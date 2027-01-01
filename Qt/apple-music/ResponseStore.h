#pragma once
#include "CacheDiagnostics.h"
#include "storage/CacheManager.h"
#include <QCache>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <array>

namespace AppleMusic {
// 所有状态由所属服务的事件循环独占。SQLite 在 CacheManager 的工作线程上访问。
// 两种发行版保留升级前各自的键格式和账号作用域，不迁移、跨读或共享用户数据库。
class ResponseStore {
  protected:
    enum Group { LyricsGroup, MetadataGroup, PlaylistsGroup, Count };
    enum class Format { Native, Web };
    struct Read {
        QByteArray key;
        quint64 serial = 0;
        int ttl = 0;
        QJsonObject hit;
        CacheKey disk;
        quint64 generation = 0;
        Group group = MetadataGroup;
        bool listing = false;
        int offset = 0;
        qint64 revision = 0;
    };
    explicit ResponseStore(Format format) : format(format) {
        clock.start();
    }

    QByteArray identity(const QString &op, QJsonArray args, Group group) const {
        const auto item = args.at(0).toObject();
        if (op == "lyrics" || op == "wiki" || op == "comments" || op == "commentReplies") {
            QJsonArray song{item["provider"],  item["kind"],     item["id"],
                            item["catalogId"], item["title"],    item["artist"],
                            item["album"],     item["duration"], item["artists"]};
            if (op == "lyrics") {
                const auto source = args.at(1).toString("auto");
                if (format == Format::Native) {
                    song.append(source);
                    args = std::move(song);
                } else {
                    args = {song, source};
                }
            } else if (op == "wiki") {
                args = {song};
            } else {
                args = {song, args.at(2), args.at(3), args.at(4)};
            }
        } else if (op == "detail") {
            if (format == Format::Web) {
                args = {item["kind"], item["id"], item["libraryId"], item["appleFavorites"].toBool(),
                        item["lastModifiedDate"]};
            } else {
                args = {item["kind"], item["id"], item["appleFavorites"].toBool(), item["lastModifiedDate"]};
            }
            // 当前歌曲在列表和详情间反复查询。仅复用规范化参数的摘要，再由原缓存核对账号、
            // 有效期及强制刷新，不保存第二份响应。
            if (lastDetail == args) {
                return lastDetailKey;
            }
        } else if (op == "userPlaylists" && format == Format::Web) {
            const auto offset = args.at(1).toInt();
            args = {args.at(0), offset, offset ? playlistRevision : 0};
        }
        const auto data = QJsonDocument(QJsonArray{op, args}).toJson(QJsonDocument::Compact);
        auto key = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        if (format == Format::Native) {
            key.prepend(char(group));
        }
        if (op == "detail" && data.size() <= 2048) {
            lastDetail = args;
            lastDetailKey = key;
        }
        return key;
    }

    Read prepare(CacheManager *manager, const QString &scope, const QString &op, const QJsonArray &args,
                 bool bypass) {
        const auto item = args.at(0).toObject();
        const auto id = item["id"].toString();
        Read read;
        const bool web = format == Format::Web;
        read.listing = op == "userPlaylists";
        const bool detail = op == "detail";
        if ((op == "lyrics" || detail) && id.isEmpty()) {
            return {};
        }
        if (op == "lyrics" || (!web && op == "translateLyrics")) {
            read.group = LyricsGroup;
            read.ttl = 86400000;
        } else if (read.listing || (detail && item["kind"] == "playlist")) {
            read.group = PlaylistsGroup;
            read.ttl = detail && !item["lastModifiedDate"].toString().isEmpty() ? 300000 : 30000;
            if (web && read.listing) {
                read.offset = args.at(1).toInt();
                read.revision = playlistRevision;
            }
        } else if (op == "search" || op == "likedSongs" || op == "likedAlbums" ||
                   (web && (op == "comments" || op == "commentReplies"))) {
            read.ttl = 30000;
        } else if (detail || op == "songs" || op == "artistAlbums" || op == "trackPage" ||
                   (web && op == "wiki")) {
            read.ttl = 300000;
        } else {
            return {};
        }
        // 原生允许先留内存快照，两版都要等本次列表确认后才可读取资料库歌单。
        const bool library = detail && id.startsWith("library-");
        const bool confirmed = !library || playlists.contains(id);
        const bool readable = read.group != PlaylistsGroup || confirmed;
        auto &stats = totals[read.group];
        if (bypass) {
            ++stats.bypasses;
        }
        if (web && !readable) {
            if (!bypass) {
                ++stats.misses;
            }
            return {};
        }
        read.key = identity(op, args, read.group);
        auto &store = memory(read.group);
        if (!bypass && readable) {
            if (auto *entry = store.object(read.key); entry && entry->expires > clock.elapsed()) {
                ++stats.memory;
                read.hit = entry->body;
                return read;
            }
        }
        store.remove(read.key);
        // 搜索、评论、百科、个人列表不落盘。混有资料库编号的批量歌曲也不落盘。
        if (manager && !scope.isEmpty() &&
            (read.group == LyricsGroup || (detail && confirmed) || op == "artistAlbums" ||
             op == "trackPage" || (op == "songs" && publicSongs(args.at(0).toArray())))) {
            const bool lyrics = read.group == LyricsGroup;
            const auto *nameSpace = lyrics ? "lyrics" : "metadata";
            if (web) {
                nameSpace = lyrics ? "apple.web.lyrics" : "apple.web.metadata";
            }
            read.disk = {nameSpace, web ? "apple.web" : "apple", scope,
                         web && !lyrics ? "response-v2" : "response-v1", read.key};
            read.generation = manager->generation(read.disk.nameSpace);
        }
        return read;
    }

    void miss(const Read &read) {
        ++totals[read.group].misses;
    }

    bool promote(Read &read, std::optional<QJsonObject> result) {
        if (!result || !valid(*result)) {
            return false;
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto expires = result->take("expires").toInteger();
        if (expires <= now || expires > now + read.ttl) {
            return false;
        }
        ++totals[read.group].disk;
        read.ttl = int(expires - now);
        read.hit = std::move(*result);
        remember(read, read.hit);
        return true;
    }

    void commit(CacheManager *manager, const Read &read, const QJsonObject &body) {
        if (!valid(body)) {
            return;
        }
        if (read.listing) {
            const auto items = body["value"].toObject()["items"];
            if (!items.isArray() || (read.offset && read.revision != playlistRevision)) {
                return;
            }
            if (!read.offset) {
                ++playlistRevision;
                playlists.clear();
            }
            for (const auto &row : items.toArray()) {
                const auto id = row.toObject()["id"].toString();
                if (id.startsWith("library-")) {
                    playlists.insert(id);
                }
            }
        }
        if (manager && !read.disk.nameSpace.isEmpty()) {
            auto record = body;
            record["expires"] = QDateTime::currentMSecsSinceEpoch() + read.ttl;
            manager->store(read.disk, read.generation, record, read.ttl);
        }
        remember(read, body);
    }

    void forgetCatalog() {
        lastDetail = {};
        lastDetailKey.clear();
        catalog.clear();
        playlists.clear();
        ++playlistRevision;
    }
    void forgetLyrics() {
        lyrics.clear();
    }
    void trimMemory() {
        lyrics.clear();
        lastDetail = {};
        lastDetailKey.clear();
        catalog.clear();
    }

    QJsonObject counters() const {
        QJsonObject result;
        constexpr const char *names[] = {"lyrics", "metadata", "playlists"};
        for (int i = 0; i < Count; ++i) {
            const auto &s = totals[i];
            result[names[i]] = QJsonObject{{"memoryHits", s.memory},
                                           {"diskHits", s.disk},
                                           {"misses", s.misses},
                                           {"bypasses", s.bypasses}};
        }
        return result;
    }

  private:
    struct Entry {
        QJsonObject body;
        qint64 expires;
    };
    struct Stats {
        qint64 memory = 0;
        qint64 disk = 0;
        qint64 misses = 0;
        qint64 bypasses = 0;
    };
    mutable QJsonArray lastDetail;
    mutable QByteArray lastDetailKey;
    const Format format;
    std::array<Stats, Count> totals{};
    QCache<QByteArray, Entry> lyrics{4 * 1024 * 1024};
    QCache<QByteArray, Entry> catalog{12 * 1024 * 1024};
    QElapsedTimer clock;
    QSet<QString> playlists;
    qint64 playlistRevision = 0;

    static bool publicSongs(const QJsonArray &ids) {
        for (const auto &id : ids) {
            if (id.toString().startsWith("library-")) {
                return false;
            }
        }
        return true;
    }
    static bool valid(const QJsonObject &body) {
        const auto value = body["value"];
        return body["code"] == 200 && !value.isNull() && !value.isUndefined() &&
               !(value.isString() && value.toString().isEmpty()) &&
               !(value.isObject() && (value.toObject().isEmpty() || value.toObject()["incomplete"].toBool()));
    }
    QCache<QByteArray, Entry> &memory(Group group) {
        return group == LyricsGroup ? lyrics : catalog;
    }
    void remember(const Read &read, const QJsonObject &body) {
        auto &store = memory(read.group);
        const auto cost = QJsonDocument(body).toJson(QJsonDocument::Compact).size() + 256;
        if (cost <= store.maxCost()) {
            store.insert(read.key, new Entry{body, clock.elapsed() + read.ttl}, cost);
        }
    }
};
}
