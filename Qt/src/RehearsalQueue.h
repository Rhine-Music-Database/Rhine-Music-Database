#pragma once
#include "RehearsalSource.h"
#include <QHash>
#include <QTimer>

class MusicPlayer;

// Only the playback service decides when a song ends or starts. This worker
// prepares the current and next recordings with the player's own engine.
class RehearsalQueue : public QObject {
    Q_OBJECT
  public:
    RehearsalQueue(Host *host, MusicPlayer *player);
    void setModelId(const QString &model);
    void stop();
    void shutdown();
    bool receive(const QJsonObject &event);
    bool owns(const QString &manifest) const;
    QJsonObject currentActivity() const;
    void retry();
    bool busy() const {
        return !m_job.isEmpty();
    }
    bool failed() const {
        return !m_error.isEmpty();
    }
    double progress() const {
        return m_progress;
    }
    QString status() const {
        return m_status;
    }

  signals:
    void changed();
    void analysisRequested(const QJsonObject &message);

  private:
    struct Result {
        QString manifest;
        bool instrumental = false;
        QJsonObject activity;
    };
    QString key(const QJsonObject &track) const;
    QString remember(const QString &id, const QString &manifest);
    void refresh();
    void start(const QJsonObject &track, const QString &key);
    void submit(const QString &path, const QString &title);
    void fail(const QString &message);
    void finish(bool cancel);
    void clear();
    void updateStatus(const QString &message, double progress);
    Host *m_host;
    MusicPlayer *m_player;
    RehearsalSource m_source;
    RehearsalSource::File m_copy;
    QTimer m_refresh;
    QHash<QString, Result> m_results;
    QString m_modelId = QStringLiteral("demucs");
    QString m_job, m_jobKey, m_error, m_errorKey, m_status, m_stage;
    double m_progress = 0, m_jobProgress = 0;
    bool m_submitted = false;
    bool m_shutdown = false;
};
