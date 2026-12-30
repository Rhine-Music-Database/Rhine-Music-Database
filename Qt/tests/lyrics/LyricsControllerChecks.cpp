#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "Host.h"
#include "LyricsController.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace {

QJsonObject sampleLyricsDocument(double docOffsetMs = 0.0) {
    return QJsonObject{
        {"version", 1},
        {"timing", "line"},
        {"plainText", "Line 1\nLine 2\nLine 3"},
        {"offsetMs", docOffsetMs},
        {"lines", QJsonArray{
                      QJsonObject{{"startMs", 1000.0}, {"text", "Line 1"}, {"translation", "第一句"}},
                      QJsonObject{{"startMs", 3000.0}, {"text", "Line 2"}, {"translation", "第二句"}},
                      QJsonObject{{"startMs", 6000.0}, {"text", "Line 3"}, {"translation", "第三句"}},
                  }},
    };
}

struct LyricsRig {
    QTemporaryDir storage;
    std::unique_ptr<Host> host;
    std::unique_ptr<LyricsController> controller;

    LyricsRig() {
        if (storage.isValid() && AppStorage::initializePortable(storage.path()).isEmpty()) {
            host = std::make_unique<Host>(QString(), true);
            controller = std::make_unique<LyricsController>(host.get());
        }
    }
};

} // namespace

class LyricsControllerTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(sync_and_active_line, "歌词逐句时间同步、文档偏移与空文档边界") {
        const auto doc = sampleLyricsDocument(200.0);
        // 拒绝错误版本、非法 timing 与缺失字段的损坏文档。
        QVERIFY(LyricsController::validDocument(doc));
        QVERIFY(!LyricsController::validDocument(QJsonObject{}));
        QVERIFY(!LyricsController::validDocument(QJsonObject{{"version", 2}, {"timing", "line"}, {"lines", QJsonArray{}}, {"plainText", ""}, {"offsetMs", 0.0}}));
        QVERIFY(!LyricsController::validDocument(QJsonObject{{"version", 1}, {"timing", "invalid"}, {"lines", QJsonArray{}}, {"plainText", ""}, {"offsetMs", 0.0}}));

        // 结合文档偏移 (+200ms)：799ms -> 999ms（首句前 -1），800ms -> 1000ms（第 0 句）。
        QCOMPARE(LyricsController::activeLineIndex(doc, 799.0, 0.0), -1);
        QCOMPARE(LyricsController::activeLineIndex(doc, 800.0, 0.0), 0);
        QCOMPARE(LyricsController::activeLineIndex(doc, 2799.0, 0.0), 0);
        QCOMPARE(LyricsController::activeLineIndex(doc, 2800.0, 0.0), 1);
        QCOMPARE(LyricsController::activeLineIndex(doc, 9000.0, 0.0), 2);

        // 用户校准偏移 (+500ms) 与负偏移 (-1000ms) 叠加生效。
        QCOMPARE(LyricsController::activeLineIndex(doc, 2300.0, 500.0), 1);
        QCOMPARE(LyricsController::activeLineIndex(doc, 1500.0, -1000.0), -1);

        // 空文档与负播放进度均返回 -1。
        QCOMPARE(LyricsController::activeLineIndex(QJsonObject{}, 5000.0, 0.0), -1);
        QCOMPARE(LyricsController::activeLineIndex(doc, -5000.0, 0.0), -1);
    }

    RHINE_TEST(calibrate_and_persist_offset, "歌词偏移上下界裁剪、重置幂等与快照同步") {
        LyricsRig rig;
        QVERIFY(rig.controller != nullptr);
        auto &lyrics = *rig.controller;

        // 通过快照加载文档并验证 offset 裁剪到 [-10000, 10000] 与快照回传。
        lyrics.applyPlaybackSnapshot(QJsonObject{
            {"status", "ready"},
            {"key", "fixture:1"},
            {"index", 0},
            {"document", sampleLyricsDocument(0.0)},
            {"offsetMs", 0.0},
            {"positionMs", 1500.0},
        });
        QCOMPARE(lyrics.status, QStringLiteral("ready"));
        QCOMPARE(lyrics.currentKey, QStringLiteral("fixture:1"));
        QCOMPARE(lyrics.index, 0);

        lyrics.adjustOffset(2000.0);
        QCOMPARE(lyrics.offsetMs, 2000.0);

        lyrics.adjustOffset(50000.0);
        QCOMPARE(lyrics.offsetMs, 10000.0);
        lyrics.adjustOffset(-50000.0);
        QCOMPARE(lyrics.offsetMs, -10000.0);

        // 重置偏移后再次重置不发射冗余 changed 信号。
        QSignalSpy changedSpy(&lyrics, &LyricsController::changed);
        lyrics.resetOffset();
        QCOMPARE(lyrics.offsetMs, 0.0);
        QCOMPARE(changedSpy.count(), 1);
        lyrics.resetOffset();
        QCOMPARE(changedSpy.count(), 1);

        // 应用全局偏移并在 clear() 后保持全局偏移。
        lyrics.adjustOffset(500.0);
        lyrics.applyGlobalOffset();
        QCOMPARE(lyrics.globalOffsetMs(), 500.0);

        const auto snapshot = lyrics.playbackSnapshot();
        QCOMPARE(snapshot.value(QStringLiteral("offsetMs")).toDouble(), 500.0);
        QCOMPARE(snapshot.value(QStringLiteral("globalOffsetMs")).toDouble(), 500.0);

        lyrics.clear();
        QCOMPARE(lyrics.status, QStringLiteral("idle"));
        QCOMPARE(lyrics.index, -1);
        QVERIFY(lyrics.currentKey.isEmpty());
        QCOMPARE(lyrics.offsetMs, 500.0);
    }

    RHINE_TEST(match_recording_and_track_key, "跨平台录音匹配判定与曲目键规范化") {
        const QJsonObject track{{"kind", "song"},
                                {"provider", "local"},
                                {"id", "track-1"},
                                {"title", "Control's Wishes"},
                                {"artist", "塞壬唱片-MSR"},
                                {"duration", 210000}};
        QVERIFY(!LyricsController::trackKey(track).isEmpty());
        QVERIFY(LyricsController::trackKey(QJsonObject{}).isEmpty());

        const QJsonObject matching{{"title", "Control's Wishes"},
                                   {"artist", "塞壬唱片-MSR"},
                                   {"duration", 211000}};
        const QJsonObject mismatchedTitle{{"title", "Completely Different"},
                                          {"artist", "塞壬唱片-MSR"},
                                          {"duration", 210000}};
        const QJsonObject mismatchedDuration{{"title", "Control's Wishes"},
                                             {"artist", "塞壬唱片-MSR"},
                                             {"duration", 60000}};
        QVERIFY(LyricsController::sameRecording(track, matching));
        QVERIFY(!LyricsController::sameRecording(track, mismatchedTitle));
        QVERIFY(!LyricsController::sameRecording(track, mismatchedDuration));
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(LyricsControllerTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    LyricsControllerTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "LyricsControllerChecks.moc"
