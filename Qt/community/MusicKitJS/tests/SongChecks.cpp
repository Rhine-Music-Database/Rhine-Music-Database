#include "WebSongInfo.h"
#include "../../../tests/apple-music/SongProbe.h"
#include "WebMusic.h"
#include "../../../apple-music/SongDetails.h"
#include "WebMusicDiagnostics.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTimer>

using namespace AppleMusic::Song;

namespace AppleMusic {
struct SongInfoTestAccess {
    static void expire(SongInfo &info) {
        info.m_limited = QDeadlineTimer(0);
    }
};
}

namespace {
#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        if (!(expression)) {                                                                                 \
            qCritical() << "check failed" << __LINE__ << #expression;                                        \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

QJsonObject track(QString title = "晚风", QString artist = "Group") {
    return {{"title", title}, {"artist", artist},        {"album", "Archive"}, {"duration", 180000},
            {"kind", "song"}, {"provider", "apple.web"}, {"catalogId", "101"}, {"libraryId", "private"}};
}

QJsonObject candidate(QString name, QString artist = "Group", int delta = 0, int id = 1) {
    return {{"id", id},
            {"name", name},
            {"duration", 180000 + delta},
            {"artists", QJsonArray{QJsonObject{{"name", artist}}}},
            {"album", QJsonObject{{"name", "Archive"}}}};
}

using AppleProbe::recordings;

bool checkMatching() {
    const auto matches = [](QJsonObject input, QJsonObject song) {
        return !recordings(input, {song}).isEmpty();
    };
    const auto translated = candidate("晚风 Evening Wind", "Group", 1);
    CHECK(matches(track(), translated));
    CHECK(matches(track("晚风 Evening Wind"), candidate("Evening Wind")));
    CHECK(matches(track(), candidate("Evening Wind（晚风）", "Group", 100)));
    CHECK(matches(track("晚風"), candidate("晚风")));
    CHECK(matches(track("Flight, Pt. 2"), candidate("Flight Part.2")));
    CHECK(matches(track("晨曦【手游《星空》印象曲】"), candidate("晨曦")));
    CHECK(matches(track("Song", "角色（CV：小夏）"), candidate("Song", "小夏")));
    CHECK(matches(track("Song", "Role (Vo.Summer)"), candidate("Song", "Summer")));
    CHECK(matches(track("Song", "Mitsukiyo"), candidate("Song", "ミツキヨ")));
    CHECK(!matches(track(), candidate("晚风 Evening Wind", "Group", 101)));
    CHECK(!matches(track(), candidate("晚风", "Wrong artist")));
    CHECK(!matches(track(), candidate("晚风", "Group", 4001)));
    CHECK(!matches(track("Rain (feat. Guest)", "First"), candidate("Rain (feat. Guest)", "Second")));
    CHECK(!matches(track("Rain (feat. A)"), candidate("Rain (feat. B)")));
    CHECK(!matches(track(), candidate("晚风 Part 2")));
    CHECK(!matches(track("晚风 West"), translated));
    CHECK(!matches(track("City (Clean)"), candidate("City (Explicit)")));
    CHECK(matches(track("City (Clean)"), candidate("City [Clean]")));
    for (const auto *suffix : {" Live at Shanghai", " (Piano Solo)", " Another Remix by DJ",
                               " Acoustic Session", "（伴奏）", "（翻唱）"}) {
        auto variant = candidate(QStringLiteral("晚风") + suffix);
        variant["alias"] = QJsonArray{"晚风"};
        CHECK(!matches(track(), variant));
    }
    CHECK(recordings(track(), {translated, candidate("晚风 Other Wind", "Group", 1, 2)}).isEmpty());
    CHECK(recordings(track(), {translated, candidate("晚风", "Group", 20, 2)}).first() == "2");
    CHECK(recordings(track(), {candidate("晚风", "Group", 3600), candidate("晚风", "Group", 1, 3)}).first() ==
          "3");
    return true;
}

bool checkLyrics() {
    const auto xml = QByteArrayLiteral(R"(<tt><head><amll:meta key="appleMusicId" value="101"/>
        <translation xml:lang="zh-Hans"><text for="L1">测试译文</text></translation></head>
        <body><p begin="00:02" itunes:key="L1"><span begin="2" end="2.5">二</span>
        <span ttm:role="x-roman">ignored</span></p><p begin="00:01">一</p></body></tt>)");
    const auto doc = ttml(xml, "101");
    CHECK(doc["timing"] == "word" && doc["plainText"] == "一\n二");
    const auto second = doc["lines"].toArray().at(1).toObject();
    CHECK(second["translation"] == "测试译文");
    CHECK(second["words"].toArray().at(0).toObject()["endMs"] == 2500);
    CHECK(ttml(xml, "102").isEmpty());
    CHECK(ttml("<!DOCTYPE tt><tt><p begin=\"1\">x</p></tt>", "101").isEmpty());
    CHECK(ttml("<tt><p begin=\"NaN\">x</p></tt>", "101").isEmpty());
    CHECK(ttml("<tt><p begin=\"0\">x", "101").isEmpty());
    const auto timed = lrc("[offset:-150]\n[00:01.1][00:03]测试", "netease", {}, "[00:01.10]译文");
    CHECK(timed["offsetMs"] == -150 && timed["lines"].toArray().size() == 2);
    CHECK(timed["lines"].toArray().first().toObject()["translation"] == "译文");
    CHECK(!timed["lines"].toArray().last().toObject().contains("translation"));
    auto choice = QJsonObject{{"trackName", "晚风"},
                              {"artistName", "Group"},
                              {"duration", 180},
                              {"syncedLyrics", "[00:01]合成测试"}};
    CHECK(bestLyrics(track(), {choice})["source"] == "lrclib");
    choice["duration"] = 185;
    CHECK(bestLyrics(track(), {choice}).isEmpty());
    choice["duration"] = 180;
    choice["trackName"] = "晚风 Live";
    CHECK(bestLyrics(track(), {choice}).isEmpty());
    return true;
}

bool checkRouting() {
    QStringList hosts;
    QList<WebSongInfo::Received> network;
    WebSongInfo info([&](const auto &request, auto receive) {
        if (request.url().toString().contains("private") || request.url().scheme() != "https" ||
            request.hasRawHeader("Authorization") || request.hasRawHeader("Cookie")) {
            qFatal("Unexpected private information");
        }
        hosts.append(request.url().host());
        network.append(receive);
    });
    int completions = 0;
    QString problem;
    QJsonValue result;
    const auto done = [&](QJsonValue value, QString error) {
        ++completions;
        problem = error;
        result = value;
    };
    info.request("lyrics", {track(), "auto", false}, done);
    for (int i = 0; i < 4; ++i) {
        CHECK(network.size() == 1);
        network.takeFirst()(404, {});
    }
    CHECK(hosts.last() == "lrclib.net" && network.size() == 1);
    network.takeFirst()(200, "[]");
    CHECK(hosts.last() == "music.163.com" && network.size() == 1);
    info.request("wiki", {track()}, done);
    info.request("comments", {track(), "private", "hot", 0, ""}, done);
    CHECK(network.size() == 1);
    network.takeFirst()(200, R"({"result":{"songs":[{"id":1,"name":"晚风","artists":[{"name":"Group"}]}]}})");
    CHECK(network.size() == 3);
    info.clear();
    CHECK(completions == 3 && !problem.isEmpty());
    for (const auto &reply : network) {
        reply(200, "{}");
    }
    CHECK(completions == 3);
    network.clear();
    info.request("lyrics", {track(), "lrclib", false}, done);
    CHECK(network.size() == 1 && hosts.last() == "lrclib.net");
    network.takeFirst()(200, QByteArray(2000001, 'x'));
    CHECK(!problem.isEmpty() && network.isEmpty());
    auto privateTrack = track();
    privateTrack.remove("catalogId");
    privateTrack["id"] = "library-private";
    info.request("lyrics", {privateTrack, "amll", false}, done);
    CHECK(problem.isEmpty() && result.toObject().isEmpty() && network.isEmpty());
    info.request("lyrics", {track(), "netease", false}, done);
    CHECK(network.size() == 1);
    network.takeFirst()(429, {});
    CHECK(problem.contains("受限") && network.isEmpty());
    info.request("wiki", {track()}, done);
    CHECK(problem.contains("受限") && network.isEmpty());
    privateTrack["provider"] = "local";
    info.request("wiki", {privateTrack}, done);
    CHECK(!problem.isEmpty() && network.isEmpty());
    return true;
}

bool checkAlternateReleases() {
    // 同一次搜索先返回跨文字署名，后一个查询提供明确署名。应优先后者。
    RecordingMatches names;
    const auto input = track("Test Title", "Mitsukiyo");
    names.append(input, {candidate("Test Title", "ミツキヨ")});
    CHECK(!names.confident() && names.ids() == QStringList{"1"});
    CHECK(names.confident(true));
    names.append(input, {candidate("Test Title", "Mitsukiyo", 100, 2)});
    CHECK(names.confident() && names.ids().first() == "2");
    const auto bilingual = queries(track("晚风 Evening Wind"));
    CHECK(bilingual.contains("晚风") && bilingual.contains("evening wind"));
    CHECK(recordings(track("Evening"), {candidate("Evening Wind（晚风）")}).isEmpty());

    QStringList requests;
    bool withLyrics = true;
    int searches = 0;
    WebSongInfo info([&](const auto &request, auto receive) {
        const auto url = request.url();
        if (url.path() == "/api/search/get/web") {
            ++searches;
            const auto q = QUrlQuery(url).queryItemValue("s", QUrl::FullyDecoded);
            requests.append(q);
            QJsonArray songs{candidate("晚风")};
            if (q == "晚风") {
                songs.append(candidate("晚风 Live", "Group", 0, 2));
                songs.append(candidate("晚风", "Group", 300, 3));
            }
            receive(200, QJsonDocument(QJsonObject{{"result", QJsonObject{{"songs", songs}}}}).toJson());
        } else if (url.path() == "/api/song/lyric") {
            const auto id = QUrlQuery(url).queryItemValue("id");
            requests.append(id);
            receive(200,
                    id == "3" && withLyrics ? R"({"lrc":{"lyric":"[00:01]测试"}})" : R"({"nolyric":true})");
        } else if (url.path() == "/api/song/play/about/block/page") {
            requests.append("wiki-" + QUrlQuery(url).queryItemValue("songId"));
            receive(200, R"({"data":{"blocks":[]}})");
        } else {
            qFatal("Unexpected lookup");
        }
    });
    int completions = 0;
    QJsonObject result;
    QString problem;
    const auto done = [&](QJsonValue value, QString error) {
        ++completions;
        result = value.toObject();
        problem = error;
    };
    info.request("wiki", {track()}, done);
    CHECK(completions == 1 && searches == 1 && requests.last() == "wiki-1");
    info.request("lyrics", {track(), "netease", false}, done);
    CHECK(completions == 2 && searches == 2 && problem.isEmpty());
    CHECK(result["sourceTrackId"] == "3" && requests.count("1") == 1 && !requests.contains("2"));
    info.request("wiki", {track()}, done);
    CHECK(searches == 2 && requests.last() == "wiki-1");
    withLyrics = false;
    info.request("lyrics", {track(), "netease", true}, done);
    CHECK(searches == 4 && problem.isEmpty() && result.isEmpty());
    info.request("wiki", {track()}, done);
    CHECK(completions == 5 && searches == 5);
    return true;
}

bool checkSupersededLyrics() {
    QList<WebSongInfo::Received> jobs;
    int cancelled = 0;
    WebSongInfo info([&](const auto &, auto done) { jobs.append(done); });
    const auto answer = [&](QJsonValue, QString error) { cancelled += !error.isEmpty(); };
    info.request("lyrics", {track(), "auto"}, answer);
    info.request("lyrics", {track("Second"), "auto"}, answer);
    CHECK(jobs.size() == 2);
    jobs.takeFirst()(404, {});
    CHECK(jobs.size() == 1 && cancelled == 1);
    jobs.takeFirst()(200, R"(<tt><body><p begin="00:01">test</p></body></tt>)");
    CHECK(jobs.isEmpty() && cancelled == 1);
    info.request("lyrics", {track(), "netease"}, answer);
    info.request("wiki", {track()}, answer);
    info.request("lyrics", {track("Third"), "amll"}, answer);
    CHECK(jobs.size() == 2);
    jobs.takeFirst()(200, R"({"result":{"songs":[{"id":1,"name":"晚风","artists":[{"name":"Group"}]}]}})");
    CHECK(jobs.size() == 2 && cancelled == 2);
    info.clear();
    return true;
}

bool checkMissingRecording() {
    int searches = 0;
    WebSongInfo info([&](const auto &, auto done) {
        ++searches;
        done(200, R"({"result":{"songCount":0}})");
    });
    const auto ignore = [](QJsonValue, QString) {};
    info.request("wiki", {track()}, ignore);
    const int before = searches;
    info.request("lyrics", {track(), "netease", false}, ignore);
    CHECK(before > 0 && searches == before);
    info.request("lyrics", {track(), "netease", true}, ignore);
    CHECK(searches == 2 * before);
    return true;
}

bool checkFallbackStops() {
    for (const bool firstMirror : {true, false}) {
        int mirrors = 0, lrclib = 0, netease = 0;
        QString source;
        WebSongInfo info([&](const auto &request, auto answer) {
            if (request.url().host() == "music.163.com") {
                ++netease;
                answer(404, {});
            } else if (request.url().host() == "lrclib.net") {
                ++lrclib;
                answer(
                    200,
                    R"([{"trackName":"晚风","artistName":"Group","duration":180,"syncedLyrics":"[00:01]合成测试"}])");
            } else {
                ++mirrors;
                if (firstMirror) {
                    answer(200, R"(<tt><body><p begin="00:01">test</p></body></tt>)");
                } else {
                    answer(404, {});
                }
            }
        });
        info.request("lyrics", {track(), "auto"},
                     [&](QJsonValue result, QString) { source = result.toObject()["source"].toString(); });
        CHECK(source == (firstMirror ? "amll" : "lrclib"));
        CHECK(netease == 0 && mirrors == (firstMirror ? 1 : 4) && lrclib == int(!firstMirror));
    }
    return true;
}

bool checkBurst() {
    QList<WebSongInfo::Received> jobs;
    int completed = 0;
    WebSongInfo info([&](const auto &, auto done) { jobs.append(done); });
    for (int i = 0; i < 12; ++i) {
        info.request("wiki", {track(QString::number(i))}, [&](QJsonValue, QString error) {
            if (error.contains("受限")) {
                ++completed;
            }
        });
    }
    CHECK(jobs.size() == 3);
    while (!jobs.isEmpty()) {
        jobs.takeFirst()(200, R"({"code":405})");
    }
    CHECK(completed == 12);
    info.request("wiki", {track("limited")}, [&](QJsonValue, QString error) {
        if (error.contains("受限")) {
            ++completed;
        }
    });
    CHECK(jobs.isEmpty() && completed == 13);
    AppleMusic::SongInfoTestAccess::expire(info);
    info.request("wiki", {track("retry")}, [&](QJsonValue, QString error) {
        if (error.contains("受限")) {
            ++completed;
        }
    });
    CHECK(jobs.size() == 1);
    jobs.takeFirst()(406, {});
    CHECK(completed == 14);
    return true;
}

bool checkDuplicateLyrics() {
    WebMusic music("", "", [] {});
    QList<WebSongInfo::Received> jobs;
    WebSongInfo info([&](const auto &, auto answer) { jobs.append(answer); });
    auto song = track();
    song["id"] = "101";
    int received = 0;
    for (int i = 0; i < 2; ++i) {
        info.dispatch(music, nullptr, "lyrics", {{"args", QJsonArray{song, "auto", false}}},
                      [&](QJsonObject result, QString error) {
                          if (error.isEmpty() && result["body"].toObject()["code"] == 200) {
                              ++received;
                          }
                      });
    }
    CHECK(jobs.size() == 1);
    jobs.takeFirst()(200, R"(<tt><body><p begin="00:01">test</p></body></tt>)");
    CHECK(received == 2);
    return true;
}

bool checkNativeCache() {
    WebResponseCache cache;
    QString scope = "one";
    const auto read = [&](const QString &op, const QJsonArray &args, bool force = false, bool fail = false) {
        bool hit = false;
        cache.request(
            nullptr, scope, op, args, force,
            [&](auto deliver) {
                deliver(
                    {{"body", QJsonObject{{"code", fail ? 503 : 200},
                                          {"value", QJsonObject{{"ok", true}, {"items", QJsonArray{}}}}}}},
                    {});
            },
            [&](QJsonObject result, QString) { hit = result["_metadataCacheHit"].toBool(); });
        return hit;
    };
    const QJsonArray playlist{
        QJsonObject{{"kind", "playlist"}, {"id", "library-p.1"}, {"lastModifiedDate", "v1"}}};
    const QJsonArray newer{
        QJsonObject{{"kind", "playlist"}, {"id", "library-p.1"}, {"lastModifiedDate", "v2"}}};
    const auto listing = [&](QJsonArray items, int offset) {
        cache.request(
            nullptr, scope, "userPlaylists", {scope, offset}, true,
            [&](auto deliver) {
                deliver({{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{{"items", items}}}}}}, {});
            },
            [](auto, auto) {});
    };
    CHECK(!read("detail", playlist) && !read("detail", playlist));
    listing(playlist, 0);
    CHECK(read("userPlaylists", {scope}));
    CHECK(!read("detail", playlist) && read("detail", playlist) && !read("detail", newer));
    // 同一编号的不同类型、资料库映射和系统喜爱标记必须生成独立的详情键。
    const QJsonArray detail{QJsonObject{{"kind", "song"}, {"id", "101"}}};
    CHECK(!read("detail", detail) && read("detail", detail));
    CHECK(!read("detail", {QJsonObject{{"kind", "album"}, {"id", "101"}}}));
    CHECK(!read("detail", {QJsonObject{{"kind", "song"}, {"id", "101"}, {"libraryId", "i.x"}}}));
    CHECK(!read("detail", {QJsonObject{{"kind", "song"}, {"id", "101"}, {"appleFavorites", true}}}));
    CHECK(read("detail", detail));
    listing({}, 50);
    CHECK(read("detail", playlist));
    CHECK(read("userPlaylists", {scope, 50}));
    WebResponseCache::Reply latePage;
    cache.request(
        nullptr, scope, "userPlaylists", {scope, 100}, false,
        [&](auto deliver) { latePage = std::move(deliver); }, [](auto, auto) {});
    CHECK(bool(latePage));
    listing({}, 0);
    latePage({{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{{"items", playlist}}}}}}, {});
    CHECK(!read("userPlaylists", {scope, 50}));
    CHECK(!read("detail", playlist));
    for (const auto &op :
         {"artistAlbums", "trackPage", "userPlaylists", "likedSongs", "likedAlbums", "songs", "search"}) {
        CHECK(!read(op, {"101", 0}) && read(op, {"101", 0}));
        CHECK(!read(op, {"101", 1}) && !read(op, {"101", 0}, true));
    }
    const auto baseline = cache.counters();
    CHECK(!read("search", {"stats"}));
    CHECK(read("search", {"stats"}));
    CHECK(!read("search", {"stats"}, true));
    const auto report = WebMusicDiagnostics::cacheReport(cache.counters(), baseline);
    CHECK(report["metadata"].toObject()["hitRate"].toDouble() == 0.5);
    CHECK(report["metadata"].toObject()["bypasses"] == 1);
    CHECK(report["lyrics"].toObject()["hitRate"].isNull());
    CHECK(!QJsonDocument(report).toJson().contains("stats"));
    CHECK(WebMusicDiagnostics::cacheSummary({}).contains("歌词 —"));
    CHECK(!read("search", {"retry"}, false, true) && !read("search", {"retry"}));
    CHECK(!read("account", {}) && !read("account", {}));
    CHECK(!read("playback", {"101"}) && !read("playback", {"101"}));
    CHECK(!read("mutate", {}) && !read("mutate", {}));
    scope = "two";
    CHECK(!read("detail", playlist) && !read("detail", playlist));
    WebResponseCache::Reply late;
    int settled = 0;
    cache.request(
        nullptr, scope, "search", {"pending"}, false, [&](auto done) { late = done; },
        [&](QJsonObject, QString) { ++settled; });
    cache.invalidateCatalog(nullptr);
    late({{"body", QJsonObject{{"code", 200}, {"value", QJsonArray{1}}}}}, {});
    CHECK(settled == 1 && !read("search", {"pending"}) && !read("detail", playlist));
    return true;
}

bool checkWindow() {
    int started = 0, completed = 0;
    QEventLoop wait;
    WebSongInfo info([&](const auto &, auto receive) {
        ++started;
        receive(200, R"({"result":{"songCount":0}})");
    });
    for (int i = 0; i < 8; ++i) {
        info.request("wiki", {track("Fixture" + QString::number(i))}, [&](QJsonValue, QString) {
            if (++completed == 8) {
                wait.quit();
            }
        });
    }
    CHECK(started == 12 && completed < 8);
    QTimer::singleShot(4000, &wait, &QEventLoop::quit);
    wait.exec();
    CHECK(completed == 8 && started > 12);
    return true;
}

bool checkDiagnostics() {
    using namespace WebMusicDiagnostics;
    CHECK(phase({}) == Phase::Idle);
    CHECK(phase({{"requested", true}}) == Phase::Starting);
    CHECK(phase({{"playing", true}, {"buffering", true}}) == Phase::Buffering);
    const auto failed = snapshot({{"error", "private"}, {"title", "private"}, {"position", 0.0}});
    CHECK(failed["webMusicPhase"] == int(Phase::Failed) && !failed.contains("durationMs"));
    CHECK(!QJsonDocument(failed).toJson().contains("private"));
    CHECK(!details(failed.toVariantMap()).contains("0 Hz"));
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (app.arguments().size() == 3 && app.arguments()[1] == "--baseline") {
        const auto root = qEnvironmentVariable("RHINE_APPLE_P0_OUTPUT");
        return !root.isEmpty() && AppleProbe::captureSong(root, app.arguments()[2], "web") ? 0 : 1;
    }
    const bool cancellation = checkSupersededLyrics();
    const bool missing = checkMissingRecording();
    const bool burst = checkBurst();
    return cancellation && missing && burst && checkFallbackStops() && checkMatching() && checkLyrics() &&
                   checkRouting() && checkAlternateReleases() && checkDuplicateLyrics() &&
                   checkNativeCache() && checkWindow() && checkDiagnostics()
               ? 0
               : 1;
}
