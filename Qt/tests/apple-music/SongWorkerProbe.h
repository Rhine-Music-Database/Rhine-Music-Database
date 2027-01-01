#pragma once
#include "NativeSongRequests.h"
#include <QTest>
#include <atomic>

namespace AppleProbe {
inline bool nativeSongRequests() {
    using namespace AppleMusic;
    const QJsonObject song{{"provider", "apple"}, {"kind", "song"},     {"title", "Rain"},
                           {"artist", "Group"},   {"catalogId", "123"}, {"duration", 180000}};
    std::atomic_int started = 0;
    int replies = 0;
    int cancelled = 0;
    int loaded = 0;
    const auto done = [&](QJsonValue result, QString error) {
        if (!QThread::isMainThread()) {
            qFatal("Unexpected UI callback thread");
        }
        ++replies;
        if (error.isEmpty() && result.toObject()["source"] == "amll") {
            ++loaded;
        } else if (error.contains("取消")) {
            ++cancelled;
        }
    };
    const auto fetch = [&](const QNetworkRequest &request, SongInfo::Received received) {
        if (QThread::isMainThread() || request.url().host() != "amlldb.bikonoo.com") {
            qFatal("Unexpected song worker request");
        }
        ++started;
        QTimer::singleShot(1, [received] { received(200, R"(<tt><p begin="1">甲</p></tt>)"); });
    };
    NativeSongRequests service(fetch);
    for (int i = 0; i < 10; ++i) {
        service.request("lyrics", {song, "auto"}, done);
    }
    if (!QTest::qWaitFor([&] { return replies == 10; }, 5000) || loaded != 1 || cancelled != 9) {
        return false;
    }
    service.request("lyrics", {song, "auto"}, done);
    service.cancelLyrics();
    service.request("lyrics", {song, "auto"}, done);
    service.clear();
    if (!QTest::qWaitFor([&] { return replies == 12; }, 5000) || loaded != 1 || cancelled != 11) {
        return false;
    }
    // 退出时已发出的回调不能访问已释放的上层对象。
    {
        NativeSongRequests shortLived(fetch);
        shortLived.request("lyrics", {song, "auto"}, done);
    }
    service.request("lyrics", {song, "auto"}, done);
    return QTest::qWaitFor([&] { return replies == 13; }, 5000) && loaded == 2 && cancelled == 11 &&
           started >= 2;
}
}
