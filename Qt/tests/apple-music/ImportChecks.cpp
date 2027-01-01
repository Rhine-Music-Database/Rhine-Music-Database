#include "PlaylistOut.h"
#include "PlaylistImport.h"
#include <QTimer>
#include <QTest>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QUrlQuery>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            qCritical() << "Apple import" << __LINE__ << #condition;                                         \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

namespace {
using namespace AppleMusic;
QByteArray canonical() {
    return R"JSON({"success":true,"data":{"generator":"PlaylistOut","name":"我的最爱 & 精选","platform":"netease","id":"123","trackCount":12,"isPartial":true,"tracks":[{"index":1,"title":"晴天","artist":"周杰伦, 阿信","album":"叶惠美","id":"1001","isrc":"twk970300103","durationMs":269000}]}})JSON";
}

bool parser() {
    QString error;
    const QString share = "分享歌单「夜间 + ♪」https://music.163.com/#/playlist?id=123456789&x=+（复制打开）";
    const auto request = PlaylistOut::request(" " + share + " ", error, "0.4.0");
    CHECK(error.isEmpty() && request.url().host() == "playlistout-api.lengxiqwq.com");
    CHECK(request.url().path() == "/api/v1/resolve" && request.url().toEncoded().contains("%2B"));
    CHECK(QUrlQuery(request.url()).queryItemValue("q", QUrl::FullyDecoded) == share);
    CHECK(request.rawHeader("Accept") == "application/json, text/plain, */*");
    CHECK(request.rawHeader("User-Agent") == "PlaylistOut-RhineMusicDatabase/0.4.0 (mobile; ios)");
    CHECK(request.rawHeader("X-PlaylistOut-Client-Type") == "plugin");
    CHECK(request.rawHeader("X-PlaylistOut-Client-Id") == "rhine-music-database");
    CHECK(request.rawHeader("X-PlaylistOut-Client-Version") == "0.4.0");
    CHECK(request.rawHeader("X-PlaylistOut-Device-Class") == "mobile" &&
          request.rawHeader("X-PlaylistOut-Host") == "ios");
    CHECK(!request.hasRawHeader("Cookie") && !request.hasRawHeader("Authorization") &&
          !request.hasRawHeader("Music-User-Token"));
    const auto other =
        PlaylistOut::request(share, error, "invalid version", " https://resolver.example.com/v2/resolve ");
    CHECK(other.url().host() == "resolver.example.com" && other.url().path() == "/v2/resolve");
    CHECK(other.rawHeader("X-PlaylistOut-Client-Version") == "0.4.0");
    for (const auto *bad :
         {"", "http://resolver.example.com/x", "https://", "https://user@resolver.example.com"}) {
        CHECK(PlaylistOut::request(share, error, {}, bad).url().host() == request.url().host());
    }
    CHECK(PlaylistOut::request("  ", error).url().isEmpty() && !error.isEmpty());
    CHECK(!PlaylistOut::request(QString("🎵").repeated(2048), error).url().isEmpty());
    CHECK(PlaylistOut::request(QString("🎵").repeated(2049), error).url().isEmpty() && !error.isEmpty());
    const auto list = PlaylistOut::parse(canonical(), 200, 0, error);
    CHECK(error.isEmpty() && list.name == "我的最爱 & 精选" && list.platform == "netease");
    CHECK(list.declared == 12 && list.truncated && list.tracks.size() == 1);
    const auto song = list.tracks.first().toObject();
    CHECK(song["sourceId"] == "1001" && song["duration"] == 269000 && song["isrc"] == "TWK970300103");
    CHECK(song["artists"] == QJsonArray({"周杰伦", "阿信"}));
    const auto old = PlaylistOut::parse(
        R"JSON({"name":"Legacy List","tracks":[{"id":2002,"name":"稻香","artists":["周杰倫"],"albumObj":{"name":"魔杰座"},"duration":223000}]})JSON",
        200, 0, error);
    const auto first = old.tracks.at(0).toObject();
    CHECK(!old.truncated && old.name == "Legacy List" && first["title"] == "稻香" &&
          first["sourceId"] == "2002");
    CHECK(first["artists"] == QJsonArray({"周杰倫"}) && first["album"] == "魔杰座" &&
          first["duration"] == 223000);
    const auto live = PlaylistOut::parse(
        R"JSON({"success":true,"data":{"kind":"playlist","platform":"netease","result":{"platform":"netease","id":"18758868877","name":"Applemusic","trackCount":486,"tracks":[{"index":1,"title":"冰湖的凯旋礼 Triumph on the Ice","artist":"HOYO-MiX","album":"原神-悯宥慈怜之垠 Where Mercy Endures","id":"3437733165","durationMs":232272}]}}})JSON",
        200, 0, error);
    CHECK(live.id == "18758868877" && live.name == "Applemusic" && live.platform == "netease");
    CHECK(live.declared == 486 && live.truncated &&
          live.tracks.at(0).toObject()["title"] == "冰湖的凯旋礼 Triumph on the Ice");
    const auto alias =
        PlaylistOut::parse(
            R"({"tracks":[{"name":"X","alias":[" X ","Y"],"tns":["Y","Z"],"artists":[{"name":"A","alia":["B"]}],"rawIds":{"isrc":" ab "},"duration":-1}]})",
            200, 0, error)
            .tracks.at(0)
            .toObject();
    CHECK(alias["aliases"] == QJsonArray({"Y", "Z"}) && alias["artistAliases"] == QJsonArray({"B"}));
    CHECK(alias["isrc"] == "AB" && alias["duration"] == 0);
    for (int status : {0, 400, 429, 503, 200}) {
        const auto bad =
            PlaylistOut::parse(R"({"success":false,"error":{"message":"private"}})", status, 17, error);
        CHECK(bad.tracks.isEmpty() && !error.isEmpty() && !error.contains("private"));
        if (status == 429) {
            CHECK(error.contains("17 秒"));
        }
        if (status == 503) {
            CHECK(error.contains("503"));
        }
    }
    for (const auto *broken : {"not json", R"({"data":{"kind":"song","result":{"id":"1"}}})",
                               R"({"tracks":[1]})", R"({"tracks":[]})", R"({"tracks":[{"title":"  "}]})"}) {
        CHECK(PlaylistOut::parse(broken, 200, 0, error).tracks.isEmpty() && !error.isEmpty());
    }
    CHECK(PlaylistOut::parse(QByteArray(PlaylistOut::MaxBytes + 1, ' '), 200, 0, error).tracks.isEmpty() &&
          error.contains("体积"));
    return true;
}
QJsonObject source(int i, bool isrc = true) {
    const auto title = "Recording " + QString::number(i);
    QJsonObject row{{"title", title},
                    {"artist", "Group"},
                    {"album", "Archive"},
                    {"duration", 180000},
                    {"id", QString::number(i)}};
    if (isrc) {
        row["isrc"] = QString("ID%1").arg(i, 6, 10, QChar('0'));
    }
    return row;
}

QJsonObject success(QJsonValue value = true) {
    return {{"code", 200}, {"value", value}};
}

struct Fixture {
    QJsonArray input;
    QJsonArray updates;
    QStringList calls;
    QStringList writes;
    QStringList library;
    QSet<QString> existing;
    QSet<QString> missing;
    QSet<QString> fail;
    QJsonArray supplement;
    QString reject;
    QString breakAt;
    QJsonObject response;
    bool missBatch = false;
    bool ambiguous = false;
    bool native = false;
    bool duplicate = false;
    int throttle = 0;
    QList<int> readFailures;
    bool hold = false;
    bool failTarget = false;
    int pending = 0;
    int peak = 0;
    PlaylistImport::Reply late;
    QJsonObject result;
    PlaylistImport task;

    void dispatch(QString op, QJsonArray args, PlaylistImport::Reply done) {
        const auto action = op == "importTracks" ? args.first().toString() : op;
        calls.append(action);
        if (action == breakAt) {
            done(response);
            return;
        }
        const auto payload = args.at(1).toObject();
        const auto ids = payload["ids"].toArray();
        if (action == "isrc") {
            QJsonArray rows;
            const auto codes = payload["codes"].toArray();
            if (codes.size() > 25) {
                qFatal("ISRC limit");
            }
            if (missBatch && codes.size() > 1) {
                done({{"code", 400}});
                return;
            }
            for (const auto &value : codes) {
                const auto i = value.toString().mid(2).toInt();
                auto row = source(i);
                if (i == 77) {
                    row["title"] = "Recording 77 (Live)";
                }
                rows.append(row);
            }
            done(success(rows));
        } else if (action == "search") {
            const auto term = payload["term"].toString();
            if (hold) {
                late = done;
                return;
            }
            const auto i = term.section(' ', 1, 1).toInt();
            QJsonArray rows;
            if (i && !missing.contains(QString::number(i))) {
                auto row = source(i);
                if (i == 23) {
                    row["isrc"] = source(22)["isrc"];
                }
                rows.append(row);
            }
            peak = qMax(peak, ++pending);
            QTimer::singleShot(i % 3 == 1 ? 8 : 1, &task, [this, done, rows] {
                --pending;
                done(success(rows));
            });
        } else if (action == "likedState") {
            if (!readFailures.isEmpty()) {
                done({{"code", 503}, {"status", readFailures.takeFirst()}});
                return;
            }
            if (failTarget) {
                done({{"code", 400}, {"message", "read failed"}});
                return;
            }
            QJsonObject states;
            const auto ids = args.at(0).toArray();
            if (ids.isEmpty() || ids.size() > 50) {
                qFatal("favorite request must contain 1 to 50 song IDs");
            }
            for (const auto &id : ids) {
                states[id.toString()] = existing.contains(id.toString()) ? "subscribed" : "not-subscribed";
            }
            done(success(states));
        } else if (action == "userPlaylists") {
            if (!args.at(1).toInt()) {
                done(success(
                    QJsonObject{{"items", QJsonArray{}}, {"rawCount", 50}, {"total", 101}, {"more", true}}));
            } else if (args.at(1) == 50) {
                done(success(
                    QJsonObject{{"items", QJsonArray{}}, {"rawCount", 50}, {"total", 100}, {"more", false}}));
            } else {
                if (args.at(1) != 100) {
                    qFatal("playlist offset");
                }
                done(success(QJsonObject{{"items", QJsonArray{QJsonObject{{"appleFavorites", true}}}}}));
            }
        } else if (action == "detail") {
            done(success(QJsonArray{QJsonObject{}, supplement, QJsonArray{}}));
        } else if (action == "cloud") {
            done(success());
        } else if (action == "create") {
            if (payload["name"].toString().isEmpty()) {
                qFatal("empty playlist name");
            }
            if (throttle-- > 0) {
                done({{"code", 400}, {"status", 429}});
                return;
            }
            done(success("library-p.created"));
            if (duplicate) {
                done(success("library-p.stale"));
            }
        } else if (action == "favorite") {
            const auto id = payload["id"].toString();
            writes.append(id);
            done(fail.contains(id) ? QJsonObject{{"code", 400}, {"message", "denied"}} : success());
        } else if (action == "append" || action == "appendNative" || action == "library") {
            if (ids.size() > 15 || ids.isEmpty()) {
                qFatal("write batch");
            }
            if (action == "append") {
                if (payload["playlistID"].toString().isEmpty()) {
                    qFatal("playlist id");
                }
                if (!reject.isEmpty() && ids.contains(reject)) {
                    done({{"code", 400},
                          {"rejected", !ambiguous},
                          {"nativeFallback", native},
                          {"message", "declined"}});
                    return;
                }
            }
            for (const auto &id : ids) {
                (action == "library" ? library : writes).append(id.toString());
            }
            done(success());
        } else {
            qFatal("unexpected API");
        }
    }

    void start(QJsonObject options = {}) {
        result = {};
        const auto raw = QJsonDocument(QJsonObject{{"name", "Name"}, {"tracks", input}}).toJson();
        options["shareText"] = "fixture";
        task.start(
            options, [this](auto op, auto args, auto done) { dispatch(op, args, done); },
            [this](QJsonObject event) {
                updates.append(event);
                if (event["phase"] != "running") {
                    result = event;
                }
            },
            [raw](const auto &) { return raw; });
    }
    bool run(QJsonObject options = {}) {
        start(options);
        return QTest::qWaitFor([this] { return !result.isEmpty(); }, 5000) && !task.running();
    }
};

bool importGuards() {
    const QJsonObject favorite{{"target", "favorites"}};
    bool ok = true;
    for (const auto *action :
         {"userPlaylists", "detail", "likedState", "cloud", "favorite", "append", "create"}) {
        Fixture stopped;
        stopped.input = {source(1)};
        stopped.breakAt = action;
        const bool expired = stopped.breakAt == "userPlaylists" || stopped.breakAt == "detail" ||
                             stopped.breakAt == "likedState";
        stopped.response = expired ? QJsonObject{{"code", 401}, {"authExpired", true}} : success(false);
        const bool playlist = stopped.breakAt == "append" || stopped.breakAt == "create";
        CHECK(stopped.run(playlist ? QJsonObject{} : favorite));
        const bool invalid =
            stopped.result["phase"] == "failed" || stopped.result["failedWrites"].toArray().size() == 1;
        if (!invalid || stopped.result["writtenCount"].toInt() || stopped.calls.last() != stopped.breakAt ||
            !stopped.writes.isEmpty()) {
            qCritical() << "Import continued or counted an invalid receipt" << action << stopped.calls;
            ok = false;
        }
    }
    // 401 可能来自开发者凭证，403 可能只表示资料库写入被拒。两种都必须停止本次导入。
    for (const int status : {401, 403}) {
        for (const auto *action : {"isrc", "userPlaylists", "detail", "favorite"}) {
            Fixture denied;
            denied.input = {source(1), source(2)};
            denied.breakAt = action;
            denied.response = {{"code", 400}, {"status", status}, {"authExpired", false}};
            CHECK(denied.run(favorite));
            if (denied.result["phase"] != "failed" || denied.calls.last() != denied.breakAt ||
                !denied.writes.isEmpty()) {
                qCritical() << "Import continued after permission denied" << status << denied.calls;
                ok = false;
            }
        }
    }
    // 长歌单在匹配时取消，随后收到的响应不得推进写入。
    Fixture cancelled;
    for (int index = 1; index <= 10001; ++index) {
        cancelled.input.append(source(index, false));
    }
    cancelled.hold = true;
    cancelled.start();
    CHECK(QTest::qWaitFor([&] { return bool(cancelled.late); }, 10000));
    auto old = cancelled.late;
    cancelled.task.cancel();
    const auto count = cancelled.calls.size();
    old(success(QJsonArray{source(1)}));
    QTest::qWait(20);
    CHECK(cancelled.result["phase"] == "cancelled" && cancelled.calls.size() == count &&
          cancelled.writes.isEmpty() && !cancelled.task.running());
    return ok;
}

bool workflow() {
    const QJsonObject favorite{{"target", "favorites"}, {"addFavoriteToLibrary", true}};
    Fixture f;
    f.input = {source(1), source(1), source(2), source(3), source(4)};
    f.existing.insert("2");
    auto alternate = source(3);
    alternate["id"] = "90003";
    f.supplement.append(alternate);
    CHECK(f.run(favorite));
    CHECK(f.calls.count("isrc") == 1 && !f.calls.contains("search"));
    CHECK(f.calls.count("userPlaylists") == 3 && f.calls.count("detail") == 1);
    CHECK(f.result["writtenCount"] == 2 && f.result["skippedDuplicates"] == 3 &&
          f.result["phase"] == "completed");
    CHECK(f.writes == QStringList({"4", "1"}) && f.library == f.writes && !f.calls.contains("create"));
    CHECK(f.updates.first().toObject()["stage"] == "正在整理与去重");
    Fixture batch;
    for (int i = 1; i <= 51; ++i) {
        batch.input.append(source(i));
    }
    CHECK(batch.run({{"addPlaylistToLibrary", true}}));
    CHECK(batch.result["writtenCount"] == 51 && batch.calls.count("isrc") == 3 &&
          batch.calls.count("create") == 1);
    CHECK(batch.calls.count("append") == 4 && batch.calls.count("library") == 4 &&
          batch.library == batch.writes);
    CHECK(batch.result["createdPlaylistID"] == "library-p.created");
    for (int i = 1; i <= 51; ++i) {
        CHECK(batch.writes.at(i - 1) == QString::number(i));
    }
    Fixture concurrent;
    for (int i : {20, 21, 22, 23, 24}) {
        concurrent.input.append(source(i, false));
    }
    concurrent.missing.insert("21");
    CHECK(concurrent.run());
    CHECK(concurrent.peak == 3 && concurrent.result["skippedDuplicates"] == 1);
    CHECK(concurrent.result["unmatched"].toArray().size() == 1 &&
          concurrent.result["unmatched"].toArray().first().toObject()["title"] == "Recording 21");
    CHECK(concurrent.writes == QStringList({"20", "22", "24"}));
    CHECK(concurrent.library.isEmpty());
    Fixture lookup;
    lookup.input = {source(77), source(78)};
    lookup.missBatch = true;
    CHECK(lookup.run() && lookup.calls.count("isrc") == 3 && lookup.calls.contains("search"));
    CHECK(lookup.writes == QStringList({"77", "78"}));
    Fixture none;
    none.input = {source(5, false)};
    none.missing.insert("5");
    CHECK(none.run() && none.result["writtenCount"] == 0 && !none.calls.contains("create") &&
          !none.calls.contains("cloud"));
    Fixture blocked;
    blocked.failTarget = true;
    blocked.input = {source(1)};
    CHECK(blocked.run(favorite) && blocked.result["phase"] == "failed" && blocked.writes.isEmpty());
    return true;
}

bool favoriteReadRetry() {
    const QJsonObject options{{"target", "favorites"}};
    Fixture transient;
    transient.input = {source(1), source(2)};
    transient.existing.insert("1");
    transient.readFailures = {429, 503};
    CHECK(transient.run(options));
    CHECK(transient.result["phase"] == "completed" && transient.calls.count("likedState") == 3);
    CHECK(transient.calls.count("isrc") == 1 && transient.writes == QStringList{"2"});
    Fixture exhausted;
    exhausted.input = {source(1)};
    exhausted.readFailures = {500, 502, 503};
    CHECK(exhausted.run(options));
    CHECK(exhausted.result["phase"] == "failed" && exhausted.calls.count("likedState") == 3);
    CHECK(exhausted.writes.isEmpty());
    Fixture cancelled;
    cancelled.input = {source(1)};
    cancelled.readFailures = {429};
    cancelled.start(options);
    CHECK(QTest::qWaitFor([&] { return cancelled.calls.contains("likedState"); }, 3000));
    cancelled.task.cancel();
    QTest::qWait(850);
    CHECK(cancelled.calls.count("likedState") == 1 && cancelled.writes.isEmpty());
    return true;
}

bool batchLibraryReceipt() {
    for (const bool favorite : {false, true}) {
        for (int status : {403, 401, 503}) {
            Fixture batch;
            batch.breakAt = "library";
            batch.response = {{"code", 503}, {"status", status}, {"message", "denied"}};
            batch.input = {source(1), source(2), source(2), source(3, false)};
            batch.missing.insert("3");
            CHECK(batch.run({{"target", favorite ? "favorites" : "newPlaylist"},
                             {"addFavoriteToLibrary", true},
                             {"addPlaylistToLibrary", true}}));
            const auto &result = batch.result;
            CHECK(batch.writes.size() == 2 && batch.calls.count("library") == 1);
            CHECK(result["phase"] == "completed" && result["writtenCount"] == 2);
            CHECK(!result["libraryWarning"].toString().isEmpty());
            CHECK(result["unmatched"].toArray().size() == 1 && result["skippedDuplicates"] == 1);
            CHECK(result["sourceTrackCount"] == 4 && result["failedWrites"].isArray());
            CHECK(favorite || result["createdPlaylistID"] == "library-p.created");
            // 下一首补录成功不会确认上一批歌曲是否已入库。
            auto report = result.toVariantMap();
            PlaylistImport::recordManualWrite(report, 0, false, {});
            CHECK(report["writtenCount"] == 3 && report["unmatched"].toList().isEmpty());
            CHECK(report["libraryWarning"].toString() == result["libraryWarning"].toString());
        }
    }
    Fixture denied;
    for (int i = 1; i <= 16; ++i) {
        denied.input.append(source(i));
    }
    denied.breakAt = "library";
    denied.response = {{"code", 403}};
    CHECK(denied.run({{"addPlaylistToLibrary", true}}));
    CHECK(denied.calls.count("library") == 1 && denied.result["writtenCount"] == 16);
    return true;
}

bool manualLibraryReceipt() {
    // 只允许确实没写入的条目回到手动补录列表。附加入库失败不能再次追加同一首歌。
    for (const bool favorite : {false, true}) {
        QJsonObject options{{"catalogId", "101"},
                            {"target", favorite ? "favorites" : "newPlaylist"},
                            {"addFavoriteToLibrary", true},
                            {"addPlaylistToLibrary", true}};
        for (int status : {403, 401, 503}) {
            Fixture attempt;
            attempt.breakAt = "library";
            attempt.response = {{"code", 503}, {"status", status}, {"message", "denied"}};
            CHECK(attempt.run(options));
            CHECK(attempt.writes == QStringList({"101"}) && attempt.calls.count("library") == 1);
            CHECK(attempt.result["writtenCount"] == 1);
            CHECK(attempt.result["phase"] == "completed");
            CHECK(!attempt.result["libraryWarning"].toString().isEmpty());
            CHECK(attempt.result["failedWrites"].toArray().isEmpty());
            CHECK(favorite || attempt.result["createdPlaylistID"] == "library-p.created");
        }
        Fixture rejected;
        rejected.breakAt = favorite ? "favorite" : "append";
        rejected.response = {{"code", 503}, {"status", 403}};
        CHECK(rejected.run(options));
        CHECK(rejected.result["phase"] == "failed" && rejected.result["writtenCount"] == 0);
        CHECK(!rejected.result.contains("libraryWarning") && !rejected.calls.contains("library"));
        Fixture complete;
        CHECK(complete.run(options));
        CHECK(complete.result["phase"] == "completed" && complete.result["writtenCount"] == 1);
        CHECK(complete.library == QStringList({"101"}) &&
              complete.result["libraryWarning"].toString().isEmpty());
    }
    return true;
}

bool receipts() {
    const QJsonObject favorite{{"target", "favorites"}, {"catalogId", "1440870596"}};
    const QJsonObject playlist{{"playlistID", "library-p.existing"}, {"catalogId", "1440870597"}};
    Fixture edit;
    CHECK(edit.run(favorite) && edit.writes == QStringList({"1440870596"}));
    CHECK(edit.result["createdPlaylistID"] == "" && !edit.calls.contains("create"));
    CHECK(edit.run(playlist) && edit.result["createdPlaylistID"] == "library-p.existing");
    CHECK(!edit.calls.contains("create") && edit.writes.last() == "1440870597");
    CHECK(edit.run({{"catalogId", "1440870598"}}));
    CHECK(edit.calls.count("create") == 1 && edit.result["createdPlaylistID"] == "library-p.created" &&
          edit.writes.last() == "1440870598");
    edit.fail.insert("1440870596");
    CHECK(edit.run(favorite) && edit.result["phase"] == "failed" && edit.result["message"] == "denied");
    CHECK(edit.run({{"catalogId", "library-x"}}) && edit.result["phase"] == "failed");
    Fixture split;
    split.input = {source(1), source(2), source(3)};
    split.reject = "2";
    CHECK(split.run() && split.writes == QStringList({"1", "3"}) && split.calls.count("append") == 4);
    CHECK(split.result["failedWrites"].toArray().size() == 1 && split.result["writtenCount"] == 2);
    Fixture uncertain;
    uncertain.input = split.input;
    uncertain.reject = "2";
    uncertain.ambiguous = true;
    CHECK(uncertain.run() && uncertain.calls.count("append") == 1 &&
          uncertain.result["failedWrites"].toArray().size() == 3);
    Fixture ios;
    ios.input = split.input;
    ios.reject = "2";
    ios.native = true;
    CHECK(ios.run() && ios.calls.count("appendNative") == 1 && ios.writes == QStringList({"1", "2", "3"}));
    Fixture noReplay;
    noReplay.input = {source(2)};
    noReplay.reject = "2";
    noReplay.ambiguous = true;
    noReplay.native = true;
    CHECK(noReplay.run() && !noReplay.calls.contains("appendNative") && noReplay.writes.isEmpty());
    Fixture repeat;
    repeat.duplicate = true;
    repeat.throttle = 1;
    repeat.input = {source(2)};
    CHECK(repeat.run() && repeat.calls.count("create") == 2 &&
          repeat.result["createdPlaylistID"] == "library-p.created" && repeat.writes == QStringList({"2"}));
    Fixture cancel;
    cancel.input = {source(2, false)};
    cancel.hold = true;
    cancel.start();
    CHECK(QTest::qWaitFor([&] { return bool(cancel.late); }, 3000));
    const auto old = cancel.late;
    cancel.task.cancel();
    CHECK(cancel.result["phase"] == "cancelled" && !cancel.task.running());
    cancel.input = {source(4)};
    cancel.start();
    old(success(QJsonArray{source(2)}));
    CHECK(QTest::qWaitFor([&] { return !cancel.result.isEmpty(); }, 3000));
    CHECK(cancel.writes == QStringList({"4"}) && cancel.calls.count("create") == 1);
    PlaylistImport::Reply late;
    {
        Fixture stopped;
        stopped.input = {source(1, false)};
        stopped.hold = true;
        stopped.start();
        CHECK(QTest::qWaitFor([&] { return bool(stopped.late); }, 3000));
        late = stopped.late;
    }
    late(success(QJsonArray{source(1)}));
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const bool batch = batchLibraryReceipt();
    const bool reads = favoriteReadRetry();
    return parser() && workflow() && receipts() && manualLibraryReceipt() && importGuards() && batch && reads
               ? 0
               : 1;
}
