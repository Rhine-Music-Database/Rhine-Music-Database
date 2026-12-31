#include "AppStorage.h"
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
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

namespace {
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
    const auto large = [&](QString suffix) {
        return request(service, "detail",
                       {QJsonObject{{"kind", "playlist"},
                                    {"id", "library-large" + suffix},
                                    {"libraryId", "large" + suffix}}});
    };
    CHECK(large("-bad")["code"] == 503);
    const auto complete = large("")["value"].toArray();
    const auto tracks = complete.at(1).toArray();
    CHECK(tracks.size() == 1800 && tracks.at(50).toObject()["id"] == "51");
    CHECK(tracks.last().toObject()["title"].toString() == QString(240, QChar(0x6D4B)));
    CHECK(complete.at(2).toArray().size() == 1800 && complete.at(2).toArray().last() == "1800");
    CHECK(request(service, "search", {"token"})["code"] == 503 && service.authorized());
    CHECK(request(service, "mutate", {"/unsupported"})["verification"] == "unconfirmed");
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
    CHECK(endpoint.startsWith("/tmp/rhine-playback-") && endpoint != PlaybackConnection::endpoint());
    PlaybackConnection service;
    CHECK(service.connectToService(endpoint));
    CHECK(service.call("hello")["protocol"] == PlaybackConnection::ProtocolVersion);
    CHECK(service.call("attach", {{"pid", QCoreApplication::applicationPid()}})["existing"] == false);
    Host host(directory, false, nullptr, false, &service, {}, Host::CredentialStorage::MemoryOnly);
    MusicLibrary music(&host, {});
    music.switchProvider(WebMusic::Id);
    CHECK(music.isAppleMusic() && !host.authenticated());
    music.startLogin();
    CHECK(until([&] {
        return host.authenticated() && !music.uid.isEmpty() && !music.accountLoading &&
               !music.personalLoading && !music.lists[2].isEmpty();
    }));
    const auto profile = music.uid;
    CHECK(!QUuid(profile).isNull() && host.preference("account-id-" + WebMusic::Id) == profile);
    music.search("fixture", "song");
    CHECK(until([&] { return !music.searchLoading && music.lists[0].size() == 2; }));
    music.player.play(music.lists[0].first().toObject(), music.lists[0]);
    CHECK(until([&] {
        return service.snapshot()["current"].toObject()["id"] == "101" &&
               service.snapshot()["state"].toObject()["playing"].toBool();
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
    CHECK(diagnostics["webMusicPhase"] == int(WebMusicDiagnostics::Phase::Playing));
    CHECK(!diagnostics.contains("sampleRateHz") && !diagnostics.contains("dspRequested"));
    const auto details = WebMusicDiagnostics::details(diagnostics.toVariantMap());
    CHECK(details.contains("音频输出链路 · 播放中"));
    CHECK(details.contains("\nMusicKit JS → WKWebView → macOS 系统输出\n"));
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
    music.switchProvider("local");
    CHECK(!host.hasCredential(WebMusic::Id) && !service.snapshot()["state"].toObject()["playing"].toBool());
    CHECK(until([&] { return !host.playbackSnapshot().contains("webMusicPhase"); }));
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
    music.startLogin();
    CHECK(until([&] { return !music.accountLoading && music.uid == id; }));
    CHECK(!music.webSessionPending() && music.keyword == "before disconnect");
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
                   return p["total"].toInt() == 52 && !p["discovering"].toBool();
               },
               18000),
           "background playlist offsets 0 and 50");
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

int checkLibrary(const QString &directory) {
    Host host(directory, true, nullptr, false, nullptr, directory + "/web-test.sqlite",
              Host::CredentialStorage::MemoryOnly);
    WebMusicTestAccess::install(host);
    auto &registry = ProviderRegistry::instance();
    auto forged = WebMusic::descriptor();
    forged["display"] = QJsonObject{{"name", "Plugin"}};
    registry.load(directory, {QJsonObject{{"manifest", forged}}});
    CHECK(registry.contains(WebMusic::Id) && !registry.contains("apple"));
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
    hud.action("music:login");
    CHECK(hud.modal.isEmpty() && music.qr.isEmpty() && music.accountLoading);
    CHECK(until([&] { return !music.accountLoading && !music.personalLoading; }));
    CHECK(!QUuid(music.uid).isNull() && host.authenticated() && music.nickname == "Apple Music");
    const auto profile = music.uid;
    CHECK(host.preference("account-id-" + WebMusic::Id) == profile && music.canCreatePlaylist());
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
    music.player.play(track, music.lists[0]);
    CHECK(until([&] { return !music.player.loading && host.mediaState()["playing"].toBool(); }));
    CHECK(!music.player.cachedPlayback && music.player.analysisBlocked);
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
    CHECK(!host.mediaState()["playing"].toBool());
    host.offline = true;
    music.switchProvider("local");
    CHECK(!music.isAppleMusic() && !host.authenticated());
    CHECK(!host.playbackSnapshot().contains("webMusicPhase"));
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
    music.player.play(track, QJsonArray{track});
    CHECK(until([&] { return host.mediaState()["playing"].toBool() && !music.player.loading; }));
    music.discover->items = {track};
    music.search("expired", "song");
    CHECK(until([&] { return music.accountExpired && music.uid.isEmpty() && !music.restoringAccount; }));
    CHECK(!host.authenticated() && host.preference("account-id-" + WebMusic::Id).isEmpty());
    hud.action("music:login");
    CHECK(until([&] { return host.authenticated() && !music.uid.isEmpty() && !music.personalLoading; }));
    CHECK(music.uid != profile);
    CHECK(music.player.current.isEmpty() && music.player.queue.isEmpty() && music.player.history.isEmpty() &&
          music.discover->items.isEmpty());
    CHECK(replay);
    CHECK(readWeb("search", searchArgs)["_metadataCacheHit"] != true);
    CHECK(readWeb("lyrics", lyricArgs)["_metadataCacheHit"] != true);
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

int main(int argc, char **argv) {
    qputenv("RHINE_DISABLE_PLATFORM_CREDENTIALS", "1");
    QGuiApplication app(argc, argv);
    QTemporaryDir root;
    CHECK(root.isValid() && AppStorage::initializePortable(root.path()).isEmpty());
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
    const auto transport = checkTransport();
    const auto library = checkLibrary(root.path());
    const auto reconnect = checkReconnect(root.path());
    const auto review = checkReview(root.path());
    const auto remote = checkRemote(root.path());
    CHECK(transport == 0 && library == 0 && reconnect == 0 && review == 0 && remote == 0);
    qInfo() << "Community WebMusic transport, credentials, controls and library passed";
    return 0;
}
