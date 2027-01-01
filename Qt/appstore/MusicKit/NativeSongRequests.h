#pragma once
#include "SongInfo.h"
#include <QThread>

namespace AppleMusic {
// 系统播放器及 Swift 回调留在主线程，公开资料的网络、匹配和解析在独立事件循环中运行。
class NativeSongRequests final : public QObject {
  public:
    explicit NativeSongRequests(SongInfo::Fetch fetch = {});
    ~NativeSongRequests() override;
    void request(const QString &operation, const QJsonArray &arguments, SongInfo::Reply reply);
    void cancelLyrics();
    void clear();

  private:
    QThread m_thread;
    SongInfo *m_info;
    quint64 m_epoch = 0;
    quint64 m_lyrics = 0;
};
}
