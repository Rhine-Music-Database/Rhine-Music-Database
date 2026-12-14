#pragma once
#include "MusicApi.h"
#include <atomic>
#include <functional>
#include <memory>

class MusicPlayer;

// 仅在播放器进程内解析授权在线音源；临时副本由接收方持有至分析任务读完。
class RehearsalSource : public QObject {
  public:
    using File = std::shared_ptr<const QString>;
    using Reply = std::function<void(File, QString)>;
    RehearsalSource(Host *host, MusicPlayer *player, QObject *parent = nullptr);
    ~RehearsalSource() override;
    void prepare(Reply callback);
    void prepare(const QJsonObject &track, Reply callback);
    void cancel();

  private:
#ifdef RHINE_REHEARSAL_TEST
    friend struct RehearsalTestSource;
#endif
    Host *m_host;
    MusicPlayer *m_player;
    MusicApi m_api;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    Reply m_reply;
    void start(const QJsonObject &track, bool continuous, Reply callback);
    QString m_track;
    bool m_continuous = false;
    int m_epoch = 0;
    void complete(File file, QString error);
    void checkCurrent();
};
