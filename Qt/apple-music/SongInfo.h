#pragma once

#include "Recording.h"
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

namespace AppleMusic {
struct SongLabels {
    QString rateLimit = QStringLiteral("网络来源请求频繁，请稍后重试");
    QString wikiSource = QStringLiteral("资料来源：网络");
};

// 每个来源在自己的事件循环上管理并发、限流、匹配和取消。这里只接触公开歌曲字段。
class SongInfo : public QObject {
  public:
    using Reply = std::function<void(QJsonValue, QString)>;
    using Received = std::function<void(int, QByteArray)>;
    using Fetch = std::function<void(const QNetworkRequest &, Received)>;

    explicit SongInfo(QString provider, Fetch fetch = {}, SongLabels labels = {});
    ~SongInfo() override;
    static bool supports(const QString &operation);
    void request(const QString &operation, const QJsonArray &args, Reply reply, bool refresh = false);
    void clear();
    void cancelLyrics();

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
        Song::RecordingMatches candidates;
        QString failure;
        QList<Matched> waiting;
        Job job = std::make_shared<Activity>();
        bool lyricsOnly = false;
    };
    using Search = std::shared_ptr<Lookup>;
    const QString m_provider;
    const SongLabels m_labels;
    QNetworkAccessManager m_network{this};
    Fetch m_fetch;
    friend struct SongInfoTestAccess;
    QDeadlineTimer m_limited;
    QElapsedTimer m_clock;
    QTimer m_wake{this};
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
}
