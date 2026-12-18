#pragma once
#include "MusicApi.h"
#include <atomic>
#include <functional>
#include <memory>

class MusicPlayer;

// 在线音频只供本次排练使用。接收方持有 File 期间保留播放缓存或下载的临时文件。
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
    Host *m_host;
    MusicPlayer *m_player;
    MusicApi m_api;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    Reply m_reply;
    void start(const QJsonObject &track, bool continuous, Reply callback);
    void download(const QJsonObject &track, const QString &quality, bool alternative);
    QString m_track;
    bool m_continuous = false;
    int m_epoch = 0;
    void complete(File file, QString error);
    void checkCurrent();
};
