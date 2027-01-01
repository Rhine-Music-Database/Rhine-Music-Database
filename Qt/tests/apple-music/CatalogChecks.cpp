#include "Catalog.h"
#include "Probe.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QFile>

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        if (!(expression)) {                                                                                 \
            qCritical() << "Catalog check failed" << __LINE__ << #expression;                                \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

namespace {
using AppleMusic::Catalog;
QJsonDocument readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
}

bool check(const QString &source) {
    const Catalog model(source);
    const bool web = source == "apple.web";
    const auto song = model.resolveLink("https://music.apple.com/us/album/name/10?i=123");
    CHECK(song["kind"] == "song" && song["id"] == "123");
    CHECK(model.resolveLink("https://music.apple.com/cn/playlist/示例/pl.123")["id"] == "pl.123");
    CHECK(model.resolveLink("https://music.apple.com/jp/artist/名/123")["kind"] == "artist");
    CHECK(model.resolveLink("https://music.apple.com/album/example/456").isEmpty() == web);
    for (const auto *bad :
         {"not a url", "https://music.apple.com.evil.invalid/us/song/1", "http://music.apple.com/us/song/1",
          "https://user@music.apple.com/us/song/1", "https://music.apple.com:444/us/song/1",
          "https://music.apple.com/us/song/..", "https://music.apple.com/us/album/name/10?i=%2F",
          "https://music.apple.com/us/song/a%2Fb", "https://music.apple.com/us/video/1"}) {
        CHECK(model.resolveLink(bad).isEmpty());
    }
    if (web) {
        CHECK(model.resolveLink("https://music.apple.com/cn/song/x").isEmpty());
        CHECK(model.resolveLink("https://music.apple.com/cn/playlist/123").isEmpty());
    }
    const QJsonObject favorite{{"kind", "playlist"}, {"id", "library-p.fav"}, {"title", "Favorite Songs"},
                               {"canEdit", false},   {"isPublic", false},     {"hasCatalog", true},
                               {"hasGlobalId", true}};
    for (const auto *name : {"喜爱歌曲", "喜爱的歌曲", "喜愛歌曲", "喜愛的歌曲", "最愛歌曲", "最愛的歌曲",
                             "Favorite Songs", "Favourite Songs"}) {
        auto row = favorite;
        row["title"] = name;
        CHECK(Catalog::favoritePlaylist(row));
    }
    auto ordinary = favorite;
    ordinary["title"] = QStringLiteral("Favorite Songs\0suffix");
    CHECK(!Catalog::favoritePlaylist(ordinary));
    ordinary = favorite;
    ordinary["kind"] = "album";
    CHECK(!Catalog::favoritePlaylist(ordinary));
    for (const auto *field : {"canEdit", "isPublic", "hasCatalog", "hasGlobalId"}) {
        auto row = favorite;
        row[field] = !row.value(field).toBool();
        CHECK(!Catalog::favoritePlaylist(row));
        row.remove(field);
        CHECK(!Catalog::favoritePlaylist(row));
    }
    const QJsonObject shortSong{{"kind", "song"},
                                {"id", "library-i.x"},
                                {"duration", 1500},
                                {"title", "标题"},
                                {"emptyImport", true}};
    auto real = shortSong;
    real["emptyImport"] = false;
    auto normal = shortSong;
    normal["duration"] = 1501;
    const QJsonObject raw{
        {"items", QJsonArray{shortSong, real, normal}}, {"total", 7}, {"rawCount", 3}, {"more", false}};
    const auto page = model.present("likedSongs", {3}, raw).toObject();
    CHECK(page["rawCount"] == 3 && page["items"].toArray().size() == 2 && page["more"].toBool());
    CHECK(!page["items"].toArray().at(0).toObject().contains("emptyImport"));
    CHECK(!model.present("likedSongs", {4}, raw).toObject()["more"].toBool());
    // 页面、索引和导入不能共享进度。只在原游标连续且没有异常时沿用总数。
    AppleMusic::PageSequence songs, albums;
    const QJsonObject first{{"rawCount", 50}, {"total", 101}, {"more", true}};
    const QJsonObject second{{"rawCount", 50}, {"total", 100}, {"more", false}};
    const QJsonObject last{{"rawCount", 1}, {"total", 101}, {"more", false}};
    CHECK(songs.advance(first, 0) == first);
    CHECK(albums.advance(second, 50) == second);
    const auto next = songs.advance(second, 50);
    CHECK(next["more"].toBool() && next["total"] == 101);
    CHECK(songs.advance(last, 100) == last);
    CHECK(songs.advance(first, 0) == first);
    CHECK(songs.advance(second, 51) == second);
    CHECK(songs.advance(first, 0) == first);
    const QJsonObject refreshed{{"rawCount", 1}, {"total", 1}, {"more", false}};
    CHECK(songs.advance(refreshed, 0) == refreshed);
    auto gap = second;
    gap["rawCount"] = 0;
    songs.advance(first, 0);
    CHECK(songs.advance(gap, 50) == gap);
    CHECK(songs.advance(second, 50) == second);
    auto incompletePage = second;
    incompletePage["incomplete"] = true;
    songs.advance(first, 0);
    CHECK(songs.advance(incompletePage, 50) == incompletePage);
    CHECK(songs.advance(second, 50) == second);

    auto terminal = raw;
    terminal["rawCount"] = 0;
    terminal["more"] = true;
    CHECK(!model.present("likedAlbums", {0}, terminal).toObject()["more"].toBool());
    auto reference = favorite;
    reference["appleFavorites"] = true;
    QJsonObject partial{{"kind", "playlist"}, {"id", "library-p.fav"}, {"title", "Fixture"}};
    auto info =
        model.present("detail", {reference}, QJsonArray{partial, QJsonArray{}}).toArray().first().toObject();
    CHECK(info["appleFavorites"].toBool() && info["title"] == "喜爱歌曲");
    partial["id"] = "library-other";
    CHECK(!model.present("detail", {reference}, QJsonArray{partial, QJsonArray{}})
               .toArray()
               .at(0)
               .toObject()["appleFavorites"]
               .toBool());
    CHECK(model.present("detail", {}, QJsonArray{}).isUndefined());
    const QJsonObject t{{"kind", "song"}, {"id", "123"}};
    for (auto size : {0, 1, 49, 50, 51, 100, 101, 1000, 10000}) {
        QJsonArray songs;
        for (int i = 0; i < size; ++i) {
            songs.append(t);
        }
        songs.append(shortSong);
        const auto detail = model.present("detail", {}, QJsonArray{favorite, songs}).toArray();
        const auto header = detail.at(0).toObject();
        CHECK(header["title"] == "喜爱歌曲" && header["appleFavorites"] == true);
        CHECK(!header.contains("hasGlobalId") && !header.contains("canEdit"));
        CHECK(header["trackCount"] == size && detail.at(1).toArray().size() == size &&
              detail.at(2).toArray().size() == size);
        if (size) {
            CHECK(detail.at(1).toArray().last().toObject()["key"] == source + ":song:123");
            CHECK(detail.at(2).toArray().last() == "123");
        }
    }
    return true;
}

bool measureCatalog(const QString &edition, const Catalog &model, const QJsonArray &rows) {
    // 适配器单项只覆盖字段投影。另测真实 JSON 解码到应用记录的整页开销。
    QJsonArray tracks;
    for (int i = 0; i < 50; ++i) {
        tracks.append(rows.at(i % 2));
    }
    const auto payload =
        QJsonDocument(QJsonObject{{"value", QJsonArray{rows.at(2), tracks}}}).toJson(QJsonDocument::Compact);
    return AppleProbe::measure(edition + ".catalog", 1, [&] {
        const auto input = QJsonDocument::fromJson(payload).object().value("value");
        const auto detail = model.present("detail", {}, input).toArray();
        const auto ids = detail.at(2).toArray();
        return detail.at(0).toObject()["trackCount"] == 50 && detail.at(1).toArray().size() == 50 &&
               ids.size() == 50 && ids.first() == "9001" && ids.last() == "9003";
    });
}

bool verifyBridge(const QString &directory) {
    // 输入是两个实际适配器导出的字段白名单，结果必须和迁移前的完整记录相等。
    for (const QString edition : {"native", "web"}) {
        const bool web = edition == "web";
        const auto base = directory + '/' + edition;
        const Catalog model(web ? "apple.web" : "apple");
        const auto raw = readFile(base + (web ? ".catalog.json" : ".contract.json")).object();
        CHECK(raw["items"].toArray().size() == 8);
        CHECK(measureCatalog(edition, model, raw["items"].toArray()));
        const auto data = model.present("songs", {}, raw["items"]);
        CHECK(data.toArray().size() == 7);
        const auto bytes = QJsonDocument(QJsonObject{{"items", data}}).toJson();
        QFile output(base + ".presented.json");
        CHECK(output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size());
        if (!web) {
            const auto filtered = readFile(base + ".filtered.json").object();
            const auto page = model.present("likedSongs", {50}, filtered).toObject();
            CHECK(page["rawCount"] == 2 && page["more"] == true && page["items"].toArray().size() == 1);
            continue;
        }
        for (int more : {0, 1}) {
            const auto groups = readFile(base + ".daily." + QString::number(more) + ".json").object();
            const auto daily = model.present("discover", {"daily", 10}, groups).toObject();
            CHECK(daily["rawCount"] == 1 && daily["items"].toArray().size() == 3);
            CHECK(daily["more"] == bool(more));
            CHECK(daily["total"] == 11 + more);
        }
        for (int size : {0, 1, 49, 50, 51, 100, 101, 1000, 10000}) {
            const auto rows = readFile(base + ".detail." + QString::number(size) + ".json").array();
            const auto detail = model.present("detail", {}, rows).toArray();
            CHECK(detail.at(0).toObject()["appleFavorites"] == true);
            CHECK(detail.at(0).toObject()["trackCount"] == size && detail.at(1).toArray().size() == size);
            const auto ids = detail.at(2).toArray();
            CHECK(ids.size() == size);
            for (int i = 0; i < size; ++i) {
                CHECK(ids.at(i) == (i % 2 ? "9003" : "9001"));
            }
        }
    }
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    return check("apple") && check("apple.web") &&
                   (argc == 1 || (argc == 2 && verifyBridge(application.arguments().at(1))))
               ? 0
               : 1;
}
