#include "support/QtTestDiscovery.h"
#include "NativeScene.h"
#include "SceneRackVisibility.h"

#include <QCoreApplication>
#include <cmath>

namespace {
// Engine::resize 先归一化舞台高度，直接传窗口尺寸会掩盖临界比例的舍入误差。
void resizeWindow(NativeScene &scene, int width, int height) {
    scene.resize(width / (height / 1080.), 1080.);
}

void prepareArchive(NativeScene &scene, bool glass) {
    scene.theme(glass);
    scene.setGlassCase(glass);
    scene.setMode("archive");
    const QJsonObject song{{"key", "fixture-song"}, {"kind", "song"}};
    scene.setArchiveColumns(
        QJsonArray{QJsonObject{{"key", "fixture"}, {"position", 0}, {"songs", QJsonArray{song}}}}, 0, 0);
    scene.musicIdentity(song["key"].toString());
}

void openSong(NativeScene &scene, bool glass = true) {
    prepareArchive(scene, glass);
    scene.setMode("detail");
}

struct Parts {
    int racks = 0;
    int spines = 0;
    bool disc = false;
};

Parts parts(const QJsonObject &frame) {
    Parts found;
    for (const auto &entry : frame["draws"].toArray()) {
        const auto draw = entry.toObject();
        if (draw["name"] == "CD_Spine") {
            found.spines += draw["count"].toInt();
        } else if (draw["rhineSceneScope"] == "rack") {
            found.racks += draw["count"].toInt();
        } else if (draw["musicSelected"].toBool() &&
                   (draw["name"] == "Glass_Disc" || draw["name"] == "Frosted_Polymer")) {
            found.disc = true;
        }
    }
    return found;
}

// 冻结后比较实际帧描述，忽略时钟、诊断数据和弹簧尾段的亚像素差异。
QJsonValue rounded(QJsonValue value) {
    if (value.isDouble()) {
        return std::round(value.toDouble() * 1000.) / 1000.;
    }
    if (value.isArray()) {
        QJsonArray result;
        for (const auto &item : value.toArray()) {
            result.append(rounded(item));
        }
        return result;
    }
    if (value.isObject()) {
        auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            it.value() = rounded(it.value());
        }
        return object;
    }
    return value;
}

QJsonValue stableFrame(QJsonObject frame) {
    for (const auto key : {"time", "stats", "labels", "boot", "pointerCursor", "jitter", "temporalReset"}) {
        frame.remove(key);
    }
    return rounded(frame);
}
}

class SceneRackTests : public QObject {
    Q_OBJECT

  private:
    const QString root = qEnvironmentVariable("RHINE_RESOURCES");

    RHINE_TEST(visibility_limits, "架体仅在极窄竖屏抽出唱片后隐藏，查看器和回位完成时恢复") {
        QVERIFY(songPageRackHidden(true, false, .2799, .5, false, false));
        QVERIFY(!songPageRackHidden(true, false, .28, .5, true, false));
        QVERIFY(!songPageRackHidden(true, false, .2801, .5, false, false));
        QVERIFY(!songPageRackHidden(false, false, 1.78, .5, false, true));
        QVERIFY(!songPageRackHidden(true, true, .25, .5, false, true));
        QVERIFY(!songPageRackHidden(true, false, .25, .02, false, true));
        QVERIFY(!songPageRackHidden(true, false, .5, 0., false, true));
        QVERIFY(songPageRackHidden(true, false, .5, .5, false, true));
        QVERIFY(!songPageRackHidden(true, false, .5, .5, true, true));
    }

    Q_SLOT void keep_boot_racks_data() {
        QTest::addColumn<bool>("glass");
        QTest::newRow("classic") << false;
        QTest::newRow("glass") << true;
    }

    RHINE_TEST(keep_boot_racks, "极窄竖屏启动镜头拉近时保留两种主题的架体和玻璃书脊") {
        QFETCH(bool, glass);
        NativeScene scene(root);
        QVERIFY2(scene.ready(), qPrintable(scene.failure));
        resizeWindow(scene, 345, 1339);
        scene.theme(glass);
        scene.setGlassCase(glass);
        scene.setMode("boot");
        for (double time : {27.483333, 27.5, 27.8, 28.4}) {
            scene.freeze(time);
            const auto frame = scene.sample(time);
            QCOMPARE(frame["mode"].toString(), QStringLiteral("boot"));
            QCOMPARE(frame["time"].toDouble(), time);
            QCOMPARE(frame["glassCase"].toBool(), glass);
            QVERIFY(!frame["rackHidden"].toBool());
            const auto drawn = parts(frame);
            QVERIFY(drawn.racks > 0);
            QCOMPARE(drawn.spines > 1, glass);
        }
    }

    Q_SLOT void boot_to_archive_data() {
        keep_boot_racks_data();
    }

    RHINE_TEST(boot_to_archive, "极窄竖屏启动结束直接进入资料库时持续显示架体") {
        QFETCH(bool, glass);
        NativeScene scene(root);
        QVERIFY2(scene.ready(), qPrintable(scene.failure));
        resizeWindow(scene, 345, 1339);
        prepareArchive(scene, glass);
        scene.setMode("boot");
        scene.freeze(35. - 1. / 60.);
        const auto before = scene.sample(0., true, false);
        QCOMPARE(before["mode"].toString(), QStringLiteral("boot"));
        QVERIFY(parts(before).racks > 0);
        scene.freeze(35.);
        QVERIFY(scene.bootFinishedAt(1. / 60.));
        scene.setMode("archive");
        scene.freeze(std::nullopt);
        for (int i = 1; i <= 120; ++i) {
            const auto frame = scene.sample(i / 60., true, false);
            QCOMPARE(frame["mode"].toString(), QStringLiteral("archive"));
            const auto drawn = parts(frame);
            QVERIFY(drawn.racks > 0);
            QCOMPARE(drawn.spines > 1, glass);
            QVERIFY(!frame["rackHidden"].toBool());
        }
    }

    Q_SLOT void normalized_boundary_data() {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("hidden");
        QTest::newRow("below") << 349 << 1250 << true;
        QTest::newRow("rounds-down") << 350 << 1250 << false;
        QTest::newRow("rounds-up") << 406 << 1450 << false;
        QTest::newRow("above") << 351 << 1250 << false;
    }

    RHINE_TEST(normalized_boundary, "窗口归一化后宽高比等于 0.28 时始终显示架体，低于边界时隐藏") {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, hidden);
        NativeScene scene(root);
        QVERIFY2(scene.ready(), qPrintable(scene.failure));
        resizeWindow(scene, width, height);
        openSong(scene);
        scene.reduced(true);
        for (int i = 0; i < 60; ++i) {
            scene.sample(i / 60., true, true);
        }
        QVERIFY(scene.detailSettled());
        QCOMPARE(scene.frame["rackHidden"].toBool(), hidden);
        QCOMPARE(parts(scene.frame).racks == 0, hidden);
    }

    Q_SLOT void keep_selected_record_data() {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("glass");
        QTest::addColumn<bool>("hidden");
        QTest::newRow("glass-narrow") << 345 << 1339 << true << true;
        QTest::newRow("classic-narrow") << 345 << 1339 << false << true;
        QTest::newRow("tall") << 344 << 1375 << true << true;
        QTest::newRow("phone") << 393 << 852 << true << false;
        QTest::newRow("portrait") << 720 << 1080 << true << false;
        QTest::newRow("landscape") << 1200 << 900 << true << false;
    }

    RHINE_TEST(keep_selected_record, "从资料库抽出唱片后保留主体与焦点书脊，停稳后帧内容不变") {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, glass);
        QFETCH(bool, hidden);
        NativeScene scene(root);
        QVERIFY2(scene.ready(), qPrintable(scene.failure));
        resizeWindow(scene, width, height);
        openSong(scene, glass);
        QVERIFY(scene.hasArchiveTracks());
        for (int i = 0; i < 460; ++i) {
            scene.sample(i / 60., true, true);
        }
        QVERIFY(scene.detailSettled());
        QCOMPARE(scene.frame["rackHidden"].toBool(), hidden);
        const auto drawn = parts(scene.frame);
        QCOMPARE(drawn.racks == 0, hidden);
        QVERIFY(drawn.disc);
        if (hidden) {
            QCOMPARE(drawn.spines, glass ? 1 : 0);
        } else {
            QVERIFY(drawn.spines > 1);
        }
        const auto frozen = stableFrame(scene.sample(460 / 60., true, true));
        QCOMPARE(stableFrame(scene.sample(461 / 60., true, true)), frozen);
    }

    RHINE_TEST(restore_after_return, "减少动态效果时首帧保留架体，抽出后隐藏，回到资料库恢复") {
        NativeScene scene(root);
        QVERIFY2(scene.ready(), qPrintable(scene.failure));
        resizeWindow(scene, 344, 1375);
        openSong(scene);
        scene.reduced(true);
        const auto first = scene.sample(0., true, true);
        QVERIFY(scene.cameraSettled());
        QVERIFY(!first["rackHidden"].toBool());
        QVERIFY(parts(first).racks > 0);
        for (int i = 1; i < 60; ++i) {
            scene.sample(i / 60., true, true);
        }
        QVERIFY(scene.frame["rackHidden"].toBool());
        scene.setMode("archive");
        for (int i = 60; i < 120; ++i) {
            scene.sample(i / 60.);
        }
        QVERIFY(!scene.frame["rackHidden"].toBool());
        QVERIFY(parts(scene.frame).racks > 0);
        QVERIFY(parts(scene.frame).spines > 1);
    }

    RHINE_TEST(wait_for_camera, "窄屏放宽时等镜头停稳再恢复架体") {
        NativeScene scene(root);
        QVERIFY2(scene.ready(), qPrintable(scene.failure));
        resizeWindow(scene, 344, 1375);
        openSong(scene);
        for (int i = 0; i < 460; ++i) {
            scene.sample(i / 60., true, true);
        }
        QVERIFY(scene.frame["rackHidden"].toBool());
        resizeWindow(scene, 600, 1100);
        for (int i = 460; i < 640; ++i) {
            const auto frame = scene.sample(i / 60., true, true);
            if (i == 460) {
                QVERIFY(!scene.cameraSettled());
            }
            QCOMPARE(frame["rackHidden"].toBool(), !scene.cameraSettled());
        }
        QVERIFY(scene.cameraSettled());
        QVERIFY(parts(scene.frame).racks > 0);
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(SceneRackTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    SceneRackTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "SceneRackChecks.moc"
