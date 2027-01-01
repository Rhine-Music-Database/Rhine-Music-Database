#pragma once
#if !defined(RHINE_COMMUNITY_MUSICKIT_JS) || defined(RHINE_MUSICKIT) || defined(RHINE_APP_STORE)
#error "Community Apple Music only"
#endif
#include "../../apple-music/ResponseStore.h"
#include <QPointer>
#include <memory>

// 播放服务按已验证账号隔离请求。同一请求合并等待者，所有回调均在服务事件循环上结算。
class WebResponseCache final : public QObject, private AppleMusic::ResponseStore {
  public:
    using Reply = std::function<void(QJsonObject, QString)>;
    using Start = std::function<void(Reply)>;
    using ResponseStore::counters;
    static inline const QString Lyrics = QStringLiteral("apple.web.lyrics");
    static inline const QString Metadata = QStringLiteral("apple.web.metadata");
    WebResponseCache() : ResponseStore(Format::Web) {
    }
    void request(CacheManager *manager, const QString &profile, const QString &operation,
                 const QJsonArray &arguments, bool bypass, Start start, Reply reply);
    bool pendingLyrics(const QString &profile, const QJsonArray &args) const;
    void cancelLyrics();
    void clearLyrics();
    void clearCatalog();
    void invalidateCatalog(CacheManager *manager);
    void trim() {
        trimMemory();
    }

  private:
    struct Flight {
        Read read;
        QList<Reply> waiting;
        bool cacheable = true;
    };
    using Pending = std::shared_ptr<Flight>;
    QHash<QByteArray, Pending> m_pending;
    QByteArray m_currentLyrics;
    QString m_profile;
    void finish(const Pending &flight, QJsonObject response, QString error);
    void discard(const QByteArray &key);
};
