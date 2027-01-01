#pragma once
#include "../../apple-music/SongInfo.h"
#include "WebResponseCache.h"

class WebMusic;

// 社区版在播放服务的事件循环上请求资料，并按当前 WebKit 档案隔离响应。
class WebSongInfo final : public AppleMusic::SongInfo {
  public:
    explicit WebSongInfo(Fetch fetch = {});
    ~WebSongInfo() override;
    void dispatch(WebMusic &music, CacheManager *manager, const QString &operation, const QJsonObject &values,
                  WebResponseCache::Reply reply);
    void forgetAccount(CacheManager *manager);
    void clear();
    WebResponseCache responses;
};
