#pragma once
#include "../apple-music/ResponseStore.h"
#include <QPointer>

// 系统版按 Host 账号代次绑定读取票据。缓存规则和磁盘格式由公共层管理。
class AppleResponseCache final : public QObject, private AppleMusic::ResponseStore {
    QHash<QByteArray, quint64> pending;
    quint64 serial = 0;
    quint64 latestLyrics = 0;
    int accountEpoch = -1;
    QJsonObject baseline;

  public:
    using ResponseStore::Read;
    using ResponseStore::trimMemory;
    AppleResponseCache() : ResponseStore(Format::Native) {
    }

    Read lookup(CacheManager *manager, int epoch, const QString &op, const QJsonArray &args, bool bypass) {
        if (epoch != accountEpoch) {
            clear();
            accountEpoch = epoch;
        }
#if defined(USE_MUSICKIT_MOCK)
        static const auto scope = QStringLiteral("mock");
#elif defined(USE_MUSICKIT_LOCAL)
        static const auto scope = QStringLiteral("local");
#else
        static const auto scope = QStringLiteral("app");
#endif
        if (op == "lyrics" || op == "translateLyrics") {
            latestLyrics = ++serial;
        }
        auto read = prepare(manager, scope, op, args, bypass);
        if (!read.key.isEmpty() && read.hit.isEmpty()) {
            read.serial = read.group == LyricsGroup ? latestLyrics : ++serial;
            pending.insert(read.key, read.serial);
        }
        return read;
    }

    void resolve(CacheManager *manager, Read read, bool bypass, std::function<void(Read)> next,
                 std::function<void()> discarded = {}) {
        if (!read.serial || bypass) {
            next(read);
            return;
        }
        if (!manager || read.disk.nameSpace.isEmpty()) {
            miss(read);
            next(read);
            return;
        }
        manager->lookup(read.disk, read.generation,
                        [this, owner = QPointer(this), read, next = std::move(next),
                         discarded = std::move(discarded)](std::optional<QJsonObject> result) mutable {
                            if (!owner) {
                                return;
                            }
                            const bool current = pending.value(read.key) == read.serial;
                            // 清除、切歌或命中内存后，不得让旧查询取消新歌词。
                            if (read.group == LyricsGroup && latestLyrics != read.serial) {
                                if (current) {
                                    pending.remove(read.key);
                                }
                                if (discarded) {
                                    discarded();
                                }
                                return;
                            }
                            if (current && promote(read, std::move(result))) {
                                pending.remove(read.key);
                            } else {
                                miss(read);
                            }
                            next(read);
                        });
    }

    void finish(CacheManager *manager, const Read &read, const QJsonObject &body) {
        if (read.serial && pending.value(read.key) == read.serial) {
            pending.remove(read.key);
            commit(manager, read, body);
        }
    }

    void invalidateCatalog() {
        forgetCatalog();
        pending.removeIf([](auto it) { return it.key().front() != char(LyricsGroup); });
    }
    void clear() {
        latestLyrics = ++serial;
        forgetCatalog();
        forgetLyrics();
        pending.clear();
    }

    void startRecording() {
        baseline = counters();
    }
    QJsonObject report() const {
        return AppleMusic::cacheReport(counters(), baseline);
    }
    QString summary() const {
        return AppleMusic::cacheSummary(counters());
    }
};
