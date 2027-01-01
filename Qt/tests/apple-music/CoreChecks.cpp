#include "AppleSource.h"
#include "Lyrics.h"
#include "Recording.h"
#include <QFile>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QJsonArray>
#include <utility>

#define CHECK(expression)                                                                                    \
    do {                                                                                                     \
        if (!(expression)) {                                                                                 \
            qCritical() << "Apple Music" << __FILE__ << __LINE__ << #expression;                             \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

namespace {
using AppleMusic::SourceMode;

bool sources() {
    const auto catalog = [](SourceMode mode) {
        return AppleMusic::sourceDescriptor(mode, mode == SourceMode::Web ? "apple.web" : "apple", {});
    };
    const auto desktop = catalog(SourceMode::Mac);
    const auto ios = catalog(SourceMode::IOS);
    const auto web = catalog(SourceMode::Web);
    const auto mock = catalog(SourceMode::Mock);
    const auto local = catalog(SourceMode::Local);
    const auto management = [](const QJsonObject &provider) {
        return provider["capabilities"].toObject()["playlistManagement"].toObject();
    };
    CHECK(web["id"] == "apple.web" && desktop["id"] == "apple" && ios["id"] == "apple");
    for (const auto &source : {desktop, ios, web, mock, local}) {
        CHECK(source["library"].toObject()["sourceOrder"].toArray() == QJsonArray({1, 2, 3, 4, 0}));
        CHECK(source["discover"].toObject()["tabs"].toArray().size() == 6);
        CHECK(source["quality"].toObject()["default"] == "system");
        CHECK(source["operations"].toObject()["trackPage"] == true);
        CHECK(source["operations"].toObject()["lyrics"] == true);
    }
    for (const auto &source : {desktop, ios, web}) {
        CHECK(source["operations"].toObject()["comments"] == true);
        CHECK(source["operations"].toObject()["commentReplies"] == true);
        CHECK(source["operations"].toObject()["wiki"] == true);
        CHECK(source["operations"].toObject()["importTracks"] == true);
        CHECK(management(source)["createPlaylist"] == true);
    }
    CHECK(!local["operations"].toObject().contains("importTracks"));
    CHECK(!mock["operations"].toObject().contains("importTracks"));
    CHECK(!web["operations"].toObject().contains("translateLyrics"));
    CHECK(desktop["operations"].toObject()["translateLyrics"] == true);
    CHECK(!mock["operations"].toObject().contains("comments"));
    CHECK(local["capabilities"].toObject()["resolveLink"] == false && management(local).isEmpty());
    CHECK(!management(web).contains("renamePlaylist") && !management(web).contains("reorderPlaylistTracks"));
    CHECK(management(desktop)["renamePlaylist"] == false &&
          !management(desktop).contains("reorderPlaylistTracks"));
    CHECK(management(ios)["renamePlaylist"] == true && management(ios)["reorderPlaylistTracks"] == true);
    return true;
}

bool lyrics() {
    using namespace AppleMusic::Song;
    const auto l =
        lrc("[offset:-150]\r[00:03][00:01.100]甲\r\n[00:01.1]乙", "netease", {}, "[00:01.1]旧\n[00:01.1]新");
    const auto lines = l["lines"].toArray();
    CHECK(l["offsetMs"] == -150 && lines.size() == 3 && l["plainText"] == "甲\n乙\n甲");
    CHECK(lines[0].toObject()["translation"] == "新" && lines[1].toObject()["translation"] == "新");
    CHECK(!lines[2].toObject().contains("translation"));
    CHECK(lrc("[00:00]甲", "lrclib", QString(250001, 'a')).isEmpty());
    CHECK(lrc("[00:00]甲", "lrclib", QString(250000, 'a'))["timing"] == "line");
    CHECK(lrc("", "lrclib", "  单行  ")["timing"] == "none");
    const auto plain = lrc("", "lrclib", "繁體歌詞");
    CHECK(plain["lines"].isArray() && plain["lines"].toArray().isEmpty() && plain["plainText"] == "繁體歌詞");
    CHECK(lrc(QStringLiteral("[00:01]一\n").repeated(5001), "netease").isEmpty());
    CHECK(lrc("[24:00:00]太晚\n[nan:01]无效\n[00:-1]回退", "lrclib").isEmpty());
    const auto xml = QByteArrayLiteral(R"(<tt><head><amll:meta key="appleMusicId" value="9"/>
        <translation xml:lang="zh-Hans"><text for="L1">头部</text></translation></head>
        <body><p begin="1" end="3" itunes:key="L1"><span begin="1" end="2">A</span> <span begin="2" end="3">B</span><span ttm:role="x-translation">行内</span></p>
        <p begin="4"><span ttm:role="x-translation" xml:lang="zh">译文</span>第二行</p></body></tt>)");
    const auto doc = ttml(xml, "9");
    CHECK(doc["timing"] == "word" && doc["plainText"] == "A B\n第二行");
    const auto rows = doc["lines"].toArray();
    CHECK(rows.at(0).toObject()["translation"] == "头部" && rows.at(1).toObject()["translation"] == "译文");
    const auto words = rows.at(0).toObject()["words"].toArray();
    CHECK(words[0].toObject()["text"] == "A " && words[1].toObject()["endMs"] == 3000);
    // 与歌词字形转换用例对应，计时片段之外的标点仅保留在整行中。
    const auto punctuated = ttml("<tt><body><p begin='1'><span begin='1' end='2'>头</span>"
                                 "<span begin='2' end='3'>发</span>！</p></body></tt>", "123");
    const auto row = punctuated["lines"].toArray().at(0).toObject();
    const auto timed = row["words"].toArray();
    CHECK(row["text"] == "头发！" && timed.size() == 2);
    CHECK(timed[0].toObject()["text"] == "头" && timed[1].toObject()["text"] == "发");
    CHECK(ttml(xml, "8").isEmpty());
    CHECK(ttml("<!DOCTYPE tt><tt><p begin='1'>x</p></tt>", "9").isEmpty());
    CHECK(ttml("<tt><p begin='0'>x</p><p>" + QByteArray("<i>").repeated(49) +
                   QByteArray("</i>").repeated(49) + "</p></tt>",
               "9")
              .isEmpty());
    CHECK(ttml(QByteArray(2000001, 'x'), "9").isEmpty());
    return true;
}

// 已冻结的旧原生版判定。逐项检查匹配层级、检索词顺序、拒绝原因和最终胜者。
bool recordingCases(const QString &file) {
    using namespace AppleMusic::Song;
    QFile input(file);
    CHECK(input.open(QIODevice::ReadOnly));
    const auto data = QJsonDocument::fromJson(input.readAll()).object();
    int failures = 0;
    for (const auto *key : {"recording", "queries", "rank", "select"}) {
        const auto rows = data[key].toArray();
        CHECK(!rows.isEmpty());
        int index = 0;
        for (const auto &row : rows) {
            ++index;
            const auto example = row.toObject();
            const auto source = example["track"].toObject();
            const auto song = example["song"].toObject();
            if (example.contains("terms")) {
                QJsonArray terms;
                for (const auto &q : catalogQueries(source)) {
                    terms.append(QJsonObject{{"term", q.term}, {"includesArtist", q.includesArtist}});
                }
                if (terms != example["terms"].toArray()) {
                    qWarning() << key << index << "actual" << terms << "expected" << example["terms"];
                    ++failures;
                }
                continue;
            }
            auto candidate = song;
            if (candidate["id"].isDouble()) {
                candidate["id"] = number(candidate["id"]);
            }
            const auto candidates =
                example.contains("rows") ? example["rows"].toArray() : QJsonArray{candidate};
            const auto result = selectRecording(source, candidates);
            const bool selected = !result.id.isEmpty();
            if ((example.contains("tier") && result.tier != example["tier"].toInt()) ||
                (example.contains("id") && result.id != example["id"].toString()) ||
                (example.contains("reason") && result.reason != example["reason"].toString()) ||
                (example.contains("score") && !qFuzzyCompare(result.score(), example["score"].toDouble())) ||
                (example.contains("confidence") &&
                 (!selected || result.highConfidence() != (example["confidence"] == "high")))) {
                qWarning() << key << index << result.tier << result.reason << result.id << result.score()
                           << example;
                ++failures;
            }
        }
        qInfo() << key << rows.size();
    }
    CHECK(!failures);
    return true;
}

bool albumVersions() {
    using AppleMusic::Song::exactRecording;
    using AppleMusic::Song::selectRecording;
    const QJsonObject original{
        {"title", "Star"}, {"artist", "北风"}, {"album", "Archive"}, {"duration", 220000}};
    auto candidate = original;
    candidate["id"] = "77";
    candidate["duration"] = 220100;
    bool separated = true;
    for (const auto *name : {"Instrumental",
                             "Acoustic Session",
                             "Radio Edit",
                             "Remix",
                             "Karaoke",
                             "Demo",
                             "A Cappella",
                             "Star (Radio Edit)",
                             "Star - Radio Edit",
                             "Star [Clean]",
                             "Star (Explicit)",
                             "Clean",
                             "Explicit",
                             "Star — Re-recorded",
                             "Live at the Hall",
                             "Star (Piano Solo)",
                             "Star [Piano]",
                             "Piano Solo",
                             "Star — Piano",
                             "Star（重录版）",
                             "Star（中文版）",
                             "Star（英文版）",
                             "Star（粤语版）",
                             "Star（日文版）",
                             "Star - 日语版",
                             "Star (钢琴独奏)",
                             "Star - Instrumental - EP",
                             "Star - Radio Edit - Single",
                             "Star - Piano Solo - Single",
                             "Star (Single Edit)"}) {
        candidate["album"] = name;
        const auto match = selectRecording(original, {candidate});
        if (!match.id.isEmpty()) {
            qCritical() << "Wrong album edition" << name << match.tier;
            separated = false;
        }
        auto same = original;
        same["album"] = name;
        CHECK(selectRecording(same, {candidate}).id == "77");
    }
    for (const auto *name :
         {"Live Forever", "Clean Slate", "Explicit Lyrics", "Radio Editorial", "The World We Live In",
          "Piano Man", "The Piano", "Star (The Piano Man)", "The Piano Lesson", "粤语流行",
          "Live Forever - Single", "Star - EP", "Star - Single", "Editorial - Single"}) {
        candidate["album"] = name;
        CHECK(selectRecording(original, {candidate}).id == "77");
        auto sameISRC = original;
        sameISRC["isrc"] = "USABC1234567";
        candidate["isrc"] = sameISRC["isrc"];
        CHECK(exactRecording(sameISRC, {candidate}) == "77");
        candidate.remove("isrc");
    }
    auto reissued = original;
    reissued["isrc"] = "USABC1234567";
    candidate["isrc"] = reissued["isrc"];
    for (const auto &[left, right] : {std::pair{"Star (Re-recorded)", "Star (Rerecorded)"},
                                      std::pair{"Star (Re-recorded)", "Star（重录版）"},
                                      std::pair{"Star (Re-recorded)", "Star (Re-Recorded Version)"},
                                      std::pair{"Star（英文版）", "Star (English Version) - Single"},
                                      std::pair{"Star（日文版）", "Star (Japanese Ver.)"},
                                      std::pair{"Star（中文版）", "Star - Chinese Version - EP"}}) {
        reissued["album"] = left;
        candidate["album"] = right;
        if (exactRecording(reissued, {candidate}) != "77" ||
            selectRecording(reissued, {candidate}).id != "77" ||
            !selectRecording(original, {candidate}).id.isEmpty()) {
            qCritical() << "Inconsistent album edition" << left << right;
            separated = false;
        }
    }
    reissued["album"] = "Star（英文版）";
    candidate["album"] = "Star (Japanese Version)";
    CHECK(exactRecording(reissued, {candidate}).isEmpty());
    CHECK(selectRecording(reissued, {candidate}).id.isEmpty());
    auto abbreviated = original;
    auto expanded = original;
    expanded["id"] = "77";
    for (const auto &[shortForm, fullForm] :
         {std::pair{"Flight, Pt 2", "Flight Part 2"}, std::pair{"Star (Piano Ver)", "Star (Piano Version)"},
          std::pair{"Flight PT. 2", "Flight Part 2"},
          std::pair{"Star (Piano ver.)", "Star (Piano Version)"}}) {
        abbreviated["title"] = shortForm;
        expanded["title"] = fullForm;
        if (selectRecording(abbreviated, {expanded}).id != "77") {
            qCritical() << "Abbreviation mismatch" << shortForm << fullForm;
            separated = false;
        }
    }
    return separated;
}

bool importBoundaries() {
    using namespace AppleMusic::Song;
    const QJsonObject song{
        {"title", "Café"}, {"artist", "One"}, {"album", "Record"}, {"duration", 180000}, {"isrc", " xx11 "}};
    auto candidate = song;
    candidate["id"] = "1";
    candidate["title"] = "Cafe";
    candidate["isrc"] = "XX11";
    CHECK(selectRecording(song, {candidate}).id == "1");
    CHECK(exactRecording(song, {candidate}) == "1");
    CHECK(fingerprint(song) == fingerprint(candidate));
    candidate["title"] = "Cafe (Live)";
    CHECK(exactRecording(song, {candidate}).isEmpty());
    CHECK(fingerprint(song) != fingerprint(candidate));
    candidate["title"] = "Cafe";
    candidate["id"] = "library-p.1";
    CHECK(exactRecording(song, {candidate}).isEmpty());
    CHECK(selectRecording(song, {candidate}).id.isEmpty());
    candidate["id"] = "2";
    candidate["playable"] = false;
    CHECK(exactRecording(song, {candidate}).isEmpty());
    auto same = song;
    same["id"] = "7";
    auto normal = same;
    normal["id"] = "8";
    auto remaster = same;
    remaster["title"] = "Cafe (Remastered)";
    RecordingMatches matches;
    matches.append(song, {remaster, normal, normal});
    CHECK(matches.ids() == QStringList({"8", "7"}));
    matches.append(song, {same});
    CHECK(matches.ids() == QStringList({"7", "8"}));
    const QJsonObject full{{"title", "Echo"}, {"artist", "Group"}, {"album", "Live at the Hall"}};
    auto studio = full;
    studio["id"] = "3";
    studio["album"] = "Studio";
    CHECK(selectRecording(full, {studio}).id.isEmpty());
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    return argc == 2 && sources() && lyrics() && recordingCases(application.arguments().at(1)) &&
                   importBoundaries() && albumVersions()
               ? 0
               : 1;
}
