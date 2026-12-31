#pragma once
#if !defined(RHINE_COMMUNITY_MUSICKIT_JS) || defined(RHINE_MUSICKIT) || defined(RHINE_APP_STORE)
#error "Community Apple Music only"
#endif
#include "storage/CacheManager.h"
#include <QCache>
#include <QSet>
#include <QDeadlineTimer>
#include <QPointer>
#include <QJsonArray>
#include <memory>

// 每个社区版播放服务独占。只缓存已规范化的响应，绝不保存 SDK 命令、凭据或网页。
class WebResponseCache final : public QObject {
  public:
    using Reply = std::function<void(QJsonObject, QString)>;
    using Start = std::function<void(Reply)>;
    static inline const QString Lyrics = QStringLiteral("apple.web.lyrics");
    static inline const QString Metadata = QStringLiteral("apple.web.metadata");
    void request(CacheManager *manager, const QString &profile, const QString &operation,
                 const QJsonArray &arguments, bool bypass, Start start, Reply reply);
    bool pendingLyrics(const QString &profile, const QJsonArray &args) const;
    void cancelLyrics();
    void clearLyrics();
    void clearCatalog();
    void invalidateCatalog(CacheManager *manager);
    void trim();

  private:
    struct Entry {
        QJsonObject body;
        QDeadlineTimer expires;
    };
    struct Flight {
        QList<Reply> waiting;
        CacheKey disk;
        quint64 generation = 0;
        int ttl = 0;
        bool cacheable = true;
    };
    using Pending = std::shared_ptr<Flight>;
    QCache<QByteArray, Entry> m_lyrics{4 * 1024 * 1024}, m_catalog{12 * 1024 * 1024};
    QHash<QByteArray, Pending> m_pending;
    QByteArray m_currentLyrics;
    QString m_profile;
    QSet<QString> m_playlists;
    void finish(const Pending &flight, CacheManager *manager, QJsonObject response, QString error,
                qint64 expires = 0);
    void discard(const QByteArray &key);
};
