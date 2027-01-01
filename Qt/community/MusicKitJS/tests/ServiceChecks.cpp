#include "AppStorage.h"
#include "AppleImportSession.h"
#include "../../../tests/apple-music/CacheProbe.h"
#include "../../../tests/apple-music/HudProbe.h"
#include "Glyphs.h"
#include "NativeHud.h"
#include "MusicLibrary.h"
#include "MusicDiscover.h"
#include "LyricPronunciation.h"
#include "MusicProviders.h"
#include "PlaybackService.h"
#include "ProviderRegistry.h"
#include "SettingsSchema.h"
#include "WebMusic.h"
#include "WebMusicDiagnostics.h"
#include "SongFixture.h"
#include "PlaybackCapabilities.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>
#include <algorithm>

namespace {
bool hasLabel(const NativeHud &hud, const QString &label) {
    return std::any_of(hud.commands.cbegin(), hud.commands.cend(), [&](const auto &value) {
        const auto command = value.toArray();
        return command.at(0) == "text" && command.at(1) == label;
    });
}

bool until(const std::function<bool()> &condition) {
    return QTest::qWaitFor(condition, 5000);
}

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        if (!(expression)) {                                                                                 \
            qCritical() << "check failed" << __LINE__ << #expression;                                        \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

QJsonObject request(WebMusic &service, const QString &operation, const QJsonArray &arguments = {}) {
    QJsonObject result;
    service.request(operation, arguments, [&](QJsonObject reply, QString error) {
        result = reply["body"].toObject();
        if (!error.isEmpty()) {
            result["error"] = error;
        }
    });
    if (!until([&] { return !result.isEmpty(); })) {
        qFatal("WebMusic timeout");
    }
    return result;
}

int checkTransport() {
    int changes = 0;
    WebMusic service(WebMusic::executable(), "invalid", [&] { ++changes; });
    CHECK(request(service, "account")["code"] == 401);
    CHECK(request(service, "playback", {"101"})["code"] == 401);
    CHECK(request(service, "importTracks", {"cloud", QJsonObject{}})["code"] == 401);
    CHECK(request(service, "control", {"resume"})["code"] == 503);
    CHECK(request(service, "search", {QString(1024 * 1024, 'x')})["code"] == 503);
    CHECK(request(service, "search", {"jazz"})["code"] == 200);
    CHECK(!service.authorized());
    int cancellations = 0;
    service.request("loginBegin", {}, [&](QJsonObject reply, QString) {
        if (reply["body"].toObject()["code"] == 503) {
            ++cancellations;
        }
    });
    service.cancelLogin();
    CHECK(cancellations == 1 && !service.authorized());
    CHECK(request(service, "loginBegin")["code"] == 200 && !service.authorized());
    const auto identity = request(service, "account")["value"].toObject();
    CHECK(!QUuid(identity["uid"].toString()).isNull() && service.authorized());
    const auto waiting = request(service, "search", {"unverified"});
    CHECK(!service.authorized() && waiting["code"] == 503 && !waiting["authExpired"].toBool());
    CHECK(service.verifiedProfile().isEmpty());
    const auto blocked = request(service, "likedSongs");
    CHECK(blocked["code"] == 503 && !blocked["authExpired"].toBool());
    CHECK(request(service, "account")["value"].toObject()["uid"] == identity["uid"]);
    CHECK(service.authorized());
    CHECK(request(service, "importTracks", {"cloud", QJsonObject{}})["value"] == true);
    const auto rejected = request(service, "importTracks", {"append", QJsonObject{}});
    CHECK(rejected["status"] == 422 && rejected["rejected"] == true && service.authorized());
    const auto denied = request(service, "importTracks", {"favorite", QJsonObject{{"id", "403"}}});
    CHECK(denied["status"] == 403 && !denied["authExpired"].toBool() && service.authorized());
    const auto expired = request(service, "importTracks", {"favorite", QJsonObject{{"id", "401"}}});
    CHECK(expired["status"] == 401 && !expired["authExpired"].toBool() && service.authorized());
    const auto subscription =
        request(service, "importTracks", {"library", QJsonObject{{"ids", QJsonArray{"101"}}}});
    CHECK(subscription["status"] == 403 && !subscription["rejected"].toBool() && service.authorized());
    const auto blockedRead =
        request(service, "detail",
                {QJsonObject{{"kind", "playlist"}, {"id", "library-p.denied"}, {"libraryId", "p.denied"}}});
    CHECK(blockedRead["status"] == 403 && !blockedRead.contains("rejected") && service.authorized());
    const auto large = [&](QString suffix) {
        return request(service, "detail",
                       {QJsonObject{{"kind", "playlist"},
                                    {"id", "library-large" + suffix},
                                    {"libraryId", "large" + suffix}}});
    };
    CHECK(large("-bad")["code"] == 503);
    const auto complete = large("")["value"].toArray();
    const auto tracks = complete.at(1).toArray();
    CHECK(complete.size() == 3 && complete.at(0).toObject()["provider"] == WebMusic::Id);
    CHECK(complete.at(0).toObject()["key"] == "apple.web:playlist:library-large");
    CHECK(tracks.at(50).toObject()["provider"] == WebMusic::Id &&
          tracks.at(50).toObject()["key"] == "apple.web:song:51");
    CHECK(tracks.size() == 1800 && tracks.at(50).toObject()["id"] == "51");
    CHECK(tracks.last().toObject()["title"].toString() == QString(240, QChar(0x6D4B)));
    CHECK(complete.at(2).toArray().size() == 1800 && complete.at(2).toArray().last() == "1800");
    const auto tokenExpired = request(service, "search", {"token"});
    CHECK(tokenExpired["code"] == 503 && tokenExpired["status"] == 401 &&
          !tokenExpired["authExpired"].toBool() && service.authorized());
    CHECK(request(service, "mutate", {"/unsupported"})["code"] != 200);
    const auto pending = request(service, "mutate", {"/like", QJsonObject{{"id", "999"}, {"like", true}}});
    CHECK(pending["verification"] == "unconfirmed" && pending["retryable"] == false &&
          pending["writeAttempted"] == true);
    const auto limited = request(service, "likedState", {QJsonValue(QJsonArray{"429"})});
    CHECK(limited["status"] == 429 && !limited.contains("rejected") && service.authorized());
    CHECK(request(service, "playback", {"4711", 0, true, .8})["code"] == 200);
    service.control("seek", 3210);
    service.control("volume", .4);
    CHECK(until([&] { return service.state()["volume"].toDouble() == .4; }));
    CHECK(request(service, "search", {"renew-paused"})["code"] == 200);
    CHECK(until([&] { return service.state()["duration"] == 120001; }));
    CHECK(!service.state()["playing"].toBool() && !service.state()["requested"].toBool() &&
          service.state()["position"] == 3210 && service.state()["volume"].toDouble() == .4);
    CHECK(request(service, "search", {"stale-renew"})["code"] == 200);
    CHECK(request(service, "account", {})["code"] == 200 && service.state()["duration"] == 120001);
    // 新页面已开始装载，Qt 收到换签帧前用户修改了音量、位置和播放意图。
    CHECK(request(service, "search", {"hold-controls"})["code"] == 200);
    service.control("seek", 3456);
    service.control("volume", .8);
    service.control("manual-resume");
    service.control("manual-pause");
    service.control("seek", 4800);
    service.control("volume", .35);
    service.control("manual-resume");
    CHECK(request(service, "search", {"renew-with-controls"})["code"] == 200);
    CHECK(until([&] { return service.state()["duration"] == 120000; }));
    CHECK(service.state()["playing"].toBool() && service.state()["position"] == 4800 &&
          service.state()["volume"].toDouble() == .35);
    service.control("manual-pause");
    CHECK(until([&] { return !service.state()["playing"].toBool(); }));
    service.control("manual-resume");
    CHECK(until([&] { return service.state()["playing"].toBool(); }));
    int stale = 0;
    service.request("playback", {"999"}, [&](QJsonObject reply, QString) {
        if (reply["body"].toObject()["code"] == 503) {
            ++stale;
        }
    });
    CHECK(request(service, "playback", {"101", 2500, false, .6})["code"] == 200);
    CHECK(stale == 1 && service.state()["position"] == 2500 && service.state()["playing"].toBool());
    CHECK(service.state()["volume"].toDouble() == .6 && service.state()["ended"].toInt() == 0);
    service.control("manual-pause");
    CHECK(until([&] { return !service.state()["playing"].toBool(); }));
    service.control("manual-resume");
    CHECK(until([&] { return service.state()["playing"].toBool(); }));
    service.control("seek", 120000);
    CHECK(until([&] { return service.state()["ended"].toInt() == 1; }));
    service.control("volume", .3);
    CHECK(until([&] { return service.state()["volume"].toDouble() == .3; }));
    CHECK(service.state()["ended"].toInt() == 1 && service.state()["finished"].toBool() &&
          service.state()["error"].toString().isEmpty());
    CHECK(request(service, "search", {"invalid"})["code"] == 200);
    CHECK(!service.authorized() && !service.state()["playing"].toBool());
    CHECK(request(service, "likedSongs")["authExpired"] == true);
    CHECK(request(service, "account")["code"] == 401);
    CHECK(request(service, "loginBegin")["code"] == 200);
    CHECK(request(service, "account")["value"].toObject()["uid"] != identity["uid"]);
    CHECK(request(service, "search", {"bad-frame"})["code"] == 503);
    CHECK(!service.authorized() && request(service, "account")["code"] == 200);
    CHECK(request(service, "search", {"exit"})["code"] == 503);
    CHECK(!service.authorized() && request(service, "account")["code"] == 200);
    service.logout();
    CHECK(!service.authorized() && request(service, "account")["code"] == 401);
    CHECK(request(service, "loginBegin")["code"] == 200);
    CHECK(request(service, "account")["value"].toObject()["uid"] != identity["uid"]);
    CHECK(changes > 0 && stale == 1 && cancellations == 1);
    // 先于 GUI 的账号请求恢复播放时，必须先验证用户接口。中途停止不能迟到起播。
    WebMusic restored(WebMusic::executable(), identity["uid"].toString(), [] {});
    CHECK(!restored.authorized());
    int canceledRestore = 0;
    restored.request("playback", {"101", 4200, false, .5}, [&](QJsonObject result, QString) {
        if (result["body"].toObject()["code"] == 503) {
            ++canceledRestore;
        }
    });
    restored.control("stop");
    CHECK(until([&] { return canceledRestore == 1 && restored.authorized(); }));
    CHECK(!restored.state()["playing"].toBool());
    WebMusic paused(WebMusic::executable(), identity["uid"].toString(), [] {});
    CHECK(request(paused, "playback", {"101", 4200, true, .5})["code"] == 200);
    CHECK(paused.authorized() && !paused.state()["playing"].toBool() && paused.state()["position"] == 4200);
#ifdef Q_OS_WIN
    // 播放失败后 SDK 无法停止，宿主在回复前退出。目录请求仍可通过原档案恢复。
    const auto failed = request(paused, "playback", {"998", 0, false, .5});
    CHECK(failed["message"].toString().contains("受保护") &&
          paused.state()["error"] == failed["message"].toString());
    PlaybackDiagnostics failureRecorder;
    failureRecorder.start();
    failureRecorder.record("snapshot", WebMusicDiagnostics::snapshot(paused.state()));
    failureRecorder.stop();
    const auto failureReport = failureRecorder.report();
    CHECK(failureReport["events"].toArray().first().toObject()["webMusicError"] == 6);
    CHECK(failureReport["codes"].toObject()["webMusicError"].toString().contains("6=DRM"));
    CHECK(request(paused, "account")["code"] == 200);
#endif
    WebMusic missing("/nonexistent/RhineMusicWebHost", {}, [] {});
    CHECK(request(missing, "search", {"unavailable"})["code"] == 503);
    return 0;
}

// 用真实的本地 IPC、服务和 GUI 账号控制器连接模拟宿主，覆盖只在分进程时出现的快照顺序问题。
int checkRemote(const QString &directory) {
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    child.start(QCoreApplication::applicationFilePath(), {"--fixture-service"});
    CHECK(child.waitForStarted() && child.waitForReadyRead(10000));
    const auto endpoint = QString::fromUtf8(child.readLine()).trimmed();
    // Windows 的 QLocalServer 使用命名管道，macOS 使用绝对套接字路径。
#ifdef Q_OS_WIN
    const QRegularExpression pattern(QStringLiteral("^rhine-playback-[0-9a-f]{24}$"));
#else
    const QRegularExpression pattern(QStringLiteral("^/tmp/rhine-playback-[0-9a-f]{24}$"));
#endif
    CHECK(pattern.match(endpoint).hasMatch());
    CHECK(endpoint != PlaybackConnection::endpoint());
    PlaybackConnection service;
    CHECK(service.connectToService(endpoint));
    CHECK(service.call("hello")["protocol"] == PlaybackConnection::ProtocolVersion);
    CHECK(service.call("attach", {{"pid", QCoreApplication::applicationPid()}})["existing"] == false);
    Host host(directory, false, nullptr, false, &service, {}, Host::CredentialStorage::MemoryOnly);
    MusicLibrary music(&host, {});
    music.switchProvider(WebMusic::Id);
    CHECK(music.isAppleMusic() && !host.authenticated());
    int resets = 0;
    AppleMusic::ImportSession importer(music, [&] { ++resets; });
    QJsonObject imported;
    const auto receive = [&](QJsonObject event) { imported = event; };
    const QJsonObject manual{{"catalogId", "101"}, {"playlistName", "Manual"}};
    importer.start(manual, receive);
    CHECK(imported["phase"] == "failed" && !importer.running());
    music.startLogin();
    CHECK(until([&] {
        return host.authenticated() && !music.uid.isEmpty() && !music.accountLoading &&
               !music.personalLoading && !music.lists[2].isEmpty();
    }));
    const auto profile = music.uid;
    CHECK(!QUuid(profile).isNull() && host.preference("account-id-" + WebMusic::Id) == profile);
    imported = {};
    importer.start(manual, receive);
    CHECK(until([&] { return !importer.running() && !music.personalLoading; }));
    CHECK(imported["phase"] == "completed" && imported["writtenCount"] == 1 &&
          imported["createdPlaylistID"] == "library-p.manual");
    bool mismatched = false;
    host.requestJson("/native/apple.web/importTracks",
                     {{"args", QJsonArray{"cloud", QJsonObject{}}}, {"_appleProfile", "expired"}},
                     [&](QJsonObject result, QString error) {
                         mismatched = !error.isEmpty() && result["body"].toObject()["code"] != 200;
                     });
    CHECK(until([&] { return mismatched; }));
    music.search("fixture", "song");
    CHECK(until([&] { return !music.searchLoading && music.lists[0].size() == 2; }));
    auto available = music.lists[0].first().toObject();
    available["audioVariants"] = QJsonArray{"lossless", "hi-res-lossless"};
    music.player.play(available, music.lists[0]);
    CHECK(until([&] {
        return service.snapshot()["current"].toObject()["id"] == "101" &&
               service.snapshot()["state"].toObject()["playing"].toBool();
    }));
    CHECK(until([&] {
        return music.player.actualQuality == "system" &&
               music.player.state["audioVariant"] == "最高支持高解析度无损";
    }));
    const auto lyrics = [&] { return service.snapshot()["lyrics"].toObject(); };
    CHECK(until([&] { return lyrics()["document"].toObject()["source"] == "amll"; }));
    CHECK(until([&] { return music.player.animatingWords(); }));
    CHECK(music.player.lyricFramePosition() >= music.player.lyrics.positionMs);
    music.player.lyrics.selectLocalSource(music.lists[0].first().toObject(), "netease");
    CHECK(until([&] {
        return lyrics()["webLyricSource"] == "netease" &&
               lyrics()["document"].toObject()["source"] == "netease";
    }));
    CHECK(lyrics()["document"].toObject()["lines"].toArray().first().toObject()["translation"] == "译文");
    const auto diagnostics = host.playbackSnapshot();
    CHECK(diagnostics["outputBackend"] == WebMusicDiagnostics::Backend);
    const auto counters = diagnostics["appleResponseCache"].toObject();
    CHECK(counters["metadata"].toObject()["misses"].toInteger() > 0);
    CHECK(counters["playlists"].toObject()["misses"].toInteger() > 0);
    CHECK(counters["lyrics"].toObject()["misses"].toInteger() > 0);
    CHECK(diagnostics["webMusicPhase"] == int(WebMusicDiagnostics::Phase::Playing));
    CHECK(!diagnostics.contains("sampleRateHz") && !diagnostics.contains("dspRequested"));
    CHECK(!diagnostics.contains("audioVariant") && !diagnostics.contains("audioVariants"));
    CHECK(service.snapshot()["state"].toObject()["audioVariant"] == "最高支持高解析度无损");
    const auto details = WebMusicDiagnostics::details(diagnostics.toVariantMap());
    CHECK(details.contains("音频输出链路 · 播放中"));
#ifdef Q_OS_WIN
    CHECK(details.contains("\nMusicKit JS → WebView2 → Windows 系统输出\n"));
#else
    CHECK(details.contains("\nMusicKit JS → WKWebView → macOS 系统输出\n"));
#endif
    CHECK(details.contains("SDK 未提供"));
    CHECK(!details.contains("QAudio") && !details.contains("AVPlayer"));
    PlaybackDiagnostics recorder;
    recorder.start();
    recorder.record("snapshot", diagnostics);
    recorder.stop();
    const auto report = recorder.report();
    CHECK(report["events"].toArray().first().toObject()["webMusicPhase"] ==
          int(WebMusicDiagnostics::Phase::Playing));
    CHECK(report["codes"].toObject()["outputBackend"].toString().contains("MusicKit JS"));
    CHECK(report["mediaTransferBytesAvailable"] == false && report["outputClientFormatAvailable"] == false);
    recorder.start();
    recorder.record("snapshot", {{"outputBackend", 2}});
    CHECK(!recorder.report()["codes"].toObject().contains("webMusicPhase"));
    recorder.record("snapshot", diagnostics);
    CHECK(recorder.report()["outputClientFormatAvailable"] == true);
    recorder.stop();
    const auto snapshot = QJsonDocument(service.snapshot()).toJson();
    CHECK(!snapshot.contains("developerToken") && !snapshot.contains("musicUserToken"));
    importer.start(manual, receive);
    CHECK(importer.running());
    music.switchProvider("local");
    CHECK(until([&] { return resets == 1 && !importer.running(); }));
    imported = {};
    importer.start(manual, receive);
    CHECK(imported["phase"] == "failed" && !importer.running());
    CHECK(!host.hasCredential(WebMusic::Id) && !service.snapshot()["state"].toObject()["playing"].toBool());
    CHECK(until([&] { return !host.playbackSnapshot().contains("webMusicPhase"); }));
    CHECK(!host.playbackSnapshot().contains("appleResponseCache"));
    const auto baseline = host.webCacheCounters();
    music.switchProvider(WebMusic::Id);
    CHECK(until([&] { return host.authenticated() && !music.restoringAccount && music.uid == profile; }));
    const auto playWeb = [&] {
        music.search("fixture", "song");
        if (!until([&] { return !music.searchLoading && music.lists[0].size() == 2; })) {
            return false;
        }
        music.player.play(music.lists[0].first().toObject(), music.lists[0]);
        return until([&] {
            return service.snapshot()["state"].toObject()["playing"].toBool() &&
                   service.snapshot()["history"].toArray().size() == 2;
        });
    };
    CHECK(playWeb());
    const auto recorded = host.webCacheCounters();
    music.search("expired", "song");
    CHECK(until([&] { return !host.authenticated(); }));
    CHECK(until([&] { return service.snapshot()["current"].toObject().isEmpty(); }));
    CHECK(service.snapshot()["selectedTrack"].toObject().isEmpty());
    CHECK(until([&] { return service.snapshot()["history"].toArray().size() == 1; }));
    CHECK(service.snapshot()["history"].toArray().first().toObject()["provider"] == "local");
    CHECK(until([&] { return music.accountExpired && music.uid.isEmpty(); }));
    music.startLogin();
    CHECK(until([&] { return host.authenticated() && !music.uid.isEmpty() && !music.accountLoading; }));
    CHECK(music.uid != profile && playWeb());
    music.logout();
    CHECK(!host.authenticated() && host.preference("account-id-" + WebMusic::Id).isEmpty());
    const auto history = service.snapshot()["history"].toArray();
    service.call("quit");
    CHECK(child.waitForFinished(5000) && child.exitCode() == 0 && child.exitStatus() == QProcess::NormalExit);
    CHECK(history.size() == 1 && history.first().toObject()["provider"] == "local");
    CHECK(baseline["metadata"].toObject()["misses"].toInteger() >=
          counters["metadata"].toObject()["misses"].toInteger());
    const auto delta = WebMusicDiagnostics::cacheReport(recorded, baseline);
    CHECK(delta["metadata"].toObject()["misses"].toInteger() > 0);
    CHECK(delta["metadata"].toObject()["misses"].toInteger() ==
          recorded["metadata"].toObject()["misses"].toInteger() -
              baseline["metadata"].toObject()["misses"].toInteger());
    return 0;
}

QRectF settingsButton(const NativeHud &hud, const QString &action) {
    for (const auto &value : hud.hits) {
        const auto hit = value.toObject();
        if (hit["action"] == action) {
            return {hit["x"].toDouble(), hit["y"].toDouble(), hit["width"].toDouble(),
                    hit["height"].toDouble()};
        }
    }
    return {};
}

double hiddenHeading(const NativeHud &hud) {
    for (const auto &value : hud.commands) {
        const auto op = value.toArray();
        if (op.at(0) == "text" && op.at(1) == "管理已隐藏歌单") {
            return op.at(3).toDouble();
        }
    }
    return -1.;
}

bool captureSettings(const NativeHud &hud, Glyphs &glyphs, Host &host, const QString &name) {
    const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT");
    if (root.isEmpty()) {
        return true;
    }
    QImage image(1920, 1080, QImage::Format_ARGB32_Premultiplied);
    image.fill(hud.dark ? QColor("#171717") : QColor("#faf9f2"));
    QPainter painter(&image);
    glyphs.commands(painter, hud.commands, [&host](QString key) { return host.image(key); });
    painter.end();
    return image.save(root + "/" + name);
}

int checkPendingProfile(const QString &directory) {
    Host host(directory, true, nullptr, false, nullptr, {}, Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    host.offline = false;
    host.setPreference("provider", "local");
    const auto key = "account-id-" + WebMusic::Id;
    host.setPreference(key, "");
    MusicLibrary music(&host, {});
    Glyphs glyphs(qEnvironmentVariable("RHINE_RESOURCES"));
    NativeHud hud(&host, &glyphs, &music, {});
    hud.reduced = true;
    hud.openModal("settings");
    hud.draw({{"mode", "archive"}}, 1920., 1.);
    hud.action("settings:category:sources");
    hud.draw({{"mode", "archive"}}, 1920., 2.);
    // 从其他音源进入设置，确保无需预选 Apple Music 或安装插件就能连接。
    const auto action = "provider:" + WebMusic::Id;
    CHECK(music.isLocal() && hasLabel(hud, "Apple Music") && !settingsButton(hud, action).isEmpty());
    hud.action(action);
    hud.draw({{"mode", "archive"}}, 1920., 3.);
    CHECK(music.provider == WebMusic::Id && !settingsButton(hud, "music:login").isEmpty());
    qputenv("RHINE_TEST_WEB_DENIED", "1");
    music.startLogin();
    const bool rejected = until([&] { return !music.accountLoading && music.loginPhase == "failed"; });
    qunsetenv("RHINE_TEST_WEB_DENIED");
    CHECK(rejected && music.uid.isEmpty() && !host.authenticated());
    const auto pending = host.preference(key);
    CHECK(!QUuid(pending).isNull());
    hud.draw({{"mode", "archive"}}, 1920., 4.);
    const auto connect = settingsButton(hud, "music:login");
    const auto disconnect = settingsButton(hud, "music:logout");
    CHECK(!connect.isEmpty() && !disconnect.isEmpty() && hasLabel(hud, "断开 Apple Music"));
    CHECK(connect.bottom() <= disconnect.top() && disconnect.bottom() <= hiddenHeading(hud));
    CHECK(settingsButton(hud, "music:apple-import-netease").isEmpty());
    CHECK(captureSettings(hud, glyphs, host, "web.pending.png"));
    hud.action("music:logout");
    CHECK(host.preference(key).isEmpty() && music.uid.isEmpty());
    hud.draw({{"mode", "archive"}}, 1920., 5.);
    CHECK(settingsButton(hud, "music:logout").isEmpty());
    music.startLogin();
    CHECK(until([&] { return !music.accountLoading && !music.uid.isEmpty(); }));
    CHECK(music.uid != pending);
    music.logout();
    return 0;
}

int checkReconnect(const QString &directory) {
    Host host(directory, true, nullptr, false, nullptr, {}, Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    host.offline = false;
    host.setPreference("provider", WebMusic::Id);
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    host.setPreference("account-id-" + WebMusic::Id, id);
    qputenv("RHINE_TEST_WEB_OFFLINE", "1");
    MusicLibrary music(&host, {});
    auto saved = music.sessionState();
    saved["uid"] = id;
    saved["keyword"] = "before disconnect";
    CHECK(!music.restoreSessionState(saved));
    music.restoreAccount();
    CHECK(until([&] { return !music.restoringAccount; }));
    qunsetenv("RHINE_TEST_WEB_OFFLINE");
    CHECK(music.uid.isEmpty() && music.keyword.isEmpty() && music.webSessionPending());
    // 首次核验断网后自动重试，仅使用原档案。测试宿主会拒绝任何新登录。
    CHECK(until([&] { return !music.restoringAccount && music.uid == id; }));
    CHECK(!music.webSessionPending() && music.keyword == "before disconnect");

    // 权限拒绝不是临时网络中断，不应按断网的节奏自动重复访问资料库。
    qputenv("RHINE_TEST_WEB_DENIED", "1");
    WebMusic rejected(WebMusic::executable(), id, [] {});
    const auto rejection = request(rejected, "account");
    qunsetenv("RHINE_TEST_WEB_DENIED");
    CHECK(rejection["status"] == 403 && rejection["retryable"] == false &&
          !rejection["authExpired"].toBool());
    CHECK(!rejected.authorized() && request(rejected, "account")["value"].toObject()["uid"] == id);

    // 首次弹窗成功，核验前断网。立刻绑定新档案，核验成功前不能开放个人资料。
    music.logout();
    qputenv("RHINE_TEST_WEB_FIRST_OFFLINE", "1");
    music.startLogin();
    CHECK(until([&] { return music.accountLoading && music.loginStatus.contains("重新核验"); }));
    qunsetenv("RHINE_TEST_WEB_FIRST_OFFLINE");
    const auto newProfile = host.preference("account-id-" + WebMusic::Id);
    CHECK(!QUuid(newProfile).isNull() && newProfile != id && music.uid.isEmpty() && !host.authenticated());
    CHECK(until([&] { return !music.accountLoading && music.uid == newProfile && host.authenticated(); }));
    return 0;
}

int checkReview(const QString &directory) {
    Host host(directory, true, nullptr, false, nullptr, {}, Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    host.offline = false;
    host.setPreference("provider", WebMusic::Id);
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    host.setPreference("account-id-" + WebMusic::Id, id);
    qputenv("RHINE_TEST_WEB_INDEX", "1");
    MusicLibrary music(&host, {});
    int failures = 0;
    const auto verify = [&](bool pass, const char *caseName) {
        if (!pass) {
            qCritical() << "regression:" << caseName;
            ++failures;
        }
    };
    auto saved = music.sessionState();
    saved["uid"] = id;
    saved["keyword"] = "saved fixture";
    CHECK(!music.restoreSessionState(saved) && music.uid.isEmpty());
    CHECK(music.keyword.isEmpty());
    // Mirror NativeApplication startup, including the fallback selection for an empty queue.
    music.refreshArchive();
    music.restoreArchivePlaybackSelection();
    music.restoreAccount();
    CHECK(until([&] { return music.uid == id && !music.restoringAccount; }));
    verify(music.keyword == "saved fixture", "verified session restore");
    verify(QTest::qWaitFor(
               [&] {
                   const auto p = music.searchIndexProgress();
                   return p["total"].toInt() == 104 && !p["discovering"].toBool();
               },
               18000),
           "background index: 101 playlists and 3 albums");
    CHECK(until([&] { return !music.personalLoading; }));
    // 首屏、继续加载、后台索引取用同一份账号数据，但各自独立推进原始游标。
    for (int lane : {1, 3, 4}) {
        for (int count = 0; count < 3 && music.hasMore[lane]; ++count) {
            music.loadMoreSource(lane);
            CHECK(until([&] { return !music.personalLoading; }));
        }
    }
    verify(music.playlistCursor == 101 && music.lists[3].size() == 101 && !music.hasMore[3],
           "personal playlists: missing last page");
    verify(music.likedCursor == 3 && music.lists[1].size() == 3 && !music.hasMore[1],
           "personal songs: missing last page");
    verify(music.albumCursor == 3 && music.lists[4].size() == 3 && !music.hasMore[4],
           "personal albums: missing last page");
    qunsetenv("RHINE_TEST_WEB_INDEX");
    const auto url = QStringLiteral("https://music.apple.com/us/artist/example/32");
    QJsonObject artist{{"provider", WebMusic::Id}, {"kind", "artist"}, {"id", "32"}, {"sourceUrl", url}};
    verify(music.sourceURL(artist) == url, "artist link");
    artist["sourceUrl"] = "https://music.apple.com.invalid/test";
    CHECK(music.sourceURL(artist).isEmpty());
    QJsonObject album{{"provider", WebMusic::Id}, {"kind", "album"},
                      {"id", "library-l.X"},      {"catalogId", "32"},
                      {"libraryId", "l.X"},       {"key", "apple.web:album:library-l.X"}};
    music.current = album;
    music.subscribe(album);
    CHECK(until([&] { return !music.writeLoading; }));
    verify(music.subscriptionStates.value(album["key"].toString()) == "subscribed",
           "album favorite uses catalog id");
    QJsonObject playlist{{"kind", "playlist"},
                         {"provider", WebMusic::Id},
                         {"id", "library-p.me"},
                         {"key", "apple.web:playlist:library-p.me"},
                         {"libraryId", "p.me"}};
    music.current = playlist;
    music.subscribe(playlist);
    verify(!music.writeLoading, "unmapped playlist has no favorite action");
    CHECK(until([&] { return !music.writeLoading; }));
    playlist["catalogId"] = "pl.123";
    music.current = playlist;
    music.subscribe(playlist);
    CHECK(until([&] { return !music.writeLoading; }));
    verify(music.subscriptionStates.value(playlist["key"].toString()) == "subscribed",
           "mapped playlist favorite");
    const QJsonObject other{{"provider", "local"}, {"kind", "song"}, {"id", "other"}};
    music.player.history = {other, QJsonObject{{"provider", WebMusic::Id}, {"kind", "song"}, {"id", "101"}}};
    music.logout();
    verify(music.player.history == QJsonArray{other} &&
               QJsonDocument::fromJson(host.preference("play-history").toUtf8()).array() == QJsonArray{other},
           "preserve unrelated history");
    return failures;
}

// 在登录后的实际桌面设置中同时核对绘制命令与点击区域。未连接时不应留有空行。
int checkImportSettings(Host &host, MusicLibrary &music) {
    Glyphs glyphs(qEnvironmentVariable("RHINE_RESOURCES"));
    NativeHud hud(&host, &glyphs, &music, {});
    hud.reduced = true;
    const QJsonObject frame{{"mode", "archive"}};
    hud.openModal("settings");
    hud.draw(frame, 1920., 1.);
    hud.action("settings:category:sources");
    hud.draw(frame, 1920., 2.);
    CHECK(captureSettings(hud, glyphs, host, "web.settings.png"));
    const auto button = settingsButton(hud, "music:apple-import-netease");
    const auto connectedY = hiddenHeading(hud);
    qInfo() << "Import button" << button << "hidden playlists heading" << connectedY;
    CHECK(!button.isEmpty() && connectedY >= button.bottom());
    music.accountExpired = true;
    hud.draw(frame, 1920., 3.);
    music.accountExpired = false;
    CHECK(settingsButton(hud, "music:apple-import-netease").isEmpty() && hiddenHeading(hud) >= 0 &&
          hiddenHeading(hud) <= connectedY - button.height());
    const auto original = music.lists[2];
    const QJsonArray ids{QJsonObject{{"id", "777"}, {"name", ""}}, QJsonObject{{"id", "888"}, {"name", ""}}};
    music.lists[2] = {QJsonObject{
        {"provider", WebMusic::Id}, {"kind", "song"}, {"artist", "Example Band, Guest"}, {"artists", ids}}};
    hud.groupBy = "artist";
    const auto groups = hud.rows(2);
    music.lists[2] = original;
    CHECK(groups.size() == 1 && groups[0].value["title"] == "Example Band, Guest");
    return 0;
}

// 让真实导入会话完成一次写入，确认只有 Apple 的目录失效。
int checkImportRefresh(Host &host, MusicLibrary &music) {
    auto *cache = host.cacheManager();
    CHECK(cache);
    const CacheKey other{"metadata", "fixture", "service", "1", "lookup"};
    const auto otherGeneration = cache->generation(other.nameSpace);
    const auto catalog = cache->generation(WebResponseCache::Metadata);
    const auto lyrics = cache->generation(WebResponseCache::Lyrics);
#if RHINE_SQL_CACHE
    const QJsonObject marker{{"number", 27}};
    bool stored = false;
    cache->store(other, otherGeneration, marker, 60000, [&](bool ok) { stored = ok; });
    CHECK(until([&] { return stored; }));
#endif
    host.setPreference("apple-add-playlist-songs", "on");
    AppleMusic::ImportSession importer(music, [] {});
    QJsonObject result;
    importer.start({{"catalogId", "101"}, {"playlistName", "Manual"}},
                   [&](QJsonObject event) { result = event; });
    CHECK(until([&] { return !importer.running() && !music.personalLoading; }));
    CHECK(result["phase"] == "completed" && result["writtenCount"] == 1);
    CHECK(!result["libraryWarning"].toString().isEmpty() && host.authenticated());
    host.setPreference("apple-add-playlist-songs", "off");
    CHECK(cache->generation(WebResponseCache::Metadata) > catalog);
    CHECK(cache->generation(WebResponseCache::Lyrics) == lyrics);
    CHECK(cache->generation(other.nameSpace) == otherGeneration);
#if RHINE_SQL_CACHE
    bool loaded = false;
    std::optional<QJsonObject> found;
    cache->lookup(other, cache->generation(other.nameSpace), [&](auto data) {
        found = data;
        loaded = true;
    });
    CHECK(until([&] { return loaded; }));
    qInfo() << "Other source metadata generation" << otherGeneration << cache->generation(other.nameSpace)
            << "disk entry survived" << found.has_value();
    CHECK(found == marker);
#endif
    CHECK(!music.lists[1].isEmpty() && !music.lists[2].isEmpty());

    // 模拟导入完成时另有一笔普通写入和一页个人库读取。旧读取先返回也不能消费待刷新的歌单。
    const auto track = music.lists[1].first().toObject();
    music.lists[1] = {};
    music.lists[2] = {};
    music.loadMoreSource(4);
    bool unliked = false;
    music.like(track, MusicLibrary::LikeAction::Remove, [&](bool ok) { unliked = ok; });
    CHECK(music.personalLoading && music.writeLoading);
    music.refreshAfterAppleImport();
    CHECK(until([&] { return unliked && !music.writeLoading && !music.personalLoading; }));
    CHECK(!music.lists[1].isEmpty() && music.lists[1].first().toObject()["id"] == "101");
    CHECK(!music.lists[2].isEmpty() && music.lists[2].first().toObject()["id"] == "library-p.1");
    CHECK(cache->generation(other.nameSpace) == otherGeneration);
    CHECK(cache->generation(WebResponseCache::Lyrics) == lyrics);
    return 0;
}

int checkLateImport(Host &host, MusicLibrary &music) {
    AppleMusic::ImportSession importer(music, [] {});
    auto &web = WebMusicTestAccess::web(host);
    importer.start({{"catalogId", "101"}, {"playlistName", "Delayed"}}, [](auto) {});
    CHECK(until([&] { return request(web, "search", {"pending-create"})["code"] == 200; }));
    importer.cancel();
    CHECK(until([&] { return !music.personalLoading; }));
    const auto generation = [&] { return host.cacheManager()->generation(WebResponseCache::Metadata); };
    const auto before = generation();
    // 第二个任务只解析，不写入。第一个请求的回执可在这期间抵达。
    const auto gate = std::make_shared<QSemaphore>();
    importer.start(
        {{"shareText", "fixture"}}, [](auto) {},
        [gate](const auto &) {
            gate->tryAcquire(1, 5000);
            return QByteArray();
        });
    const auto receipt = request(web, "search", {"finish-create"});
    CHECK(receipt["code"] == 200 && importer.running());
    importer.cancel();
    gate->release();
    CHECK(until([&] { return !music.personalLoading; }));
    CHECK(generation() > before);
    return 0;
}

int checkLostImportSession(Host &host, MusicLibrary &music) {
    AppleMusic::ImportSession importer(music, [] {});
    const auto profile = music.uid;
    const auto gate = std::make_shared<QSemaphore>();
    QJsonObject result;
    importer.start(
        {{"shareText", "fixture"}}, [&](auto event) { result = event; },
        [gate](const auto &) {
            gate->tryAcquire(1, 5000);
            return QByteArray(R"({"name":"Test","tracks":[{"title":"Song","artist":"Artist"}]})");
        });
    CHECK(request(WebMusicTestAccess::web(host), "search", {"exit"})["code"] != 200);
    CHECK(!host.authenticated() && music.uid == profile);
    gate->release();
    CHECK(until([&] { return !importer.running(); }));
    qInfo() << "Interrupted import" << result["phase"] << result["message"];
    CHECK(result["phase"] == "failed" && result["message"].toString().contains("Apple Music"));
    CHECK(host.preference("account-id-" + WebMusic::Id) == profile);
    return 0;
}

// 只有歌单包含新曲，资料库歌曲接口始终为空。等旧索引完成，分别验证新建和追加。
int checkImportIndex(const QString &directory) {
    qputenv("RHINE_TEST_WEB_IMPORT_INDEX", "1");
    Host host(directory, true, nullptr, false, nullptr, {}, Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    host.offline = false;
    host.setPreference("provider", WebMusic::Id);
    host.setPreference("apple-add-playlist-songs", "off");
    MusicLibrary music(&host, {});
    music.startLogin();
    const auto indexed = [&](int count) {
        const auto progress = music.searchIndexProgress();
        return !progress["active"].toBool() && progress["done"].toInt() == count;
    };
    CHECK(QTest::qWaitFor([&] { return indexed(1); }, 20000));
    const auto found = [&](const QString &id) {
        music.searchAll("Fixture " + id, false);
        const auto row = music.lists[0].at(0).toObject();
        return row["searchLibrary"] == true && row["id"] == id;
    };
    CHECK(found("8680") && !found("8681"));
    AppleMusic::ImportSession importer(music, [] {});
    for (const auto &id : {QStringLiteral("8681"), QStringLiteral("8682")}) {
        QJsonObject options{{"catalogId", id}, {"playlistName", "Manual"}};
        if (id == "8682") {
            options["playlistID"] = "library-p.manual";
        }
        QJsonObject result;
        importer.start(options, [&](QJsonObject event) { result = event; });
        CHECK(until([&] { return !importer.running() && !music.personalLoading; }));
        CHECK(result["writtenCount"] == 1 && result["phase"] == "completed");
        CHECK(music.lists[1].isEmpty());
        const bool visible = until([&] {
            return std::any_of(music.lists[2].cbegin(), music.lists[2].cend(), [](const QJsonValue &row) {
                return row.toObject()["id"] == "library-p.manual";
            });
        });
        qInfo() << "Imported playlist visible" << visible << music.searchIndexProgress();
        CHECK(visible);
        CHECK(QTest::qWaitFor([&] { return indexed(2); }, 12000));
        CHECK(found(id) && found("8680") && found("8681"));
    }
    music.logout();
    return 0;
}

int checkImportUiAndCache(const QString &directory) {
    Host host(directory, true, nullptr, false, nullptr, directory + "/import-test.sqlite",
              Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    host.offline = false;
    host.setPreference("provider", WebMusic::Id);
    host.setPreference("account-id-" + WebMusic::Id, "");
    MusicLibrary music(&host, {});
    music.startLogin();
    CHECK(until([&] {
        return host.authenticated() && !music.uid.isEmpty() && !music.accountLoading &&
               !music.personalLoading;
    }));
    const auto layout = checkImportSettings(host, music);
    const auto refresh = checkImportRefresh(host, music);
    const auto late = checkLateImport(host, music);
    const auto missing = checkLostImportSession(host, music);
    music.logout();
    host.offline = true;
    return layout + refresh + late + missing;
}

int checkQualityHud(Host &host, MusicLibrary &music, NativeHud &hud, const QJsonObject &track) {
    // 在 Qt 播放器边界模拟已知的当前档位，不能被同曲更高的目录规格覆盖。
    const auto previousSelection = music.current;
    music.current = track;
    music.current["audioVariants"] = QJsonArray{"hi-res-lossless"};
    const auto fallback = music.player.state["audioVariant"].toString();
    music.player.state["audioVariant"] = "立体声";
    hud.draw({{"mode", "detail"}}, 1600., .34, 1600.);
    CHECK(hasLabel(hud, "立体声") && !hasLabel(hud, "最高支持高解析度无损"));
    hud.action("quality:open");
    hud.draw({{"mode", "detail"}}, 1600., .35, 1600.);
    CHECK(hasLabel(hud, "当前播放 · 立体声") && hasLabel(hud, "曲目最高支持高解析度无损"));
    hud.closeModal();
    const auto oldBar = host.preference("modern-player-bar");
    host.setPreference("modern-player-bar", "on");
    hud.draw({}, 1920., .36, 1920.);
    CHECK(hasLabel(hud, "立体声") && !hasLabel(hud, "跟随 Apple Music"));
    music.player.state["audioVariant"] = fallback;
    hud.draw({}, 1920., .37, 1920.);
    CHECK(hasLabel(hud, fallback) && !hasLabel(hud, "立体声"));
    host.setPreference("modern-player-bar", oldBar);
    // 边听边查看另一首歌时，播放项和所选项各自读取音质。
    music.current = music.lists[0].last().toObject();
    music.current["audioVariants"] = QJsonArray{"lossy-stereo"};
    hud.action("quality:open");
    hud.draw({}, 1600., .4, 1600.);
    CHECK(hasLabel(hud, "当前播放 · 最高支持无损"));
    CHECK(hasLabel(hud, "曲目支持立体声") && !hasLabel(hud, "曲目最高支持无损"));
    hud.closeModal();
    hud.action("settings");
    hud.action("quality:open");
    hud.draw({}, 1600., .45, 1600.);
    CHECK(hasLabel(hud, "当前播放 · 最高支持无损") && hasLabel(hud, "由 Apple Music 控制"));
    CHECK(!hasLabel(hud, "曲目最高支持无损") && !hasLabel(hud, "曲目支持立体声"));
    hud.closeModal();
    music.current = previousSelection;
    return 0;
}

int checkLateCatalogQuality(Host &host, MusicPlayer &player, const QJsonObject &track) {
    // 先订阅同一笔歌曲查询，让测试上报先于播放器的补查回调执行，无须依靠延时。
    const auto report = QObject::connect(&player, &MusicPlayer::loadingChanged, &player, [&] {
        if (player.loading) {
            return;
        }
        const QJsonArray ids{track["id"]};
        const QJsonArray args{QJsonValue(ids)};
        host.requestJson("/native/apple.web/songs", {{"args", args}, {"_bypassCache", true}},
                         [owner = QPointer(&player)](QJsonObject reply, QString) {
                             if (owner && reply["body"].toObject()["code"] == 200) {
                                 owner->state["audioVariant"] = "立体声";
                             }
                         });
    });
    player.play(track, QJsonArray{track});
    const bool ready = until([&] {
        return host.mediaState()["playing"].toBool() && !player.loading &&
               !player.state["audioVariant"].toString().isEmpty();
    });
    QObject::disconnect(report);
    CHECK(ready && player.state["audioVariant"] == "立体声");
    return 0;
}

int checkLibrary(const QString &directory) {
    Host host(directory, true, nullptr, false, nullptr, directory + "/web-test.sqlite",
              Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    auto &registry = ProviderRegistry::instance();
    auto forged = WebMusic::descriptor();
    forged["display"] = QJsonObject{{"name", "Plugin"}};
    registry.load(directory, {QJsonObject{{"manifest", forged}}});
    CHECK(registry.contains(WebMusic::Id) && !registry.contains("apple"));
    CHECK(registry.qualityLabel(WebMusic::Id, "system") == "跟随 Apple Music");
    const QJsonObject systemAudio{{"qualityId", "system"}};
    CHECK(MusicPlayer::sourceQuality(WebMusic::Id, systemAudio) == "system");
    CHECK(MusicPlayer::sourceQuality(WebMusic::Id, systemAudio, true).isEmpty());
    CHECK(MusicPlayer::sourceQuality(WebMusic::Id, {{"qualityId", "lossless"}}).isEmpty());
    CHECK(MusicPlayer::sourceQuality("fixture", systemAudio).isEmpty());
    CHECK(WebMusic::catalogQuality({{"audioVariants", QJsonArray{"unknown"}}}).isEmpty());
    CHECK(WebMusic::catalogQuality({{"audioVariants", QJsonArray{"lossy-stereo", "dolby-atmos"}}}) ==
          "支持杜比全景声");
    CHECK(registry.manifest(WebMusic::Id).isEmpty() && registry.name(WebMusic::Id) == "Apple Music");
    CHECK(!host.pluginEnabled(WebMusic::Id) && !host.pluginSupportsLogin(WebMusic::Id));
    CHECK(MusicProviders::routeProvider("/native/apple.web/search") == WebMusic::Id);
    host.offline = false;
    host.setPreference("provider", WebMusic::Id);
    host.setPreference("account-id-" + WebMusic::Id, "invalid");
    MusicLibrary music(&host, {});
    CHECK(music.isAppleMusic() && music.uid.isEmpty() && !host.authenticated());
    CHECK(music.columns.size() == 5 && music.columns[1] == "资料库歌曲" && music.columns[4] == "资料库专辑");
    CHECK(!music.canCreatePlaylist());
    CHECK(registry.capability(WebMusic::Id, "lyrics"));
    CHECK(LyricsController::canSelectSource(WebMusic::Id) && !LyricsController::canSelectSource("apple"));
    CHECK(LyricsController::appleSources().size() == 4);
    CHECK(CommentsController::commentsProvider(WebMusic::Id) == WebMusic::Id);
    for (const auto *capability : {"preview", "officialPlayback", "mv"}) {
        CHECK(!registry.capability(WebMusic::Id, capability));
    }
    const SettingsSchema::SettingsContext settings{.host = &host, .music = &music};
    const auto *playlistSetting = SettingsSchema::find("apple-add-playlist-songs");
    const auto *favoriteSetting = SettingsSchema::find("apple-add-favorite-songs");
    CHECK(playlistSetting && favoriteSetting);
    CHECK(SettingsSchema::visible(*playlistSetting, settings) &&
          SettingsSchema::visible(*favoriteSetting, settings));
    CHECK(playlistSetting->defaultValue == "off" && favoriteSetting->defaultValue == "off");
    host.offline = true;
    int blocked = 0;
    auto refused = [&](QJsonObject, const QString &error) {
        if (!error.isEmpty()) {
            ++blocked;
        }
    };
    host.requestJson("/native/apple.web/search", {}, refused);
    CHECK(blocked == 1);
    // 同项目其他 Host 测试一样，先离线初始化临时数据目录，再只放行内置的测试进程。
    host.offline = false;
    host.requestJson("/plugin/apple.web/playback", {}, refused);
    host.requestJson("/native/apple.web/control", {}, refused);
    host.requestJson("/native/apple.web/search/other", {}, refused);
    CHECK(blocked == 4);
    Glyphs glyphs(qEnvironmentVariable("RHINE_RESOURCES"));
    NativeHud hud(&host, &glyphs, &music, {});
    hud.reduced = true;
    hud.action("tuning");
    CHECK(hud.modal.isEmpty());
    const auto *externalPlayer = SettingsSchema::find("official-player");
    const auto *transition = SettingsSchema::find("apple-smart-transition");
    CHECK(externalPlayer && !SettingsSchema::visible(*externalPlayer, settings));
    CHECK(transition && !SettingsSchema::visible(*transition, settings));
    const auto originalTransition = host.preference("apple-smart-transition");
    hud.action(originalTransition == "off" ? "setting:apple-smart-transition:on"
                                           : "setting:apple-smart-transition:off");
    CHECK(host.preference("apple-smart-transition") == originalTransition);
    const auto *equalizer = SettingsSchema::find("dsp-eq");
    if (PlaybackCapabilities::tuningAvailable()) {
        CHECK(equalizer && !SettingsSchema::visible(*equalizer, settings));
        const auto preset = host.preference("dsp-eq");
        hud.action("setting:dsp-eq:custom");
        CHECK(host.preference("dsp-eq") == preset);
    }
    CHECK(host.playbackSnapshot()["webMusicPhase"] == int(WebMusicDiagnostics::Phase::Idle));
    QElapsedTimer latency;
    latency.start();
    hud.action("music:apple-import-netease");
    CHECK(!hud.playlistImportVisible());
    hud.action("music:login");
    CHECK(hud.modal.isEmpty() && music.qr.isEmpty() && music.accountLoading);
    CHECK(until([&] { return !music.accountLoading && !music.personalLoading; }));
    CHECK(AppleProbe::elapsed("web.login", latency));
    CHECK(!QUuid(music.uid).isNull() && host.authenticated() && music.nickname == "Apple Music");
    const auto profile = music.uid;
    CHECK(host.preference("account-id-" + WebMusic::Id) == profile && music.canCreatePlaylist());
    hud.action("music:apple-import-netease");
    CHECK(hud.playlistImportVisible());
    hud.setPlaylistImportVisible(false);
    CHECK(music.lists[2].size() == 1 && music.lists[2].first().toObject()["creatorID"] == profile);
    CHECK(!music.canRenamePlaylist(music.lists[2].first().toObject()));
    CHECK(!music.canRemovePlaylistTrack(music.lists[2].first().toObject()));
    music.loadMoreSource(3);
    CHECK(until([&] { return !music.personalLoading; }));
    CHECK(music.lists[3].size() == 1 && music.playlistCursor == 2);
    music.loadMoreSource(1);
    CHECK(until([&] { return !music.personalLoading && music.lists[1].size() == 1; }));
    music.loadMoreSource(4);
    CHECK(until([&] { return !music.personalLoading && music.lists[4].size() == 1; }));
    // 资料库歌曲不能当成喜爱歌曲删除，只有标记为喜爱的歌单才显示对应控件。
    music.selectedLane = 1;
    CHECK(!music.viewingFavoriteSongs());
    music.selectedLane = 0;
    music.search("fixture", "song");
    CHECK(until([&] { return !music.searchLoading && music.lists[0].size() == 2; }));
    const auto track = music.lists[0].first().toObject();
    // 通过真实 Host 路由验证自动缓存、并发合并、强制刷新和清除。
    const auto readWeb = [&](QString operation, QJsonArray args, bool force = false) {
        QJsonObject result;
        host.requestJson("/native/apple.web/" + operation, {{"args", args}, {"_bypassCache", force}},
                         [&](QJsonObject response, QString) { result = response; });
        if (!until([&] { return !result.isEmpty(); })) {
            qFatal("web request timeout");
        }
        return result;
    };
    bool cacheOK = true;
    auto expectHit = [&](const QString &name, const QJsonObject &response) {
        if (!response["_metadataCacheHit"].toBool()) {
            qCritical() << "expected cache hit" << name;
            cacheOK = false;
        }
    };
    const QJsonArray lyricArgs{track, "auto", false};
    const auto path = QStringLiteral("/am-lyrics/101.ttml");
    const auto baseline = WebMusicTestAccess::count(path);
    const auto firstLyric = readWeb("lyrics", lyricArgs);
    CHECK(firstLyric["body"].toObject()["value"].toObject()["source"] == "amll");
    expectHit("lyrics", readWeb("lyrics", lyricArgs));
    CHECK(WebMusicTestAccess::count(path) == baseline + 1);
#if RHINE_SQL_CACHE
    host.trimMemory({});
    expectHit("disk lyrics", readWeb("lyrics", lyricArgs));
    CHECK(WebMusicTestAccess::count(path) == baseline + 1);
#endif
    CHECK(readWeb("lyrics", lyricArgs, true)["_metadataCacheHit"] != true);
    CHECK(WebMusicTestAccess::count(path) == baseline + 2);
    const auto usage = host.playbackSnapshot()["appleResponseCache"].toObject()["lyrics"].toObject();
    CHECK(usage["memoryHits"].toInteger() > 0 && usage["bypasses"].toInteger() > 0);
#if RHINE_SQL_CACHE
    CHECK(usage["diskHits"].toInteger() > 0);
#endif
    CHECK(readWeb("lyrics", {track, "lrclib", false})["body"].toObject()["value"].toObject()["source"] ==
          "lrclib");
    host.clearWebSongInfo();
    CHECK(readWeb("lyrics", lyricArgs)["_metadataCacheHit"] != true);
    const QJsonArray searchArgs{"reuse", "song", 0};
    CHECK(readWeb("search", searchArgs)["body"].toObject()["code"] == 200);
    expectHit("search", readWeb("search", searchArgs));
    CHECK(readWeb("search", searchArgs, true)["_metadataCacheHit"] != true);
    const QJsonArray hot{track, "ignored", "hot", 0, ""};
    int previews = 0;
    const auto before = WebMusicTestAccess::count("/api/v2/resource/comments");
    for (int i = 0; i < 2; ++i) {
        host.requestJson("/native/apple.web/comments", {{"args", hot}}, [&](QJsonObject response, QString) {
            if (response["body"].toObject()["code"] == 200) {
                ++previews;
            }
        });
    }
    CHECK(until([&] { return previews == 2; }));
    if (WebMusicTestAccess::count("/api/v2/resource/comments") != before + 1) {
        qCritical() << "duplicate comments request";
        cacheOK = false;
    }
    expectHit("comments", readWeb("comments", hot));
    CHECK(readWeb("wiki", {track})["body"].toObject()["code"] == 200);
    expectHit("wiki", readWeb("wiki", {track}));
    // 在磁盘回调或首个镜像响应前停止，不允许继续向后续来源回退。
    int stopped = 0;
    const auto beforeStop = WebMusicTestAccess::count(path);
    host.requestJson("/native/apple.web/lyrics", {{"args", lyricArgs}, {"_bypassCache", true}},
                     [&](QJsonObject, QString error) { stopped += !error.isEmpty(); });
    host.mediaControl("stop");
    CHECK(stopped == 1 && WebMusicTestAccess::count(path) == beforeStop + 1);
    CHECK(cacheOK);
    host.clearWebSongInfo();

    bool liked = false;
    music.like(track, MusicLibrary::LikeAction::Toggle, [&](bool ok) { liked = ok; });
    CHECK(music.favoritePending(track) && !music.favoritePending(music.lists[0].last().toObject()));
    CHECK(until([&] { return liked && !music.writeLoading; }));
    CHECK(!music.favoritePending(track) && music.songLiked(track).value_or(false));
    auto favorites = std::make_shared<MusicDirectory>();
    favorites->item = {{"kind", "playlist"}, {"id", "library-favorites"}, {"appleFavorites", true}};
    favorites->songs = {track};
    favorites->ids = {track["id"]};
    favorites->cursor = 1;
    music.directory = favorites;
    CHECK(music.viewingFavoriteSongs());
    music.removeArchiveTrack(track);
    CHECK(music.pendingUnfavoriteRow() == "101" && favorites->songs.size() == 1);
    CHECK(until([&] { return !music.writeLoading; }));
    CHECK(music.pendingUnfavoriteRow().isEmpty() && favorites->songs.isEmpty());
    CHECK(music.lists[1].size() == 1 && !music.songLiked(track).value_or(true));
    music.directory.reset();
    bool added = false;
    music.playlistTrack("library-p.1", track, false, [&](bool ok) { added = ok; });
    CHECK(until([&] { return added && !music.writeLoading; }));
    latency.restart();
    auto legacy = track;
    legacy["audioVariants"] = QJsonArray{};
    music.player.play(legacy, music.lists[0]);
    CHECK(until([&] { return !music.player.loading && host.mediaState()["playing"].toBool(); }));
    CHECK(AppleProbe::elapsed("web.play", latency));
    CHECK(!music.player.cachedPlayback && music.player.analysisBlocked);
    // 旧列表缺少规格时仅补查当前曲目。目录上限不能写成实际解码档位。
    CHECK(music.player.actualQuality == "system");
    CHECK(until([&] { return music.player.state["audioVariant"] == "最高支持无损"; }));
    CHECK(music.player.playbackSnapshot()["state"].toObject()["audioVariant"] == "最高支持无损");
    CHECK(checkQualityHud(host, music, hud, track) == 0);
    auto &lyrics = music.player.lyrics;
    CHECK(until([&] { return lyrics.document()["source"] == "amll"; }));
    CHECK(lyrics.document()["timing"] == "word");
    CHECK(music.player.animatingWords());
    const auto timed = lyrics.document()["lines"].toArray().first().toObject();
    const LyricPronunciation::Run run{.text = "测试", .size = 24};
    qsizetype cursor = 0;
    const auto partial = LyricPronunciation::sungWidth(glyphs, timed, run, 1500., cursor);
    CHECK(partial > 0 && partial < glyphs.width(run.text, run.size, "bold"));
    hud.draw({}, 1600., .5, 1600.);
    CHECK(!QJsonDocument(hud.hits).toJson().contains("\"tuning\""));
    hud.action("settings");
    hud.draw({}, 393., .6, 393.);
    CHECK(!QJsonDocument(hud.hits).toJson().contains("\"tuning\""));
    hud.closeModal();
    hud.draw({}, 1600., .8, 1600.);
    CHECK(lyrics.document()["lines"].toArray().first().toObject()["translation"] == "译文");
    hud.action("player:lyrics-sources");
    CHECK(hud.modal == "lyrics-source");
    hud.draw({}, 1600., 1., 1600.);
    const auto sources = QJsonDocument(hud.hits).toJson();
    CHECK(sources.contains("player:lyrics-source:netease") && sources.contains("player:lyrics-source:amll"));
    CHECK(!sources.contains("player:lyrics-source:local"));
    hud.action("player:lyrics-source:lrclib");
    hud.draw({}, 1600., 1.1, 1600.);
    CHECK(until([&] { return lyrics.status == "plain" && lyrics.appleSource == "lrclib"; }));
    CHECK(lyrics.document()["plainLines"].toArray().size() == 1);
    LyricPronunciation::Display display(&host);
    const QJsonObject local{{"provider", "local"}, {"id", "plain"}};
    display.sync(lyrics.document(), local);
    CHECK(display.cantonesePlainLines().isEmpty() && display.canSetCantonese());
    display.sync(lyrics.document(), track);
    CHECK(display.cantonesePlainLines() == lyrics.document()["plainLines"].toArray());
    CHECK(display.controls().isEmpty() && !display.canSetCantonese());
    lyrics.selectLocalSource(track, "amll");
    lyrics.selectLocalSource(track, "netease");
    CHECK(until([&] { return lyrics.status == "ready" && lyrics.document()["source"] == "netease"; }));
    lyrics.selectLocalSource(track, "unknown");
    CHECK(lyrics.appleSource == "netease" && !music.player.animatingWords());
    display.sync(lyrics.document(), track);
    CHECK(display.controls().size() == 1 &&
          display.controls().first()["action"] == "player:lyrics-translation");
    CHECK(display.annotations().isEmpty() && !display.canSetCantonese());
    const bool visible = display.showTranslation();
    display.toggleTranslation();
    CHECK(display.showTranslation() != visible);
    display.toggleTranslation();
    display.sync(lyrics.document(), local);
    CHECK(display.canSetCantonese());
    music.current = track;
    music.loadSongWiki();
    auto &comments = music.comments;
    comments.load(track);
    CHECK(until([&] {
        return comments.status == "ready" && music.current["wiki"].toString().contains("分类：测试");
    }));
    CHECK(comments.sourceName == "网易云音乐" && comments.hotExcerpt(track) == "热门测试评论");
    CHECK(comments.hasMore && comments.total == 2 &&
          comments.items.first()["avatarUrl"].toString().isEmpty());
    const auto hotCount = WebMusicTestAccess::count("/api/v2/resource/comments");
    comments.refresh();
    CHECK(until([&] { return comments.status == "ready"; }));
    CHECK(WebMusicTestAccess::count("/api/v2/resource/comments") == hotCount + 1);
    comments.toggleReplies("10");
    CHECK(until([&] { return comments.items.first()["replies"].toArray().size() == 1; }));
    comments.loadMore();
    CHECK(until([&] { return comments.items.size() == 2 && !comments.hasMore; }));
    comments.setSort("new");
    CHECK(until([&] { return comments.status == "ready" && comments.items.first()["id"] == "30"; }));
    music.player.tick(1., true);
    music.player.setPaused(true, true);
    CHECK(until([&] { return !host.mediaState()["playing"].toBool(); }));
    CHECK(host.playbackSnapshot()["webMusicPhase"] == int(WebMusicDiagnostics::Phase::Paused));
    music.player.tick(2., true);
    music.player.setPaused(false, true);
    CHECK(until([&] { return host.mediaState()["playing"].toBool(); }));
    music.player.tick(3., true);
    music.player.seek(.5);
    CHECK(until([&] { return host.mediaState()["position"].toDouble() == 60000; }));
    CHECK(host.playbackSnapshot()["positionMs"] == 60000);
    CHECK(host.playbackSnapshot()["durationMs"] == 120000);
    host.mediaControl("seek", 120000);
    CHECK(until([&] { return host.mediaState()["ended"].toInt() == 1; }));
    CHECK(host.playbackSnapshot()["webMusicPhase"] == int(WebMusicDiagnostics::Phase::Ended));
    music.player.tick(4., true);
    CHECK(until([&] { return !music.player.loading && music.player.current["id"] == "102"; }));
    CHECK(music.player.actualQuality == "system" && music.player.state["audioVariant"].toString().isEmpty());
    hud.action("settings");
    hud.action("quality:open");
    hud.draw({}, 1600., 4.1, 1600.);
    CHECK(hasLabel(hud, "当前播放 · 跟随 Apple Music") && !hasLabel(hud, "当前播放 · 最高支持无损"));
    hud.closeModal();
    music.player.setMode("off");
    host.mediaControl("seek", 120000);
    CHECK(until([&] { return host.mediaState()["ended"].toInt() == 2; }));
    music.player.tick(4.5, true);
    music.player.toggle();
    const bool replay = until(
        [&] { return host.mediaState()["playing"].toBool() && host.mediaState()["position"].toInt() == 0; });
    if (!replay) {
        qCritical() << "regression: queue replay";
    }
    music.player.stop();
    CHECK(!music.player.state.contains("audioVariant") && music.player.actualQuality.isEmpty());
    CHECK(!host.mediaState()["playing"].toBool());
    hud.action("music:apple-import-netease");
    CHECK(hud.playlistImportVisible());
    host.offline = true;
    music.switchProvider("local");
    const bool closedOnSwitch = !hud.playlistImportVisible();
    hud.setPlaylistImportVisible(false);
    CHECK(!music.isAppleMusic() && !host.authenticated());
    CHECK(!music.player.state.contains("audioVariant"));
    CHECK(!host.playbackSnapshot().contains("webMusicPhase"));
    CHECK(!host.playbackSnapshot().contains("appleResponseCache"));
    CHECK(SettingsSchema::visible(*transition, settings));
    CHECK(host.preference("apple-smart-transition") == originalTransition);
    if (PlaybackCapabilities::tuningAvailable()) {
        CHECK(SettingsSchema::visible(*equalizer, settings));
        hud.action("tuning");
        CHECK(hud.modal == "tuning");
        hud.draw({}, 1600., 5., 1600.);
    }
    CHECK(!SettingsSchema::visible(*playlistSetting, settings) &&
          !SettingsSchema::visible(*favoriteSetting, settings));
    host.offline = false;
    music.switchProvider(WebMusic::Id);
    CHECK(until([&] { return !music.restoringAccount && music.uid == profile; }));
    hud.draw({}, 1600., 5.1, 1600.);
    CHECK(hud.modal.isEmpty());
    music.reloadPluginState();
    CHECK(music.isAppleMusic() && music.uid == profile);
    CHECK(checkLateCatalogQuality(host, music.player, legacy) == 0);
    music.discover->items = {track};
    hud.action("music:apple-import-netease");
    CHECK(hud.playlistImportVisible());
    music.search("expired", "song");
    CHECK(until([&] { return music.accountExpired && music.uid.isEmpty() && !music.restoringAccount; }));
    if (!closedOnSwitch || hud.playlistImportVisible()) {
        qCritical() << "apple import page still visible" << !closedOnSwitch << hud.playlistImportVisible();
        return 1;
    }
    CHECK(!host.authenticated() && host.preference("account-id-" + WebMusic::Id).isEmpty());
    hud.action("music:login");
    CHECK(until([&] { return host.authenticated() && !music.uid.isEmpty() && !music.personalLoading; }));
    CHECK(music.uid != profile);
    CHECK(music.player.current.isEmpty() && music.player.queue.isEmpty() && music.player.history.isEmpty() &&
          music.discover->items.isEmpty());
    CHECK(replay);
    CHECK(readWeb("search", searchArgs)["_metadataCacheHit"] != true);
    CHECK(readWeb("lyrics", lyricArgs)["_metadataCacheHit"] != true);
    latency.restart();
    music.choose(
        {{"kind", "song"}, {"provider", WebMusic::Id}, {"id", "9001"}, {"key", "apple.web:song:9001"}}, false,
        true);
    CHECK(until([&] { return !music.detailLoading && music.current["albumID"] == "9002"; }));
    CHECK(AppleProbe::elapsed("web.detail", latency));
    hud.closeModal();
    hud.draw({{"mode", "detail"}}, 1600., 6., 1600.);
    const auto tabs = QJsonDocument(hud.hits).toJson();
    CHECK(tabs.contains("tab:history") && tabs.contains("tab:comments"));
    CHECK(AppleProbe::measure("web.hud", 1, [&] {
        hud.draw({{"mode", "detail"}}, 1600., 6., 1600.);
        return !hud.hits.isEmpty();
    }));
    CHECK(AppleProbe::capturePage(hud, glyphs, host, "web.detail"));
    // 未播放的歌曲详情也可以展示目录支持的规格。
    CHECK(hasLabel(hud, "最高支持高解析度无损"));
    hud.action("tab:history");
    CHECK(until([&] { return music.albumLoaded && music.tracks.size() == 2; }));
    CHECK(music.current["albumDescription"].toString() == "Album notes" ||
          music.current["description"] == "Album notes");
    CHECK(music.tracks.last().toObject()["id"] == "9003");
    CHECK(hud.tab == "history" && AppleProbe::capturePage(hud, glyphs, host, "web.album"));
    hud.action("tab:overview");
    CHECK(hud.tab == "overview");
    // 走真实的资料库合并、游标更新和列表选择，覆盖宿主到界面之间的第二次 ID 重建。
    const QJsonObject largeFavorite{
        {"kind", "playlist"},   {"id", "library-large"},   {"key", "apple.web:playlist:library-large"},
        {"libraryId", "large"}, {"provider", "apple.web"}, {"appleFavorites", true},
        {"title", "喜爱歌曲"}};
    music.lists[3].append(largeFavorite);
    music.refreshArchive();
    CHECK(music.openArchiveCollection(largeFavorite));
    CHECK(until([&] { return music.directory && music.directory->songs.size() == 1800; }));
    CHECK(music.directory->ids.size() == 1800 && music.directory->cursor == 1800);
    CHECK(music.directory->item["trackCount"] == 1800 && !music.archiveTrackHasMore());
    CHECK(music.archiveSelectTrack(1799, false) && music.archiveTrackIndex() == 1799);
    CHECK(music.directory->songs.last().toObject()["id"] == "1800");
    const auto oldLyrics = host.cacheManager()->generation(WebResponseCache::Lyrics);
    const auto oldCatalog = host.cacheManager()->generation(WebResponseCache::Metadata);
    const auto otherSources = host.cacheManager()->generation("lyrics");
    hud.action("music:logout");
    CHECK(host.cacheManager()->generation(WebResponseCache::Lyrics) > oldLyrics);
    CHECK(host.cacheManager()->generation(WebResponseCache::Metadata) > oldCatalog);
    CHECK(host.cacheManager()->generation("lyrics") == otherSources);
    CHECK(!host.authenticated() && music.uid.isEmpty() &&
          host.preference("account-id-" + WebMusic::Id).isEmpty());
    host.offline = true;
    music.switchProvider("local");
    hud.action("onboarding:open");
    hud.action("onboarding:platform");
    const auto platforms = hud.state()["onboarding"].toObject()["platforms"].toArray();
    int cards = 0;
    for (const auto &platform : platforms) {
        const auto card = platform.toObject();
        if (card["id"] == WebMusic::Id) {
            CHECK(card["builtin"] == true && card["login"] == true && card["connected"] == false);
            ++cards;
        }
    }
    CHECK(cards == 1);
    host.offline = false;
    hud.action("onboarding:select:apple.web");
    CHECK(music.accountLoading);
    hud.action("onboarding:select:apple.web");
    CHECK(until([&] { return music.isAppleMusic() && !music.uid.isEmpty() && !music.personalLoading; }));
    CHECK(hud.modal.isEmpty() && music.qr.isEmpty() && !host.pluginEnabled(WebMusic::Id));
    hud.action("music:logout");
    host.offline = true;
    return 0;
}
}

bool checkWebMusicFrames();

int main(int argc, char **argv) {
#ifdef Q_OS_WIN
    // 让 CTest 捕获断言行号和子进程错误，stdout 仅用于传递服务地址。
    qputenv("QT_FORCE_STDERR_LOGGING", "1");
#endif
    qputenv("RHINE_DISABLE_PLATFORM_CREDENTIALS", "1");
    QGuiApplication app(argc, argv);
    QTemporaryDir root;
    CHECK(root.isValid() && AppStorage::initializePortable(root.path()).isEmpty());
    if (app.arguments().contains("--import-index")) {
        return checkImportIndex(root.path());
    }
    if (app.arguments().contains("--fixture-service")) {
        // 自己创建的便携目录有独立套接字，不连接或清理用户日常的播放服务。
        PlaybackService service(root.path(), {}, false);
        WebMusicTestAccess::install(service);
        const auto endpoint = PlaybackConnection::endpoint();
        CHECK(service.listen(endpoint));
        puts(endpoint.toUtf8().constData());
        fflush(stdout);
        return app.exec();
    }
    CHECK(AppleProbe::cacheChecks());
    const auto transport = checkTransport();
    const auto library = checkLibrary(root.path());
    const auto reconnect = checkReconnect(root.path());
    const auto review = checkReview(root.path());
    const auto remote = checkRemote(root.path());
    const auto pending = checkPendingProfile(root.path());
    const auto imports = checkImportUiAndCache(root.path());
    const bool frames = checkWebMusicFrames();
    CHECK(frames);
    CHECK(transport == 0 && library == 0 && reconnect == 0 && review == 0 && remote == 0);
    CHECK(pending == 0 && imports == 0);
    CHECK(AppleProbe::processUsage("web"));
    qInfo() << "Community WebMusic transport, credentials, controls and library passed";
    return 0;
}
