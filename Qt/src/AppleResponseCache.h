#pragma once

#include "storage/CacheManager.h"
#include <QDateTime>
#include <QCache>
#include <QSet>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <array>

// GUI thread only. SQLite work runs in CacheManager. Only aggregate counters leave the cache.
class AppleResponseCache {
    enum Group { Lyrics, Metadata, Playlists, Count };
    struct Entry {
        QJsonObject body;
        qint64 expires;
    };
    struct Stats {
        qint64 hits = 0, disk = 0, misses = 0, bypasses = 0;
    };
    using Counters = std::array<Stats, Count>;
    Counters totals{}, baseline{};
    QCache<QByteArray, Entry> lyrics{4 * 1024 * 1024}, catalog{12 * 1024 * 1024};
    QHash<QByteArray, quint64> pending;
    quint64 serial = 0;
    quint64 latestLyrics = 0;
    QElapsedTimer clock;
    int accountEpoch = -1;
    QSet<QString> libraryPlaylists;

  public:
    struct Read {
        QByteArray key;
        quint64 serial = 0;
        int ttl = 0;
        QJsonObject hit;
        CacheKey disk;
        quint64 generation = 0;
        bool listing = false;
    };

    AppleResponseCache() {
        clock.start();
    }

    Read lookup(CacheManager *manager, int epoch, const QString &op, QJsonArray args, bool bypass) {
        if (epoch != accountEpoch) {
            clear();
            accountEpoch = epoch;
        }
        const auto item = args.at(0).toObject();
        Group group;
        int ttl;
        if (op == "lyrics" || op == "translateLyrics") {
            group = Lyrics;
            latestLyrics = ++serial;
            ttl = 24 * 60 * 60 * 1000;
            if (op == "lyrics") {
                if (item["id"].toString().isEmpty()) {
                    return {};
                }
                args = {item["provider"], item["kind"],   item["id"],    item["catalogId"],
                        item["title"],    item["artist"], item["album"], item["duration"],
                        item["artists"], args.at(1).toString("auto")};
            }
        } else if (op == "userPlaylists" || (op == "detail" && item["kind"] == "playlist")) {
            group = Playlists;
            ttl = op == "detail" && !item["lastModifiedDate"].toString().isEmpty() ? 300000 : 30000;
        } else if (op == "detail" || op == "songs" || op == "artistAlbums" || op == "trackPage" ||
                   op == "search" || op == "likedSongs" || op == "likedAlbums") {
            group = Metadata;
            ttl = op == "search" || op.startsWith("liked") ? 30000 : 300000;
        } else {
            return {};
        }
        // A library playlist can only be restored after the current authorized listing confirms its ID.
        const auto id = item["id"].toString();
        bool persist = group == Lyrics || op == "artistAlbums" || op == "trackPage" ||
                       (op == "detail" && (!id.startsWith("library-") || libraryPlaylists.contains(id)));
        if (op == "songs") {
            persist = true;
            for (const auto &value : args.at(0).toArray()) {
                if (value.toString().startsWith("library-")) {
                    persist = false;
                }
            }
        }
        if (op == "detail") {
            if (item["id"].toString().isEmpty()) {
                return {};
            }
            args = {item["kind"], item["id"], item["appleFavorites"].toBool(), item["lastModifiedDate"]};
        }
        const bool confirmed = group != Playlists || op != "detail" || !id.startsWith("library-") ||
                               libraryPlaylists.contains(id);
        auto &store = group == Lyrics ? lyrics : catalog;
        const auto data = QJsonDocument(QJsonArray{op, args}).toJson(QJsonDocument::Compact);
        const auto key =
            QByteArray(1, char(group)) + QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        auto &stats = totals[group];
        if (!bypass) {
            if (auto *entry = store.object(key); confirmed && entry && entry->expires > clock.elapsed()) {
                ++stats.hits;
                return {key, 0, 0, entry->body};
            }
            // Count the miss only after both cache levels have been checked.
        } else {
            ++stats.bypasses;
        }
        store.remove(key);
        if (group != Lyrics) {
            ++serial;
        }
        pending.insert(key, serial);
        Read read{key, serial, ttl, {}};
        read.listing = op == "userPlaylists";
        if (manager && persist) {
#if defined(USE_MUSICKIT_MOCK)
            constexpr auto scope = "mock";
#elif defined(USE_MUSICKIT_LOCAL)
            constexpr auto scope = "local";
#else
            constexpr auto scope = "app";
#endif
            read.disk = CacheKey{group == Lyrics ? "lyrics" : "metadata", "apple", scope, "response-v1", key};
            read.generation = manager->generation(read.disk.nameSpace);
        }
        return read;
    }

    void resolve(CacheManager *manager, Read read, bool bypass, std::function<void(Read)> next) {
        if (!read.serial || bypass) {
            next(read);
            return;
        }
        const int group = read.key.front();
        if (!manager || read.disk.nameSpace.isEmpty()) {
            ++totals[group].misses;
            next(read);
            return;
        }
        manager->lookup(read.disk, read.generation,
                        [this, read, next, group](std::optional<QJsonObject> result) mutable {
                            // Swift cancels the previous lyric task on dispatch. A delayed disk miss must
                            // never start an older song's request after a newer song was selected.
                            if (group == Lyrics && latestLyrics != read.serial) {
                                if (pending.value(read.key) == read.serial) {
                                    pending.remove(read.key);
                                }
                                return;
                            }
                            const auto now = QDateTime::currentMSecsSinceEpoch();
                            const auto expires = result ? result->take("expires").toInteger() : 0;
                            if (result && pending.value(read.key) == read.serial && expires > now &&
                                expires - now <= read.ttl && result->value("code").toInt() == 200 &&
                                result->contains("value")) {
                                ++totals[group].disk;
                                read.ttl = int(expires - now);
                                read.hit = *result;
                                finish(nullptr, read, read.hit);
                            } else {
                                ++totals[group].misses;
                            }
                            next(read);
                        });
    }

    void finish(CacheManager *manager, const Read &read, const QJsonObject &body) {
        // Only the newest request may populate a key, including after refresh or logout.
        if (!read.serial || pending.value(read.key) != read.serial) {
            return;
        }
        pending.remove(read.key);
        const auto value = body["value"];
        if (body["code"].toInt() != 200 || value.isNull() || value.isUndefined() ||
            (value.isObject() && (value.toObject().isEmpty() || value.toObject()["incomplete"].toBool()))) {
            return;
        }
        if (read.listing) {
            libraryPlaylists.clear();
            for (const auto &row : value.toObject()["items"].toArray()) {
                libraryPlaylists.insert(row.toObject()["id"].toString());
            }
        }
        if (manager && !read.disk.nameSpace.isEmpty()) {
            auto record = body;
            record["expires"] = QDateTime::currentMSecsSinceEpoch() + read.ttl;
            manager->store(read.disk, read.generation, record, read.ttl);
        }
        auto &store = read.key.front() == char(Lyrics) ? lyrics : catalog;
        const auto cost = QJsonDocument(body).toJson(QJsonDocument::Compact).size() + 256;
        if (cost <= store.maxCost()) {
            store.insert(read.key, new Entry{body, clock.elapsed() + read.ttl}, cost);
        }
    }

    void invalidateCatalog() {
        libraryPlaylists.clear();
        catalog.clear();
        pending.removeIf([](auto it) { return it.key().front() != char(Lyrics); });
    }
    void trimMemory() {
        catalog.clear();
        lyrics.clear();
    }
    void clear() {
        libraryPlaylists.clear();
        trimMemory();
        pending.clear();
    }

    void startRecording() {
        baseline = totals;
    }
    QJsonObject report() const {
        constexpr const char *names[] = {"lyrics", "metadata", "playlists"};
        QJsonObject result;
        for (int i = 0; i < Count; ++i) {
            const auto memory = totals[i].hits - baseline[i].hits;
            const auto disk = totals[i].disk - baseline[i].disk;
            const auto hits = memory + disk;
            const auto misses = totals[i].misses - baseline[i].misses;
            result[names[i]] = QJsonObject{
                {"memoryHits", memory},
                {"diskHits", disk},
                {"misses", misses},
                {"bypasses", totals[i].bypasses - baseline[i].bypasses},
                {"hitRate", hits + misses ? QJsonValue(double(hits) / (hits + misses)) : QJsonValue::Null}};
        }
        return result;
    }

    QString summary() const {
        const auto rate = [&](Group group) {
            const auto &s = totals[group];
            const auto count = s.hits + s.disk + s.misses;
            return count ? QString::number(qRound(100. * (s.hits + s.disk) / count)) + "%"
                         : QStringLiteral("—");
        };
        return QStringLiteral("本次命中率  歌词 %1  元数据 %2  歌单 %3")
            .arg(rate(Lyrics), rate(Metadata), rate(Playlists));
    }
};
