#pragma once
#include "RehearsalSource.h"
#include <QFileSystemWatcher>
#include <QTimer>

class RehearsalController;

// A read-only follower of the normal playback service. It never takes ownership
// of playback, advances the queue, or opens a rehearsal audio output.
class RehearsalBand : public QObject {
  public:
    RehearsalBand(Host *host, RehearsalController *room);
    void watch();
    void setEnabled(bool enabled);
    void windowChanged();
    void suspend();
    void cancelAnalysis();
    bool receive(const QJsonObject &event);

  private:
    void discover(bool initial);
    void refresh(bool tick = false);
    void prepare();
    void submit(const QString &path);
    void announce();
    void sync(bool playing);
    QString currentKey() const;
    bool playing() const;
    Host *m_host;
    RehearsalController *m_room;
    const MusicPlayer *m_player;
    std::unique_ptr<QFileSystemWatcher> m_watcher;
    std::unique_ptr<RehearsalSource> m_source;
    RehearsalSource::File m_copy;
    QTimer m_refresh, m_clock;
    QString m_key, m_mix, m_session, m_job;
    QStringList m_cancelled;
    QJsonObject m_activity;
    double m_lastPosition = -1;
    qint64 m_marker = -1, m_readyMarker = -1;
    bool m_enabled = false, m_probe = false, m_lastMuted = false;
};
