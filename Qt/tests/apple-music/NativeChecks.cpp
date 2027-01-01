#include "AppStorage.h"
#include "Glyphs.h"
#include "MusicLibrary.h"
#include "NativeHud.h"
#include "CacheProbe.h"
#include "HudProbe.h"
#include "SongProbe.h"
#include "SongWorkerProbe.h"
#include "ProviderRegistry.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTest>

#if !defined(USE_MUSICKIT_MOCK) || !defined(RHINE_MUSICKIT) || defined(RHINE_COMMUNITY_MUSICKIT_JS)
#error "Only run with the App Store offline mock"
#endif

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            qCritical() << "native check failed" << __LINE__ << #condition;                                  \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)

int main(int argc, char **argv) {
    qputenv("RHINE_DISABLE_PLATFORM_CREDENTIALS", "1");
    QTemporaryDir root;
    CHECK(root.isValid() && AppStorage::initializePortable(root.path()).isEmpty());
    QGuiApplication app(argc, argv);
    const auto directory = root.path();
    Host host(directory, true, nullptr, false, nullptr, directory + "/cache.sqlite",
              Host::CredentialStorage::MemoryOnly);
    ProviderRegistry::instance().load(directory, {});
    host.offline = false;
    MusicLibrary music(&host, {});
    Glyphs glyphs(qEnvironmentVariable("RHINE_RESOURCES"));
    CHECK(!glyphs.registeredFonts().families.value("regular").isEmpty());
    NativeHud hud(&host, &glyphs, &music, {});
    hud.reduced = true;
    CHECK(music.provider == "apple" && !host.authenticated());
    QElapsedTimer latency;
    latency.start();
    hud.action("music:login");
    CHECK(music.accountLoading);
    CHECK(QTest::qWaitFor([&] { return !music.accountLoading && !music.personalLoading; }, 5000));
    if (qgetenv("MUSICKIT_SCENARIO") == "denied") {
        CHECK(music.uid.isEmpty() && !host.authenticated());
        return 0;
    }
    CHECK(host.authenticated() && music.uid == "apple");
    CHECK(AppleProbe::elapsed("native.login", latency));
    const QJsonObject song{
        {"kind", "song"}, {"provider", "apple"}, {"id", "9001"}, {"key", "apple:song:9001"}};
    latency.restart();
    music.choose(song, false, true);
    CHECK(QTest::qWaitFor([&] { return !music.detailLoading; }, 5000));
    CHECK(music.current["albumID"] == "9002" && music.current["title"] == "夜航");
    CHECK(AppleProbe::elapsed("native.detail", latency));
    hud.closeModal();
    const auto draw = [&] {
        hud.draw({{"mode", "detail"}}, 1600., 6., 1600.);
        return !hud.hits.isEmpty();
    };
    CHECK(draw());
    const auto tabs = QJsonDocument(hud.hits).toJson();
    CHECK(tabs.contains("tab:history") && tabs.contains("tab:overview"));
    CHECK(AppleProbe::measure("native.hud", 1, draw));
    CHECK(AppleProbe::capturePage(hud, glyphs, host, "native.detail"));
    hud.action("tab:history");
    CHECK(QTest::qWaitFor([&] { return music.albumLoaded; }, 5000));
    CHECK(music.tracks.size() == 3 && music.trackIDs == QJsonArray({"9001", "9003", "9001"}));
    CHECK(hud.tab == "history" && AppleProbe::capturePage(hud, glyphs, host, "native.album"));
    hud.action("tab:overview");
    CHECK(hud.tab == "overview");
    CHECK(draw());
    latency.restart();
    music.player.play(music.current, music.tracks);
    CHECK(QTest::qWaitFor([&] { return !music.player.loading && host.mediaState()["playing"].toBool(); },
                          5000));
    CHECK(AppleProbe::elapsed("native.play", latency));
    CHECK(host.mediaState()["musicKitTrack"] == "9001");
    host.mediaControl("pause");
    CHECK(!host.mediaState()["playing"].toBool());
    host.mediaControl("seek", 4200);
    CHECK(host.mediaState()["position"].toInt() == 4200);
    host.mediaControl("resume");
    CHECK(host.mediaState()["playing"].toBool());
    music.player.stop();
    // 在磁盘回调有机会执行前清缓存。当前曲目的加载必须结算，也不能覆盖下一首。
    auto &lyrics = music.player.lyrics;
    auto next = song;
    next["id"] = "9003";
    next["key"] = "apple:song:9003";
    lyrics.load(next);
    CHECK(lyrics.status == "loading");
    bool cleared = false;
    lyrics.clearCache([&](QJsonArray) { cleared = true; });
    CHECK(QTest::qWaitFor([&] { return cleared; }, 3000));
    CHECK(lyrics.status != "loading");
    lyrics.load(next);
    CHECK(lyrics.status == "loading");
    host.clearCache();
    auto timed = song;
    timed["id"] = "101";
    timed["key"] = "apple:song:101";
    lyrics.load(timed);
    CHECK(QTest::qWaitFor([&] { return lyrics.status == "ready"; }, 3000));
    CHECK(lyrics.currentKey == LyricsController::trackKey(timed));
    CHECK(AppleProbe::nativeSongRequests());
    CHECK(AppleProbe::captureSong(qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT"),
                                  QCoreApplication::applicationDirPath() + "/../Resources/MockLibrary.json",
                                  "native"));
    CHECK(AppleProbe::cacheChecks());
    host.offline = true;
    CHECK(AppleProbe::processUsage("native"));
    qInfo() << "Native MusicKit Mock login, detail, album navigation and cache passed";
    return 0;
}
