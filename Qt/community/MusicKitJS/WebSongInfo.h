#pragma once

#include "WebSongFormats.h"
#include "WebResponseCache.h"
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QTimer>
#include <QQueue>
#include <QPointer>
#include <QNetworkReply>
#include <QDeadlineTimer>
#include <functional>
#include <memory>

class WebMusic;

// 与 WebKit 档案、插件和普通音乐网络缓存分开。所有调用都在播放服务的事件循环上完成。
class WebSongInfo final : public QObject {
  public:
    using Reply = std::function<void(QJsonValue, QString)>;
    using Received = std::function<void(int, QByteArray)>;
    using Fetch = std::function<void(const QNetworkRequest &, Received)>;

    explicit WebSongInfo(Fetch fetch = {});
    ~WebSongInfo() override;
    static bool supports(const QString &operation);
    void request(const QString &operation, const QJsonArray &args, Reply reply, bool refresh = false);
    void dispatch(WebMusic &music, CacheManager *manager, const QString &operation, const QJsonObject &values,
                  WebResponseCache::Reply reply);
    void forgetAccount(CacheManager *manager);
    void clear();
    void cancelLyrics();
    WebResponseCache responses;

  private:
    struct Activity {
        bool cancelled = false;
        QPointer<QNetworkReply> reply;
    };
    using Job = std::shared_ptr<Activity>;
    struct Match {
        QStringList ids;
        QStringList remainingQueries;
    };
    using Result = std::shared_ptr<const Match>;
    using Matched = std::function<void(Result, QString)>;
    struct Lookup {
        QJsonObject track;
        QStringList queries;
        QStringList excluded;
        WebSongFormats::RecordingMatches candidates;
        QString failure;
        QList<Matched> waiting;
        Job job = std::make_shared<Activity>();
        bool lyricsOnly = false;
    };
    using Search = std::shared_ptr<Lookup>;
    QNetworkAccessManager m_network;
    Fetch m_fetch;
    friend struct WebRateLimitTest;
    QDeadlineTimer m_limited;
    QElapsedTimer m_clock;
    QTimer m_wake;
    QQueue<qint64> m_starts;
    struct NetworkTask {
        QUrl url;
        Job job;
        Reply done;
    };
    QQueue<NetworkTask> m_queue;
    QSet<Activity *> m_active;
    QHash<QByteArray, QDeadlineTimer> m_missing;
    Job m_lyricJob;
    quint64 m_lyricId = 0;
    bool m_draining = false;
    void drain();
    void cancel(const Job &job);
    QHash<QByteArray, Result> m_matches;
    QHash<QByteArray, Search> m_searches;
    QHash<quint64, Reply> m_pending;
    quint64 m_serial = 0;
    quint64 m_generation = 0;

    void get(const QUrl &url, Received done, const Job &job);
    void netease(const QString &path, const QUrlQuery &query, Reply done, Job job = {});
    void resolve(const QJsonObject &track, bool refresh, Matched done, bool forLyrics = false);
    void search(const QByteArray &key, const Search &lookup);
    void lyrics(const QJsonObject &track, const QString &source, bool refresh, int step, bool failed,
                Reply done);
    void matchedLyrics(const QJsonObject &track, const Result &match, bool failed, Reply done);
    void networkLyrics(QStringList ids, bool failed, Reply done);
    void details(const QString &id, const QString &operation, const QJsonArray &args, Reply done);
};
