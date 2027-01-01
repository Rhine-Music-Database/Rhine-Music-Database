#include "WebResponseCache.h"
#include <utility>

void WebResponseCache::discard(const QByteArray &key) {
    if (auto flight = m_pending.take(key)) {
        for (const auto &reply : std::as_const(flight->waiting)) {
            reply({}, QStringLiteral("请求已取消"));
        }
    }
}

bool WebResponseCache::pendingLyrics(const QString &profile, const QJsonArray &args) const {
    const auto active = m_pending.value(m_currentLyrics);
    return profile == m_profile && active && active->cacheable &&
           m_currentLyrics == identity("lyrics", args, LyricsGroup);
}

void WebResponseCache::cancelLyrics() {
    discard(std::exchange(m_currentLyrics, {}));
}

void WebResponseCache::clearLyrics() {
    forgetLyrics();
    cancelLyrics();
}

// 写操作后仍要通知等待者，但旧响应不能回填缓存。
void WebResponseCache::invalidateCatalog(CacheManager *manager) {
    forgetCatalog();
    for (const auto &flight : std::as_const(m_pending)) {
        if (flight->read.group != LyricsGroup) {
            flight->cacheable = false;
        }
    }
    if (manager) {
        manager->clear(Metadata, [](QJsonObject) {});
    }
}

void WebResponseCache::clearCatalog() {
    forgetCatalog();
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
    const auto read = prepare(manager, profile, op, args, bypass);
    if (read.key.isEmpty()) {
        start(std::move(reply));
        return;
    }
    if (read.group == LyricsGroup) {
        m_currentLyrics = read.key;
    }
    if (!read.hit.isEmpty()) {
        reply({{"body", read.hit}, {"_metadataCacheHit", true}}, {});
        return;
    }
    if (auto active = m_pending.value(read.key); !bypass && active && active->cacheable) {
        active->waiting.append(std::move(reply));
        return;
    }
    discard(read.key);
    auto flight = std::make_shared<Flight>();
    flight->read = read;
    flight->waiting.append(std::move(reply));
    m_pending.insert(read.key, flight);
    const auto receive = [self = QPointer(this), manager = QPointer(manager), flight](QJsonObject response,
                                                                                      QString error) {
        if (!self || self->m_pending.value(flight->read.key) != flight) {
            return;
        }
        if (flight->cacheable && error.isEmpty()) {
            self->commit(manager, flight->read, response["body"].toObject());
        }
        self->finish(flight, response, error);
    };
    if (bypass || read.disk.nameSpace.isEmpty()) {
        if (!bypass) {
            miss(read);
        }
        start(receive);
        return;
    }
    manager->lookup(read.disk, read.generation,
                    [self = QPointer(this), flight, start = std::move(start),
                     receive](std::optional<QJsonObject> result) {
                        if (!self || self->m_pending.value(flight->read.key) != flight) {
                            return;
                        }
                        if (flight->cacheable && self->promote(flight->read, std::move(result))) {
                            self->finish(flight, {{"body", flight->read.hit}, {"_metadataCacheHit", true}},
                                         {});
                            return;
                        }
                        self->miss(flight->read);
                        start(receive);
                    });
}

void WebResponseCache::finish(const Pending &flight, QJsonObject response, QString error) {
    m_pending.remove(flight->read.key);
    for (const auto &reply : std::as_const(flight->waiting)) {
        reply(response, error);
    }
}
