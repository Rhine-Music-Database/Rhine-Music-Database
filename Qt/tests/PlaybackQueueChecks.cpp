#include "PlaybackQueue.h"
#include "MusicPlayer.h"
#include "AppStorage.h"
#include "MediaLoadDiagnostics.h"
#include "MusicApi.h"
#include "ProviderRegistry.h"
#include "LocalPlaybackAccess.h"
#include "TransitionTestTrack.h"
#ifdef Q_OS_WIN
#include "WindowsTransitionPlayer.h"
#endif
#include <QDateTime>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QDebug>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>

class AudioPlayerRegression {
  public:
    static void finishTrack(Host &host, MusicPlayer &player) {
        host.audio->completePlayback();
        player.tick(0, true);
    }

    static bool startFixtureStream(Host &host, const QUrl &url, bool cached = false) {
        host.ensureAudioPlayer();
        auto &audio = *host.audio;
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS) || defined(Q_OS_WIN)
        audio.useApplePlayback = false;
#endif
        audio.outputUnavailable = false;
        audio.playbackRequested = true;
        if (!cached) {
            audio.startMediaSource(url);
            return bool(audio.stream);
        }
        AudioCacheSession::Options options;
        options.sourceUrl = url;
        options.persistToCache = false;
        options.allowsUrl = [url](const QUrl &candidate) { return candidate == url; };
        audio.cacheSession = std::make_shared<AudioCacheSession>(std::move(options));
        QObject::connect(audio.cacheSession.get(), &AudioCacheSession::failed, &host,
                         [&audio] { audio.handleStreamFailure(); });
        return audio.cacheSession->start();
    }

    static bool startMidPlaybackExpiredFixture(Host &host, const QUrl &url, qint64 positionMs) {
        host.ensureAudioPlayer();
        auto &audio = *host.audio;
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS) || defined(Q_OS_WIN)
        audio.useApplePlayback = false;
#endif
        audio.outputUnavailable = false;
        audio.playbackRequested = true;
        audio.error.clear();
        audio.pendingFailure = false;
        audio.failureRecoverable = false;
        audio.lastPosition = positionMs;
        audio.progressClock.restart();
        audio.startMediaSource(url);
        if (!audio.stream) {
            return false;
        }
        // 模拟曲目已正常起播并正在读取中段数据；随后新请求返回 403/410 时应触发重新取址。
        audio.player->setSourceDevice(audio.stream.get(), url);
        audio.playbackWatchdog.start();
        return true;
    }

    static int streamHttpStatus(Host &host) {
        return host.audio ? host.audio->streamTransportState()["mediaHttpStatus"].toInt() : 0;
    }

#ifdef Q_OS_WIN
    static bool startWindowsFixtureStream(Host &host, const QUrl &url) {
        auto &audio = *host.audio;
        audio.applePlayer.reset(new WindowsTransitionPlayer);
        audio.useApplePlayback = true;
        audio.appleSource = url;
        audio.playbackRequested = true;
        auto &inner = *audio.applePlayer->audio;
        inner.outputUnavailable = false;
        inner.startMediaSource(url);
        return bool(inner.stream);
    }

    static void pollWindowsFixture(Host &host) {
        host.audio->checkApplePlayback();
    }
#endif
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS) || defined(Q_OS_WIN)
    static void failNativePlaybackOpens(Host &host) {
        host.ensureAudioPlayer();
        host.audio->nativePlaybackOpenGate = [](const QUrl &, bool) { return false; };
    }
#endif
};

/** 播放队列核心行为及离线异步补全回归。 */
namespace {
QJsonObject song(const QString &id) {
    return QJsonObject{{"kind", "song"}, {"provider", "alpha"}, {"id", id}, {"title", "测试 " + id}};
}

bool waitFor(const auto &ready, int timeoutMs = 1500) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return ready();
}

void checkNaturalPlaybackOrder(Host &host, const QString &path, const auto &check) {
    const auto audioPath = path + "/queue-order.wav";
    if (!check(TransitionTestTrack::writePulseTrack(audioPath, 120), "queue fixture can write local audio")) {
        return;
    }
    MusicApi api(&host);
    api.provider = "local";
    MusicPlayer player(&host, &api);
    const auto localSong = [&audioPath](const QString &id) {
        auto track = song(id);
        track["provider"] = "local";
        track["url"] = QUrl::fromLocalFile(audioPath).toString();
        return track;
    };
    const auto first = localSong("first");
    const auto last = localSong("last");
    const QJsonArray original{first, last};
    const QJsonArray shuffled{last, first};

    player.play(last, original);
    if (!check(!player.loading && !player.failed, "queue fixture loads a playable local track")) {
        return;
    }
    player.setMode("shuffle");
    check(player.queue.items() == shuffled, "shuffle starts at the current track");
    player.setMode("off");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.queue.items() == original && player.current == last && player.queue.index() == 1 &&
              player.status == QStringLiteral("队列已播放完"),
          "natural sequential completion after shuffle stops at the original queue tail");
    check(player.queue.orderBeforeShuffle().isEmpty(),
          "natural completion after shuffle leaves no leftover original-order state");

    player.setMode("shuffle");
    player.play(last, original);
    player.setMode("all");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.mode == "all" && player.queue.items() == original && player.current == first &&
              player.queue.index() == 0,
          "natural list repeat after shuffle wraps to the original first song");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.mode == "all" && player.current == last && player.queue.index() == 1,
          "natural list repeat advances to the next song without changing modes");

    player.play(last, original);
    player.setMode("one");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.mode == "one" && player.current == last && player.queue.index() == 1,
          "natural single-track repeat keeps the current song");

    player.setMode("shuffle");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.mode == "shuffle" && player.queue.items() == shuffled && player.current == first &&
              player.queue.index() == 1,
          "natural shuffle completion advances through the visible shuffled queue");

    const auto removed = localSong("removed");
    const auto playNext = localSong("play-next");
    player.play(last, QJsonArray{first, last, removed});
    player.loadQueue({}, QJsonArray{first, last, removed});
    check(player.enqueue(playNext, true) && player.queue.remove(player.queue.indexOf(removed)),
          "queue fixture edits the shuffled queue");
    const auto saved = player.sessionState();
    const auto savedOrder = player.queue.items();
    player.restoreSessionState(saved);
    check(player.mode == "shuffle" && player.current == last && player.queue.items() == savedOrder,
          "session restores the current track and the current shuffle order");
    player.setMode("all");
    check(player.queue.items() == QJsonArray{first, last, playNext} && player.queue.index() == 1,
          "leaving shuffle after restore preserves play-next and removal in the original order");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.current == playNext && player.mode == "all", "list repeat honors an explicit play-next");

    auto legacy = saved;
    legacy.remove("queueOrderBeforeShuffle");
    player.restoreSessionState(legacy);
    player.setMode("off");
    check(player.queue.items() == savedOrder && player.current == last,
          "legacy sessions without the original order retain their saved queue");

    // 用户可以将正在播放的歌曲再次排到下一首。两行的歌曲身份相同，队列位置不同。
    player.play(first, original);
    check(player.enqueue(first, true), "queue the current track again");
    const QJsonArray twice{first, first, last};
    player.setMode("shuffle");
    check(player.queue.size() == 3 && player.queue.current() == first && player.queue.index() == 0,
          "shuffle keeps the queued copy of the playing song");
    player.setMode("off");
    check(player.queue.items() == twice, "leaving shuffle restores both occurrences");
    AudioPlayerRegression::finishTrack(host, player);
    check(player.current == first && player.queue.index() == 1,
          "natural completion advances to the second occurrence of the same song");
    player.setMode("shuffle");
    const auto repeatedSession = player.sessionState();
    player.restoreSessionState(repeatedSession);
    player.setMode("off");
    check(player.queue.items() == twice && player.queue.index() == 1,
          "restoring a shuffled session keeps the second occurrence selected after unshuffle");
    player.setPaused(false);
    AudioPlayerRegression::finishTrack(host, player);
    check(player.current == last && player.queue.index() == 2,
          "playback continues past the restored copy without an extra repeat");
    player.stop();
}

void checkRepeatedQueueEntries(MusicApi &api, const auto &check) {
    PlaybackQueue queue(&api);
    const auto a = song("a");
    const auto b = song("b");
    const auto c = song("c");
    const QJsonArray repeated{a, a, b, c};
    // 系统队列已从第一个 A 跨过 B 到第二个 A，Qt 只看到了最后一次通知。
    queue.restore({a, b, a, c}, 0, false);
    const int adopted = queue.nativePlaybackIndex("a", "off", 2);
    queue.select(adopted);
    check(adopted == 2 && queue.at(queue.nextIndex("off")) == c,
          "native queue catches up to the actual copy after skipping a poll");
    check(queue.nativePlaybackIndex("c", "off", 1) == 3 &&
              queue.nativePlaybackIndex("b", "off", 99) == 1 &&
              queue.nativePlaybackIndex("missing", "off", 0) == -1,
          "stale native positions must match the expected track");
    queue.restore(repeated, 0, false);
    check(queue.nativePlaybackIndex("a", "off", -1) == 1, "legacy native state advances adjacent copies");
    for (bool hydrate : {false, true}) {
        queue.restore(repeated, 1, hydrate);
        check(queue.items() == repeated && queue.index() == 1 && queue.nextIndex("off") == 2,
              hydrate ? "hydrated restore keeps repeated rows and saved index"
                      : "snapshot restore keeps repeated rows and saved index");
    }
    queue.replace({a, b, c}, a);
    queue.enqueue(a, true);
    queue.select(1);
    queue.setShuffle(true);
    queue.setShuffle(false);
    check(queue.items() == repeated && queue.index() == 1,
          "shuffle round trip retains the playing occurrence, even when it was not the first");

    queue.setShuffle(true, false);
    queue.restore({b, a, a, c}, 2, true, {}, false, {"alpha:a", "alpha:a", "alpha:b", "alpha:c"});
    queue.setShuffle(false);
    check(queue.items() == repeated && queue.index() == 1,
          "legacy shuffle orders with repeated string keys match occurrences in order");
    queue.restore({a, b, a, c}, 2, false);
    queue.setShuffle(true);
    check(queue.enqueue(c, true), "insert after the second occurrence while shuffled");
    queue.setShuffle(false);
    check(queue.items() == QJsonArray{a, b, a, c} && queue.index() == 2,
          "play-next while shuffled is relative to the selected occurrence");
    queue.setShuffle(true);
    const int earlier = queue.indexOfId("b");
    check(earlier > 0 && queue.remove(earlier), "remove an upcoming track from a shuffled queue");
    queue.setShuffle(false);
    check(queue.items() == QJsonArray{a, a, c} && queue.index() == 1,
          "removing a shuffled row keeps the selected duplicate in place");

    // 同曲两行带不同的元数据。拖动时交换它们，关闭随机后按原来的行恢复。
    auto other = a;
    other["title"] = "second copy";
    queue.setShuffle(true, false);
    queue.restore({b, a, other, c}, 0, false, {}, false, {"alpha:b", "alpha:a", "alpha:a", "alpha:c"});
    check(queue.moveUpcoming(2, 1) && queue.at(1) == other, "move queued copies independently");
    queue.select(1);
    queue.setShuffle(false);
    check(queue.items() == QJsonArray{b, a, other, c} && queue.index() == 2,
          "unshuffle restores the correct moved occurrence and metadata");

    // 目录本身仍按歌曲去重，显式入队的重复项必须经得住后续批次重新发布。
    queue.selectCollectionTrack("duplicates", {"a", "a", "b", "c"}, {a, b}, a, true);
    check(queue.isLoading() && queue.size() == 2 && queue.enqueue(a, true),
          "collection deduplication is separate from adding the current song again");
    queue.select(1);
    check(waitFor([&] { return !queue.isLoading(); }) && queue.size() == 4 && queue.index() == 1 &&
              queue.at(0) == a && queue.at(1) == a && queue.at(2) == b && queue.at(3)["id"] == "c",
          "metadata completion preserves an inserted copy and the selected occurrence");
    queue.setShuffle(true);
    queue.selectCollectionTrack("batch", {"a", "b", "c"}, {a, b}, a, true);
    check(queue.isLoading() && queue.enqueueNext({a, b}), "insert the current song in a pending batch");
    check(waitFor([&] { return !queue.isLoading(); }) && queue.size() == 4 && queue.index() == 0 &&
              queue.at(1) == a && queue.at(2) == b && queue.at(3)["id"] == "c",
          "deferred shuffle keeps the current song in the explicitly inserted batch");
    queue.setShuffle(false);
    queue.selectCollectionTrack("remove-copy", {"a", "b", "c"}, {a, b}, a, true);
    check(queue.isLoading() && queue.enqueue(a) && queue.remove(2), "remove a pending copy from the tail");
    check(waitFor([&] { return !queue.isLoading(); }) && queue.index() == 0 && queue.size() == 3 &&
              queue.current() == a && queue.at(1) == b && queue.at(2)["id"] == "c",
          "removing a pending copy leaves the original occurrence intact");
    auto deferred = c;
    deferred["deferred"] = true;
    queue.restore({deferred, a, a, b}, 2, true);
    check(waitFor([&] { return !queue.isLoading(); }) && queue.size() == 4 && queue.index() == 2 &&
              queue.at(0)["id"] == "c" && queue.at(1) == a && queue.at(2) == a && queue.at(3) == b,
          "resolving an earlier deferred row keeps the second copy selected");
    auto deferredCopy = a;
    deferredCopy["deferred"] = true;
    queue.restore({deferredCopy, b, a, c}, 2, true);
    check(!queue.isLoading() && queue.items() == QJsonArray{a, b, a, c} && queue.index() == 2,
          "a deferred copy resolved from the saved song does not steal the selected row");
}

void checkPlaybackRecovery(const QString &path, const auto &check) {
    Host host(path, true);
    MusicApi api(&host);
    api.provider = "alpha";
    host.offline = false;
    MusicPlayer player(&host, &api);
    int requests = 0;
    bool requestedOnRetry = true;
    host.fixture = [&](const QString &route, const QJsonObject &) {
        if (!route.endsWith("/playback")) {
            return QJsonObject{{"body", QJsonObject{{"code", 500}}}};
        }
        if (++requests == 1) {
            return QJsonObject{{"body", QJsonObject{{"code", 502}, {"retryable", true}, {"retryAfterMs", 600}}}};
        }
        requestedOnRetry = player.playbackSnapshot()["preparingPlayback"].toBool();
        return QJsonObject{{"body", QJsonObject{{"code", 502}, {"retryable", false}}}};
    };

    player.play(song("provider-recovery"));
    check(waitFor([&] { return player.status.startsWith(QStringLiteral("正在恢复播放")); }),
          "a retryable provider failure schedules recovery");
    player.setPaused(true);
    check(waitFor([&] { return player.failed; }, 3000) && requests == 2 && !requestedOnRetry,
          "pausing during provider backoff leaves the retry paused");
    player.stop();

    QByteArray response;
    QTcpServer server;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                socket->readAll();
                socket->write(response);
                socket->disconnectFromHost();
            });
        }
    });
    const bool listening = server.listen(QHostAddress::LocalHost);
    check(listening, "local media error fixture starts");
    if (!listening) {
        return;
    }
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/track.wav").arg(server.serverPort()));
    const auto hasError = [&] { return !host.mediaState()["error"].toString().isEmpty(); };
    response = "HTTP/1.1 502 Bad Gateway\r\nRetry-After: 1\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    player.current = song("stream-recovery");
    check(AudioPlayerRegression::startFixtureStream(host, url) && waitFor(hasError),
          "the first uncached media request can fail before playback starts");
    const auto error = host.mediaState();
    check(error["recoverable"].toBool() && error["requested"].toBool() && error["retryAfterMs"].toInt() == 1000,
          "a first-response 502 preserves play intent and exports Retry-After");
    const int previousRequests = requests;
    QElapsedTimer retryClock;
    retryClock.start();
    player.tick(0, true);
    check(player.loading && !player.failed && requests == previousRequests,
          "a media failure schedules the shared recovery timer");
    check(waitFor([&] { return player.failed; }, 3500) && requests == previousRequests + 1 &&
              retryClock.elapsed() >= 1000 && requestedOnRetry,
          "stream recovery respects Retry-After and resumes the requested track");
    player.stop();

#ifdef Q_OS_WIN
    check(AudioPlayerRegression::startWindowsFixtureStream(host, url) && waitFor([&] {
              AudioPlayerRegression::pollWindowsFixture(host);
              return hasError();
          }),
          "the Windows transition player exposes the failed stream");
    const auto nativeError = host.mediaState();
    check(nativeError["recoverable"].toBool() && nativeError["requested"].toBool() &&
              nativeError["retryAfterMs"].toInt() == 1000,
          "the Windows transition player forwards the underlying Retry-After");
    player.stop();
#endif

    const auto retryAt = QDateTime::currentDateTimeUtc().addSecs(10).toString(Qt::RFC2822Date).chopped(5);
    response = "HTTP/1.1 503 Service Unavailable\r\nRetry-After: " + retryAt.toLatin1() +
               "GMT\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    check(AudioPlayerRegression::startFixtureStream(host, url, true) && waitFor(hasError),
          "a cached stream leaves 503 with Retry-After to the player");
    const auto cachedError = host.mediaState();
    check(cachedError["recoverable"].toBool() && cachedError["retryAfterMs"].toInt() > 0,
          "a cached stream exports a Retry-After date as a delay");
    player.stop();

    response = "HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    check(AudioPlayerRegression::startFixtureStream(host, url) && waitFor(hasError) &&
              !host.mediaState()["recoverable"].toBool() && !host.mediaState()["requested"].toBool() &&
              host.mediaState()["retryAfterMs"].toInt() == 0,
          "a permanent HTTP error clears play intent and the previous Retry-After");
    player.stop();

    // 已起播后中途遇到 403（临时签名 URL 过期）必须允许上层重新取址恢复。
    player.current = song("expired-url-recovery");
    player.queue.replace(QJsonArray{player.current, song("next-online")});
    player.queue.select(0);
    check(AudioPlayerRegression::startMidPlaybackExpiredFixture(host, url, 12000),
          "online playback starts before a mismatched local request");
    const auto onlineSession = player.sessionState();
    auto local = song("wrong-provider");
    local["provider"] = "local";
    player.play(local, QJsonArray{local});
    check(!player.failed && host.mediaState()["requested"].toBool() &&
              player.status == LocalPlaybackAccess::message(LocalPlaybackAccess::Issue::ProviderMismatch),
          "a mismatched local request reports the issue without stopping online playback");
    check(player.sessionState() == onlineSession,
          "a rejected local queue leaves the online track and saved queue intact");
    check(waitFor([&] { return AudioPlayerRegression::streamHttpStatus(host) == 403; }) &&
              waitFor(hasError, 5500),
          "a mid-playback 403 surfaces a stalled media failure");
    const auto expiredError = host.mediaState();
    check(expiredError["recoverable"].toBool() && expiredError["requested"].toBool() &&
              expiredError["retryAfterMs"].toInt() == 0,
          "a mid-playback 403 stays recoverable so the player can refresh the signed URL");
    const int beforeExpiredRetry = requests;
    player.tick(0, true);
    check(player.loading && !player.failed &&
              waitFor([&] { return player.failed; }, 3000) && requests == beforeExpiredRetry + 1,
          "mid-playback 403 triggers a fresh provider playback request");
    player.stop();

    // 非签名过期的 4xx（如 404）即使已起播也不应触发重连。
    response = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    check(AudioPlayerRegression::startMidPlaybackExpiredFixture(host, url, 12000) &&
              waitFor([&] { return AudioPlayerRegression::streamHttpStatus(host) == 404; }) &&
              waitFor(hasError, 5500) && !host.mediaState()["recoverable"].toBool(),
          "a mid-playback 404 remains non-recoverable");
    player.stop();
}

void checkOnlineLoadDiagnostics(const QString &path, const auto &check) {
    const QJsonObject descriptor{
        {"schemaVersion", 2},
        {"apiVersion", "2.1"},
        {"id", "alpha"},
        {"display", QJsonObject{{"name", "Alpha"}, {"label", "ALPHA"}}},
        {"capabilities", QJsonObject{{"playback", true}}},
        {"operations", QJsonObject{{"playback", true}}},
        {"media", QJsonObject{{"hosts", QJsonArray{"media.alpha.example"}},
                               {"allowHttp", false},
                               {"schemePolicy", "https"}}},
    };
    Host host(path, true);
    ProviderRegistry::instance().load(path, QJsonArray{QJsonObject{{"manifest", descriptor}}});
    host.offline = false;
    host.setProvider(QStringLiteral("alpha"));
    MusicApi api(&host);
    api.provider = QStringLiteral("alpha");
    MusicPlayer player(&host, &api);

    QString resolvedUrl;
    int playbackRequests = 0;
    host.fixture = [&](const QString &route, const QJsonObject &) {
        if (!route.endsWith(QStringLiteral("/playback"))) {
            return QJsonObject{{"body", QJsonObject{{"code", 500}}}};
        }
        ++playbackRequests;
        return QJsonObject{{"body",
                            QJsonObject{{"code", 200},
                                        {"value", QJsonObject{{"url", resolvedUrl},
                                                                    {"format", "mp3"},
                                                                    {"br", 320}}}}}};
    };

    auto settings = AppStorage::settings();
    const QVariant previousTransition = settings.value("panel/apple-smart-transition");
    settings.setValue("panel/apple-smart-transition", QStringLiteral("off"));
    settings.sync();

    const QString expectedSourceMessage = QStringLiteral("音频地址不受支持，请检查音源设置后重试");
    const auto rejected = [&](const QString &url, const QString &label, const char *reasonName) {
        resolvedUrl = url;
        const int before = playbackRequests;
        player.play(song(label));
        check(waitFor([&] { return player.failed; }, 3000) && playbackRequests == before + 1 &&
                  host.lastMediaLoadFailure() == MediaLoadFailure::SourceRejected &&
                  player.status == expectedSourceMessage && !player.status.contains("secret-249") &&
                  !player.status.contains("secret-250"),
              reasonName);
        player.tick(0, true);
        waitFor([&] { return playbackRequests != before + 1; }, 120);
        check(player.failed && playbackRequests == before + 1,
              "a rejected online source stays failed without an automatic retry");
        player.stop();
    };
    rejected(QStringLiteral("http://media.alpha.example/private/track.mp3?token=secret-249"),
             QStringLiteral("online-scheme-reject"),
             "an HTTP online source is rejected by its registered scheme policy");
    rejected(QStringLiteral("https://untrusted.alpha.example/private/track.mp3?token=secret-250"),
             QStringLiteral("online-host-reject"),
             "an untrusted online host is rejected without exposing its query parameters");

    resolvedUrl = QStringLiteral("https://media.alpha.example/private/track.mp3?token=secret-251");
    int before = playbackRequests;
    player.play(song("online-trusted-normal"));
    check(waitFor([&] { return !player.loading && playbackRequests == before + 1; }, 3000) &&
              !player.failed && player.status.startsWith(QStringLiteral("正在播放：")) &&
              host.lastMediaLoadFailure() == MediaLoadFailure::None,
          "a trusted HTTPS online source keeps the normal load path");
    player.stop();

#if defined(Q_OS_MACOS) || defined(Q_OS_IOS) || defined(Q_OS_WIN)
    AudioPlayerRegression::failNativePlaybackOpens(host);
    settings.setValue("panel/apple-smart-transition", QStringLiteral("on"));
    settings.sync();
    resolvedUrl = QStringLiteral("https://media.alpha.example/track.mp3?token=secret-native-249");
    before = playbackRequests;
    player.play(song("online-native-open-failure"));
    const QString nativeMessage = QStringLiteral("播放组件启动失败，请重试");
    check(waitFor([&] { return player.failed; }, 3000) && playbackRequests == before + 1 &&
              host.lastMediaLoadFailure() == MediaLoadFailure::NativeBackendOpenFailed &&
              mediaLoadFailureRecoverable(MediaLoadFailure::NativeBackendOpenFailed) &&
              player.status == nativeMessage && !player.status.contains("secret-native-249"),
          "a synchronous native playback open failure reports a recoverable diagnostic");
    player.tick(0, true);
    waitFor([&] { return playbackRequests != before + 1; }, 120);
    check(player.failed && playbackRequests == before + 1,
          "a native open failure does not retry before the user asks");
    player.toggle();
    check(waitFor([&] { return playbackRequests == before + 2 && player.failed; }, 3000) &&
              host.lastMediaLoadFailure() == MediaLoadFailure::NativeBackendOpenFailed &&
              player.status == nativeMessage,
          "the user can retry an online track after a native playback open failure");
    player.stop();
#endif

    if (previousTransition.isValid()) {
        settings.setValue("panel/apple-smart-transition", previousTransition);
    } else {
        settings.remove("panel/apple-smart-transition");
    }
    settings.sync();
}

void checkLocalPlaybackDiagnostics(const QString &path, const auto &check) {
    const auto readablePath = path + "/local-diagnostics-readable.wav";
    if (!check(TransitionTestTrack::writePulseTrack(readablePath, 120),
               "local diagnostics fixture writes playable audio")) {
        return;
    }
    const auto inaccessiblePath = path + "/local-diagnostics-directory.wav";
    if (!check(QDir().mkdir(inaccessiblePath), "local diagnostics fixture creates a non-file source")) {
        return;
    }
    Host host(path, true);
    int providerRequests = 0;
    host.fixture = [&](const QString &, const QJsonObject &) {
        ++providerRequests;
        return QJsonObject{{"body", QJsonObject{{"code", 500}}}};
    };
    MusicApi api(&host);
    api.provider = "local";
    MusicPlayer player(&host, &api);
    const auto localTrack = [](const QString &url) {
        auto track = song("private-local-file-name");
        track["provider"] = "local";
        track["title"] = QStringLiteral("不应进入遥测的本地歌名");
        track["url"] = url;
        return track;
    };

    QSet<QString> failureReasons;
    for (const auto issue :
         {LocalPlaybackAccess::Issue::ProviderMismatch, LocalPlaybackAccess::Issue::InvalidSourceUrl,
          LocalPlaybackAccess::Issue::Missing, LocalPlaybackAccess::Issue::Unreadable}) {
        const auto details = LocalPlaybackAccess::failureDetails(issue);
        failureReasons.insert(details["failureReason"].toString());
        check(!LocalPlaybackAccess::message(issue).isEmpty() &&
                  LocalPlaybackAccess::telemetryCode(details) == details["failureReason"].toString() &&
                  details["failureReason"].toString() != QStringLiteral("unknown") &&
                  details["localSource"].toBool() && details.keys().size() == 2,
              "every local access issue has a distinct safe telemetry reason and actionable message");
    }
    check(failureReasons.size() == 4, "local access issues never collapse into the same telemetry reason");
    check(LocalPlaybackAccess::telemetryCode(QJsonObject{{"path", "C:/private/file.flac"}}) ==
              QStringLiteral("local_file_unreadable"),
          "local access telemetry falls back safely when diagnostic details are missing");

    const auto readable = localTrack(QUrl::fromLocalFile(readablePath).toString());
    player.play(readable);
    check(!player.failed && !player.loading && player.status.startsWith(QStringLiteral("正在播放本地文件：")),
          "a readable local source still plays normally");
    player.stop();

    player.play(localTrack(QUrl::fromLocalFile(path + "/local-missing-secret.flac").toString()));
    check(player.failed && !player.loading &&
              player.status == QStringLiteral("本地音频文件不存在，请检查文件位置或重新扫描"),
          "a missing local source reports its own actionable failure");
    check(!player.status.contains(QStringLiteral("local-missing-secret")) && providerRequests == 0,
          "a missing local source exposes no private path and never requests online recovery");
    player.stop();

    player.play(localTrack(QStringLiteral("https://private.invalid/token-secret.flac")));
    check(player.failed && !player.loading &&
              player.status == QStringLiteral("本地曲目的音频地址无效，请重新扫描音乐库"),
          "a non-local URL in a local track reports invalid source instead of an unreadable file");
    check(!player.status.contains(QStringLiteral("private.invalid")) && providerRequests == 0,
          "an invalid local source exposes no URL and never requests online recovery");
    player.stop();

    player.play(localTrack(QUrl::fromLocalFile(inaccessiblePath).toString()));
    check(player.failed && !player.loading &&
              player.status == QStringLiteral("本地音频文件无法读取，请检查访问权限或重新扫描"),
          "an unreadable non-file local source reports an access failure");
    check(!player.status.contains(QStringLiteral("local-diagnostics-directory")) && providerRequests == 0,
          "an unreadable local source exposes no private path and never requests online recovery");
    player.stop();

    api.provider = "alpha";
    player.play(readable);
    check(player.failed && !player.loading &&
              player.status == QStringLiteral("当前音源不是本地音乐，请先切换到本地音乐后重试"),
          "a provider mismatch is reported instead of silently ignoring a local track");
    check(!player.status.contains(QStringLiteral("local-diagnostics-readable")) && providerRequests == 0,
          "a provider mismatch exposes no private path and never requests online recovery");
    player.stop();
    api.provider = "local";
    player.play(readable);
    check(!player.failed && !player.loading && player.status.startsWith(QStringLiteral("正在播放本地文件：")),
          "returning to the local provider restores local playback after a mismatch");
    player.stop();
}
} // namespace

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication application(argc, argv);
    int testCount = 0;
    bool passed = true;
    const auto check = [&](bool value, const char *name) {
        ++testCount;
        if (!value) {
            qCritical() << "Playback queue test failed:" << name;
            passed = false;
        }
        return value;
    };

    // 取址失败的可见重连策略（社区反馈：502/ETIMEDOUT 会直接停播）：
    // 可重试就重连，登录过期/离线/本地曲目/超上限不重连；这套以前只在 Windows 生效。
    {
        auto remote = song("recover");
        check(MusicPlayer::shouldRecoverProviderFailure(true, false, false, remote, 0),
              "a retryable provider failure asks for a reconnect");
        check(!MusicPlayer::shouldRecoverProviderFailure(false, false, false, remote, 0),
              "a non-retryable provider failure does not reconnect");
        check(!MusicPlayer::shouldRecoverProviderFailure(true, true, false, remote, 0),
              "an expired login does not reconnect");
        check(!MusicPlayer::shouldRecoverProviderFailure(true, false, true, remote, 0),
              "offline playback does not reconnect");
        check(!MusicPlayer::shouldRecoverProviderFailure(true, false, false, remote, 6),
              "the reconnect attempts are capped");
        auto local = remote;
        local["provider"] = "local";
        check(!MusicPlayer::shouldRecoverProviderFailure(true, false, false, local, 0),
              "local tracks never reconnect through the provider");
        // 退避：250ms 起翻倍、封顶 4s，并带 ±20% 抖动（所以用区间断言）。
        const auto inBand = [](int value, int base) {
            return value >= base && value <= base + base / 5 + 1;
        };
        check(inBand(MusicPlayer::recoveryDelayMs(0), 250) && inBand(MusicPlayer::recoveryDelayMs(1), 500) &&
                  inBand(MusicPlayer::recoveryDelayMs(2), 1000) &&
                  inBand(MusicPlayer::recoveryDelayMs(3), 2000) &&
                  inBand(MusicPlayer::recoveryDelayMs(4), 4000) &&
                  inBand(MusicPlayer::recoveryDelayMs(9), 4000),
              "recovery backoff doubles from 250ms, jitters, and caps at 4s");
        check(MusicPlayer::recoveryDelayMs(0, 5000) >= 5000,
              "a server supplied retry-after wins over our own backoff");
        // 服务端给的等待上限 60s（再加 ±20% 抖动），离谱的值不能把延迟拉爆。
        check(MusicPlayer::recoveryDelayMs(0, 120000) <= 72000,
              "an absurd retry-after is clamped to 60s before jitter");
        // 退避状态不能盖过服务端要求的更长等待。
        check(MusicPlayer::recoveryDelayMs(5, 30000) >= 30000,
              "backoff state does not override a longer server supplied wait");
        // 风控预算：60 秒窗口内最多 8 次重连。
        const qint64 now = 1700000000000LL;
        check(MusicPlayer::recoveryBudgetAllows({}, now), "an empty recovery window is allowed");
        check(MusicPlayer::recoveryBudgetAllows({now - 2000, now - 1000}, now),
              "a few recent attempts are still within budget");
        check(!MusicPlayer::recoveryBudgetAllows({now - 100, now - 200, now - 300, now - 400, now - 500,
                                                  now - 600, now - 700, now - 800},
                                                 now),
              "the recovery budget stops after 8 attempts inside a minute");
        check(MusicPlayer::recoveryBudgetAllows({now - 70000, now - 65000, now - 61000}, now),
              "attempts older than the window do not count");
    }
    PlaybackQueue queue(nullptr);

    // 拖动只改本轮未播的顺序。取消、越界或跨过当前歌曲时不发布任何修改。
    {
        const QJsonArray original{song("1"), song("2"), song("3"), song("4"), song("5")};
        queue.replace(original, song("2"));
        int changed = 0;
        const auto connection = QObject::connect(&queue, &PlaybackQueue::changed, [&] { ++changed; });
        check(!queue.moveUpcoming(-1, 2) && !queue.moveUpcoming(2, 5) && !queue.moveUpcoming(0, 3) &&
                  !queue.moveUpcoming(1, 2) && !queue.moveUpcoming(3, 1) && !queue.moveUpcoming(2, 2) &&
                  !changed && queue.items() == original,
              "queue reorder rejects invalid moves and preserves playback history");
        check(queue.moveUpcoming(4, 2) && changed == 1 && queue.current() == song("2") &&
                  queue.index() == 1 && queue.at(queue.nextIndex("off")) == song("5") &&
                  queue.toJson() == QJsonArray{song("1"), song("2"), song("5"), song("3"), song("4")},
              "an upward move selects the new next track without changing the current one");
        check(queue.moveUpcoming(2, 4) && changed == 2 && queue.items() == original,
              "a downward move uses the final row as its destination");
        QObject::disconnect(connection);
        queue.setShuffle(true);
        const auto shuffled = queue.items();
        check(queue.moveUpcoming(1, 3) && queue.at(3) == shuffled.at(1) && queue.at(1) == shuffled.at(2),
              "queue reorder edits the visible shuffle round");
        queue.setShuffle(false);
        check(queue.items() == original && queue.index() == 1,
              "leaving shuffle restores the original order and playing index after a drag");
    }

    // 替换只接受完整歌曲，按身份去重并保持输入顺序。
    queue.replace(QJsonArray{song("1"), song("2"), song("1"), QJsonObject{{"kind", "playlist"}}, song("3")},
                  song("2"));
    check(queue.size() == 3 && queue.indexOfId("1") == 0 && queue.indexOfId("2") == 1 &&
              queue.indexOfId("3") == 2,
          "replace filters non-songs, dedupes and keeps order");
    check(queue.index() == 1, "replace selects the requested track");
    check(queue.toJson() == queue.items(), "serialized queue matches visible items");

    // 选中与追加：已有曲目切换到原位置，未知曲目追加到队尾。
    queue.selectTrack(song("3"));
    check(queue.index() == 2, "selectTrack finds an existing track");
    queue.selectTrack(song("4"));
    check(queue.size() == 4 && queue.index() == 3, "selectTrack appends an unknown track");

    // 入队插到当前项之后或队尾，并移动已有曲目而不是重复保留。
    queue.replace(QJsonArray{song("1"), song("2"), song("3")}, song("2"));
    check(queue.enqueue(song("4")) && queue.size() == 4 && queue.at(3)["id"] == "4" && queue.index() == 1,
          "enqueue appends without changing the current track");
    check(queue.enqueue(song("1"), true), "play-next accepts an existing track");
    check(queue.at(0)["id"] == "2" && queue.at(1)["id"] == "1" && queue.index() == 0,
          "play-next moves an existing track behind the current one and fixes the index");
    check(queue.enqueue(song("2")) && queue.size() == 5 && queue.at(4)["id"] == "2" && queue.index() == 0,
          "enqueue keeps the playing track when it is added again");

    // 跨当前索引移动多首歌曲，只发布一次队列快照；切出随机模式仍保留插入顺序。
    {
        PlaybackQueue batch(nullptr);
        batch.replace({song("1"), song("2"), song("3"), song("4")}, song("2"));
        batch.setShuffle(true);
        int updates = 0;
        QObject::connect(&batch, &PlaybackQueue::changed, [&updates] {
            ++updates;
        });
        const QJsonArray next{song("4"), song("1"), song("5")};
        check(batch.enqueueNext(next) && updates == 1 && batch.current() == song("2") &&
                  batch.at(1) == song("4") && batch.at(2) == song("1") && batch.at(3) == song("5"),
              "batch next publishes once in selection order");
        batch.setShuffle(false);
        const QJsonArray expected{song("2"), song("4"), song("1"), song("5"), song("3")};
        check(batch.items() == expected && batch.index() == 0, "batch next survives leaving shuffle");
        check(!batch.enqueueNext({song("6"), QJsonObject{}}) && batch.items() == expected,
              "invalid tracks cannot partially change the queue");
    }

    // 当前曲目不能被移除，移除前面的条目要同步索引。
    queue.replace(QJsonArray{song("1"), song("2"), song("3"), song("4")}, song("3"));
    check(!queue.remove(2), "the playing track cannot be removed");
    check(queue.remove(0) && queue.size() == 3 && queue.index() == 1 && queue.at(0)["id"] == "2",
          "removing an earlier track shifts the current index");
    check(!queue.remove(9), "out-of-range removal is ignored");

    // 清空待播只保留当前曲目。
    queue.clearUpcoming(song("3"));
    check(queue.size() == 1 && queue.at(0)["id"] == "3" && queue.index() == 0,
          "clear upcoming keeps only the current track");
    queue.clearUpcoming({});
    check(queue.isEmpty() && queue.index() == -1, "clear upcoming without a track empties the queue");

    // 切歌索引覆盖顺序、循环、单曲和随机的边界。
    queue.replace(QJsonArray{song("1"), song("2"), song("3")}, song("3"));
    check(queue.navigate(1, "off") == -1 && queue.index() == 2,
          "sequential playback stops after the last track");
    check(queue.navigate(1, "all") == 0 && queue.index() == 0, "list repeat wraps to the first track");
    check(queue.navigate(-1, "one") == 0 && queue.navigate(1, "one") == 0 && queue.index() == 0,
          "single repeat stays on the current track");
    check(queue.navigate(-1, "all") == 2 && queue.index() == 2,
          "previous from the first track wraps to the last");
    check(queue.navigate(-1, "off") == 1 && queue.index() == 1,
          "previous in sequential mode moves one track back");

    // 随机模式只在进入时打乱；预选、实际下一首与返回后的前进沿同一顺序。
    queue.replace(QJsonArray{song("1"), song("2"), song("3"), song("4"), song("5")}, song("2"));
    queue.setShuffle(true);
    const auto shuffled = queue.toJson();
    check(queue.index() == 0 && queue.current()["id"] == "2", "shuffle preserves the playing song");
    const auto upcoming = queue.at(queue.nextIndex("shuffle"));
    check(queue.nextIndex("shuffle") == 1 && queue.at(queue.nextIndex("shuffle")) == upcoming &&
              queue.toJson() == shuffled,
          "shuffle peek is stable and does not modify the queue");
    check(queue.navigate(1, "shuffle") == 1 && queue.current() == upcoming &&
              queue.navigate(-1, "shuffle") == 0 && queue.navigate(1, "shuffle") == 1 &&
              queue.current() == upcoming,
          "shuffle previous and next follow the same permutation");
    for (int index = 2; index < shuffled.size(); ++index) {
        check(queue.navigate(1, "shuffle") == index && queue.current() == shuffled.at(index).toObject(),
              "shuffle walks every song once");
    }
    check(queue.nextIndex("shuffle") == 0, "shuffle wraps along the same order");
    queue.restore(shuffled, 1, true, "collection-a");
    check(queue.toJson() == shuffled && queue.index() == 1 && queue.collectionKey() == "collection-a",
          "session restore keeps shuffled order and playback source");
    queue.enqueue(song("6"), true);
    check(queue.at(queue.nextIndex("shuffle"))["id"] == "6", "explicit play-next precedes shuffle order");
    queue.setShuffle(false);

    // 服务端快照同步顺序、索引与来源，不改写曲目内容。
    queue.syncSnapshot(QJsonArray{song("5"), song("6")}, 1, "collection-b");
    check(queue.size() == 2 && queue.index() == 1 && queue.at(1)["id"] == "6" &&
              queue.collectionKey() == "collection-b",
          "snapshot replaces order, index and playback source");
    const QJsonArray repeated{song("5"), song("5"), song("6"), song("7")};
    queue.syncSnapshot(repeated, 1, "collection-b", false, true);
    check(queue.items() == repeated && queue.index() == 1 && queue.current() == song("5") &&
              queue.isLoading() && !queue.moveUpcoming(2, 3),
          "a loading service snapshot preserves duplicate rows and blocks reordering");
    queue.syncSnapshot(repeated, 1, "collection-b");
    check(!queue.isLoading() && queue.moveUpcoming(2, 3) && queue.at(3) == song("6") &&
              queue.remove(2) && queue.at(2) == song("6") && queue.index() == 1,
          "completed snapshots allow edits at the original service row numbers");
    queue.clear();
    check(queue.isEmpty() && queue.index() == -1 && queue.collectionKey().isEmpty(),
          "clear empties the queue and drops its playback source");

    // 按 ID 顺序装载已加载曲目，保持当前歌曲身份。
    queue.replace(QJsonArray{song("1")}, song("1"));
    queue.load(QJsonArray{"3", "1", "2"}, QJsonArray{song("1"), song("2"), song("3")});
    check(queue.size() == 3 && queue.at(0)["id"] == "3" && queue.at(1)["id"] == "1" &&
              queue.at(2)["id"] == "2" && queue.index() == 1,
          "load orders known tracks by id list and keeps the current track");

    // 会话恢复使用完整曲目和存档索引。
    queue.restore(QJsonArray{song("1"), song("2")}, 1, false);
    check(queue.size() == 2 && queue.index() == 1 && queue.at(1)["id"] == "2" &&
              queue.collectionKey().isEmpty(),
          "restore keeps complete tracks, and old sessions have no playback source");

    // Issue #234：桌面重启的 hydrate 路径必须保留存档的随机顺序，并保留原顺序供关闭随机时复原。
    const QJsonArray shuffleOriginal{song("1"), song("2"), song("3"), song("4"), song("5")};
    const QJsonArray shuffleSaved{song("3"), song("5"), song("1"), song("4"), song("2")};
    const QJsonArray shuffleOrder{"alpha:1", "alpha:2", "alpha:3", "alpha:4", "alpha:5"};
    queue.replace(shuffleOriginal, song("1"));
    queue.setShuffle(true, false);
    queue.restore(shuffleSaved, 1, true, "collection-234", false, shuffleOrder);
    check(queue.items() == shuffleSaved,
          "hydrate restore keeps the saved shuffled order instead of the original playlist order");
    check(queue.index() == 1 && queue.current() == song("5"),
          "hydrate restore selects the saved shuffled track and index");
    check(queue.orderBeforeShuffle() == shuffleOrder,
          "hydrate restore keeps the original order for leaving shuffle");
    const int shuffledNext = queue.nextIndex("shuffle");
    const int shuffledAdvanced = queue.navigate(1, "shuffle");
    check(shuffledNext == 2 && shuffledAdvanced == 2 && queue.current() == song("1"),
          "hydrate restore advances next along the saved shuffled order");
    queue.setShuffle(false);
    check(queue.items() == shuffleOriginal && queue.index() == 0 && queue.current() == song("1") &&
              queue.orderBeforeShuffle().isEmpty(),
          "leaving shuffle after hydrate restore returns to the original order and track");

    // 非 hydrate（有播放连接）路径保持原行为；旧存档没有原顺序时也不得凭空复原顺序。
    queue.replace(shuffleOriginal, song("1"));
    queue.setShuffle(true, false);
    queue.restore(shuffleSaved, 1, false, "collection-234-connected", false, shuffleOrder);
    check(queue.items() == shuffleSaved && queue.index() == 1 && queue.current() == song("5") &&
              queue.collectionKey() == "collection-234-connected" && !queue.collectionTemporary(),
          "connected non-hydrate restore keeps the saved shuffled queue, track and source");
    check(queue.nextIndex("shuffle") == 2 && queue.navigate(1, "shuffle") == 2 && queue.current() == song("1"),
          "connected non-hydrate restore advances along the saved shuffle order");
    queue.setShuffle(false);
    check(queue.items() == shuffleOriginal && queue.index() == 0 && queue.current() == song("1"),
          "connected non-hydrate restore keeps original order when leaving shuffle");
    queue.setShuffle(true, false);
    queue.restore(shuffleSaved, 3, false, "collection-234-legacy");
    check(queue.items() == shuffleSaved && queue.index() == 3 && queue.current() == song("4") &&
              queue.orderBeforeShuffle().isEmpty(),
          "connected legacy restore without an original order keeps the saved queue");
    queue.setShuffle(false);
    check(queue.items() == shuffleSaved && queue.index() == 3 && queue.current() == song("4"),
          "leaving shuffle on a legacy restore without original order keeps the saved queue");

    // 播完清空队列留下的随机顺序状态不得污染后续队列。
    queue.replace(shuffleOriginal, song("1"));
    queue.setShuffle(true);
    queue.clearUpcoming(song("5"));
    check(queue.items() == QJsonArray{song("5")} && queue.index() == 0 && queue.orderBeforeShuffle().isEmpty(),
          "clearing upcoming after shuffle drops leftover original-order state");
    queue.replace(shuffleOriginal, song("1"));
    queue.setShuffle(true);
    queue.clear();
    check(queue.isEmpty() && queue.index() == -1 && queue.orderBeforeShuffle().isEmpty(),
          "clearing the shuffle queue drops leftover shuffle-order state");
    queue.setShuffle(false);

    QTemporaryDir directory;
    check(directory.isValid() && AppStorage::initializePortable(directory.path()).isEmpty(),
          "isolated queue fixture can create storage");
    if (!passed) {
        return 1;
    }
    Host host(directory.path(), true);
    checkNaturalPlaybackOrder(host, directory.path(), check);
    {
        MusicApi localApi(&host);
        localApi.provider = "local";
        MusicPlayer player(&host, &localApi);
        auto first = song("repeat-first");
        first["provider"] = "local";
        auto second = song("repeat-second");
        second["provider"] = "local";
        player.setMode("one");
        player.play(first, QJsonArray{first, second});
        player.next(1, false);
        check(player.current == second && player.mode == "one",
              "manual next advances while keeping single-track repeat");
        player.next(1, true);
        check(player.current == second, "natural completion still repeats the selected track");
        player.next(1, false);
        check(player.current == first, "manual next wraps from the end of a single-track repeat queue");
    }
    MusicApi api(&host);
    api.provider = "alpha";
    PlaybackQueue hydrated(&api);
    QVector<QJsonArray> batches;
    QSet<QString> requested;
    bool repeatedId = false;
    bool refuse = false;
    host.fixture = [&](const QString &route, const QJsonObject &parameters) {
        if (!route.endsWith("/songs")) {
            return QJsonObject{};
        }
        const auto ids = parameters["args"].toArray().first().toArray();
        batches.append(ids);
        if (refuse) {
            return QJsonObject{{"body", QJsonObject{{"code", 500}}}};
        }
        QJsonArray result;
        for (const auto &id : ids) {
            repeatedId |= requested.contains(id.toString());
            requested.insert(id.toString());
            auto value = song(id.toString());
            value["title"] = QString::number(batches.size());
            result.append(value);
        }
        return QJsonObject{{"body", QJsonObject{{"code", 200}, {"value", result}}}};
    };
    QJsonArray ids;
    for (int index = 1; index <= 205; ++index) {
        ids.append(QString::number(index));
    }
    const QJsonArray known{song("1"), song("2")};
    hydrated.selectCollectionTrack("collection-a", ids, known, song("1"), true);
    hydrated.selectCollectionTrack("collection-a", ids, known, song("2"));
    // 目录先补出原本排在第二批的曲目时，正在加载的队列也能立即选择它。
    hydrated.selectCollectionTrack("collection-a", ids, known, song("150"));
    check(hydrated.isLoading() && hydrated.current()["id"] == "150",
          "selection can change while one collection is loading");
    check(waitFor([&] { return !hydrated.isLoading(); }) && !repeatedId && batches.size() == 3 &&
              batches[0].size() == 100 && batches[1].size() == 100 && batches[2].size() == 2 &&
              !requested.contains("150") && hydrated.size() == 205 && hydrated.index() == 149,
          "rapid selection reuses all three batches and retains the latest logical track");
    hydrated.enqueue(song("play-next"), true);
    hydrated.selectCollectionTrack("collection-a", ids, known, song("2"));
    check(!hydrated.isLoading() && batches.size() == 3 && hydrated.size() == 206 &&
              hydrated.indexOfId("play-next") == 150 && hydrated.index() == 1,
          "completed collection keeps hydrated tracks and manual ordering");
    hydrated.setShuffle(true);
    const auto arrangement = hydrated.items();
    hydrated.selectCollectionTrack("collection-a", ids, known, song("1"));
    check(hydrated.items() == arrangement && hydrated.current()["id"] == "1",
          "same collection track switch does not reshuffle");
    hydrated.setShuffle(false);

    hydrated.selectCollectionTrack("collection-b", {"1", "206"}, known, song("1"));
    host.bumpEpoch();
    hydrated.selectCollectionTrack("collection-b", {"1", "206"}, known, song("1"));
    check(waitFor([&] { return !hydrated.isLoading(); }) && batches.size() == 5 &&
              hydrated.at(1)["id"] == "206" && hydrated.at(1)["title"] == "5",
          "changed account discards old metadata even with the same collection and order");
    hydrated.selectCollectionTrack("collection-b", {"206", "1"}, known, song("206"));
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.index() == 0 &&
              hydrated.at(0)["id"] == "206" && hydrated.at(1)["id"] == "1",
          "a changed list order opens a fresh collection queue");

    refuse = true;
    hydrated.selectCollectionTrack("failing-collection", {"1", "2", "207"}, known, song("1"));
    const bool failed = waitFor([&] { return !hydrated.isLoading(); });
    const auto requestsAfterError = batches.size();
    hydrated.selectCollectionTrack("failing-collection", {"1", "2", "207"}, known, song("2"));
    check(failed && !hydrated.isLoading() && batches.size() == requestsAfterError &&
              hydrated.current()["id"] == "2",
          "a deferred failure does not retry on track switches within the same collection");
    hydrated.selectCollectionTrack("failing-collection", {"1", "2", "207"}, known, song("2"), true);
    check(hydrated.isLoading(), "explicit play all can restart incomplete collection hydration");
    (void)waitFor([&] { return !hydrated.isLoading(); });

    refuse = false;
    hydrated.setShuffle(true);
    hydrated.selectCollectionTrack("shuffle-loading", {"3", "2", "4", "1"}, known, song("2"));
    check(hydrated.isLoading() && hydrated.enqueue(song("play-next"), true),
          "shuffle fixture inserts play-next during hydration");
    hydrated.setShuffle(false);
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.size() == 5 && hydrated.index() == 1 &&
              hydrated.at(0)["id"] == "3" && hydrated.current()["id"] == "2" &&
              hydrated.at(2)["id"] == "play-next" && hydrated.at(3)["id"] == "4" &&
              hydrated.at(4)["id"] == "1",
          "late hydration preserves the original order, current song and play-next after leaving shuffle");

    QJsonArray firstPage;
    for (int index = 1; index <= 100; ++index) {
        firstPage.append(song(QString::number(index)));
    }
    hydrated.setShuffle(true);
    hydrated.selectCollectionTrack("next-while-loading", ids, firstPage, song("1"), true);
    const QJsonArray nextBatch{song("150"), song("20"), song("next-new"), song("201")};
    check(hydrated.isLoading() && hydrated.enqueueNext(nextBatch) && hydrated.enqueue(song("next-first"), true),
          "play-next requests can include unresolved, loaded and new songs during shuffle hydration");
    const auto keptNext = [&] {
        return hydrated.current() == song("1") && hydrated.at(1) == song("next-first") &&
               hydrated.at(2) == nextBatch.at(0) && hydrated.at(3) == nextBatch.at(1) &&
               hydrated.at(4) == nextBatch.at(2) && hydrated.at(5) == nextBatch.at(3);
    };
    check(keptNext(), "play-next requests are ordered before hydration completes");
    check(!hydrated.moveUpcoming(2, 1) && keptNext(), "pending hydration cannot overwrite a manual move");
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.size() == 207 &&
              hydrated.orderBeforeShuffle().size() == 207 && keptNext(),
          "deferred shuffle must keep explicitly queued songs immediately after the current song");
    hydrated.setShuffle(false);
    check(keptNext() && hydrated.at(6) == song("2"), "unshuffle restores edited order after hydration");

    hydrated.setShuffle(true);
    hydrated.selectCollectionTrack("deferred-full-shuffle", ids, firstPage, song("1"), true);
    check(hydrated.isLoading() && hydrated.size() == 100 && hydrated.at(0)["id"] == "1" &&
              hydrated.at(1)["id"] == "2" && hydrated.orderBeforeShuffle().isEmpty(),
          "loading collection stays unshuffled until all tracks are hydrated");
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.size() == 205 && hydrated.index() == 0 &&
              hydrated.current()["id"] == "1" && hydrated.orderBeforeShuffle().size() == 205,
          "completed collection triggers a single full-queue shuffle");
    bool tailInHead = false;
    for (int row = 1; row < 100; ++row) {
        if (hydrated.at(row)["id"].toString().toInt() > 100) {
            tailInHead = true;
            break;
        }
    }
    check(tailInHead, "full-queue shuffle mixes tracks beyond 100 into the front of the queue");
    hydrated.setShuffle(false);
    bool restoredOrder = hydrated.size() == 205;
    for (int row = 0; row < 205 && restoredOrder; ++row) {
        restoredOrder = hydrated.at(row)["id"].toString() == QString::number(row + 1);
    }
    check(restoredOrder, "leaving shuffle after deferred shuffle restores the original full order");

    // Issue #234 回归：随机在整批加载完成后只打乱一次，之后切换曲目不重复打乱。
    hydrated.setShuffle(true);
    hydrated.selectCollectionTrack("shuffle-after-hydration", ids, firstPage, song("1"), true);
    check(hydrated.isLoading() && hydrated.size() == 100 && hydrated.orderBeforeShuffle().isEmpty(),
          "hydrate regression: a shuffled collection stays unshuffled until all tracks are loaded");
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.size() == 205 && hydrated.index() == 0 &&
              hydrated.current()["id"] == "1" && hydrated.at(0)["id"] == "1" &&
              hydrated.orderBeforeShuffle().size() == 205,
          "hydrate regression: completed collection hydration performs one full-queue shuffle");
    const QJsonArray loadOnceItems = hydrated.items();
    const QJsonArray loadOnceOrder = hydrated.orderBeforeShuffle();
    hydrated.selectCollectionTrack("shuffle-after-hydration", ids, firstPage, song("2"));
    check(!hydrated.isLoading() && hydrated.current()["id"] == "2" && hydrated.items() == loadOnceItems &&
              hydrated.orderBeforeShuffle() == loadOnceOrder,
          "hydrate regression: selecting another track after shuffle keeps the queue and original order");
    hydrated.setShuffle(false);

    hydrated.selectCollectionTrack("mid-load-shuffle", ids, firstPage, song("1"), true);
    check(hydrated.isLoading(), "mid-load shuffle starts with loading collection");
    hydrated.setShuffle(true);
    check(hydrated.isLoading() && hydrated.at(1)["id"] == "2" && hydrated.orderBeforeShuffle().isEmpty(),
          "enabling shuffle mid-load defers until hydration completes");
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.size() == 205 &&
              hydrated.orderBeforeShuffle().size() == 205 && hydrated.current()["id"] == "1",
          "mid-load shuffle runs across the full queue once hydration finishes");
    hydrated.setShuffle(false);

    refuse = true;
    hydrated.setShuffle(true);
    hydrated.selectCollectionTrack("shuffle-failing", {"1", "2", "3", "207"},
                                   {song("1"), song("2"), song("3")}, song("2"));
    check(waitFor([&] { return !hydrated.isLoading(); }) && hydrated.size() == 3 &&
              hydrated.at(0)["id"] == "1" && hydrated.at(1)["id"] == "2" && hydrated.at(2)["id"] == "3" &&
              hydrated.orderBeforeShuffle().isEmpty(),
          "failed hydration does not shuffle a partial queue");
    refuse = false;
    hydrated.setShuffle(false);

    checkRepeatedQueueEntries(api, check);
    checkPlaybackRecovery(directory.path(), check);
    checkLocalPlaybackDiagnostics(directory.path(), check);
    checkOnlineLoadDiagnostics(directory.path(), check);

    qInfo() << "Playback queue core tests:" << testCount << (passed ? "passed" : "FAILED");
    return passed ? 0 : 1;
}
