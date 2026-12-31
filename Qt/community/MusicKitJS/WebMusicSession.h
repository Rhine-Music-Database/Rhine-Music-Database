#pragma once

#include "MusicLibrary.h"
#include "WebMusic.h"

// 服务核验结束后才更新界面。应用连接后台服务与单进程组件测试共用同一个状态转换。
inline void observeWebMusicAuthorization(MusicLibrary *library, Host *host) {
    auto check = [library, host, verified = host->hasCredential(WebMusic::Id)]() mutable {
        const bool authorized = host->hasCredential(WebMusic::Id);
        const bool disconnected = verified && !authorized;
        verified = authorized;
        if (disconnected && library->isAppleMusic() && !library->uid.isEmpty() &&
            !library->restoringAccount && !library->accountLoading) {
            // 授权撤销和进程中断必须区分，沿用个人接口的核验与清理逻辑，不自动弹出登录页。
            library->restoreAccount({}, true);
        }
    };
    if (auto *service = host->playbackConnection()) {
        QObject::connect(service, &PlaybackConnection::snapshotChanged, library, check, Qt::QueuedConnection);
    } else {
        QObject::connect(host, &Host::mediaChanged, library, check, Qt::QueuedConnection);
    }
}
