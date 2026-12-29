#include "../support/QtTestDiscovery.h"
#include "LocalCollections.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace {

bool writeText(const QString &path, const QByteArray &content) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

} // namespace

class LocalCollectionsTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(manage_playlists_and_tracks, "自建歌单增删改、曲目去重倒序与边界名称校验") {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        LocalCollections collections(QStringLiteral("siren"), dir.path());

        // 空名称与超长（>100 字符）名称必须被拒绝。
        QVERIFY(collections.createPlaylist(QStringLiteral("   ")).isEmpty());
        QVERIFY(collections.createPlaylist(QString(101, QLatin1Char('A'))).isEmpty());

        const auto created = collections.createPlaylist(QStringLiteral("  夜间精选  "));
        QVERIFY(!created.isEmpty());
        const auto id = created.value(QStringLiteral("id")).toString();
        QCOMPARE(created.value(QStringLiteral("title")).toString(), QStringLiteral("夜间精选"));
        QCOMPARE(collections.playlists().size(), 1);

        // 重命名校验合法与非法输入。
        QVERIFY(!collections.renamePlaylist(QStringLiteral("missing"), QStringLiteral("新名")));
        QVERIFY(!collections.renamePlaylist(id, QStringLiteral("   ")));
        QVERIFY(!collections.renamePlaylist(id, QString(101, QLatin1Char('B'))));
        QVERIFY(collections.renamePlaylist(id, QStringLiteral("白昼清单")));
        QCOMPARE(collections.playlist(id).value(QStringLiteral("title")).toString(), QStringLiteral("白昼清单"));

        // 添加曲目：拒绝空 ID 与未知歌单，重复添加幂等，读取为从新到旧。
        QVERIFY(!collections.addTrack(QStringLiteral("missing"), QStringLiteral("t1")));
        QVERIFY(!collections.addTrack(id, QString()));
        QVERIFY(collections.addTrack(id, QStringLiteral("t1")));
        QVERIFY(collections.addTrack(id, QStringLiteral("t2")));
        QVERIFY(collections.addTrack(id, QStringLiteral("t1")));
        QCOMPARE(collections.tracks(id), QStringList({QStringLiteral("t2"), QStringLiteral("t1")}));

        // 重建实例应完整持久化恢复。
        {
            LocalCollections reloaded(QStringLiteral("siren"), dir.path());
            QCOMPARE(reloaded.playlists().size(), 1);
            QCOMPARE(reloaded.playlist(id).value(QStringLiteral("title")).toString(), QStringLiteral("白昼清单"));
            QCOMPARE(reloaded.tracks(id), QStringList({QStringLiteral("t2"), QStringLiteral("t1")}));
        }

        // 移除曲目与删除歌单。
        QVERIFY(!collections.removeTrack(QStringLiteral("missing"), QStringLiteral("t1")));
        QVERIFY(collections.removeTrack(id, QStringLiteral("t1")));
        QCOMPARE(collections.tracks(id), QStringList({QStringLiteral("t2")}));
        QVERIFY(!collections.deletePlaylist(QStringLiteral("missing")));
        QVERIFY(collections.deletePlaylist(id));
        QVERIFY(collections.playlists().isEmpty());
    }

    RHINE_TEST(recover_corrupt_storage, "损坏收藏文件、错误版本与重复 ID 加载降级恢复") {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto filePath = dir.path() + QStringLiteral("/siren.json");

        // 1. 损坏 JSON：安全降级为空集合，不崩溃且后续写入可恢复。
        QVERIFY(writeText(filePath, "{broken json"));
        {
            LocalCollections broken(QStringLiteral("siren"), dir.path());
            QVERIFY(broken.likedIDs().isEmpty());
            QVERIFY(broken.playlists().isEmpty());
        }

        // 2. 不匹配版本与不匹配 provider：拒绝加载脏数据。
        QVERIFY(writeText(filePath, R"({"version":2,"provider":"siren","liked":["a"]})"));
        {
            LocalCollections wrongVersion(QStringLiteral("siren"), dir.path());
            QVERIFY(wrongVersion.likedIDs().isEmpty());
        }
        QVERIFY(writeText(filePath, R"({"version":1,"provider":"other","liked":["a"]})"));
        {
            LocalCollections wrongProvider(QStringLiteral("siren"), dir.path());
            QVERIFY(wrongProvider.likedIDs().isEmpty());
        }

        // 3. 合法版本中含重复 ID、空字符串与缺少名称的坏歌单条目：自动去重并过滤坏记录。
        const QJsonObject dirty{
            {"version", 1},
            {"provider", "siren"},
            {"liked", QJsonArray{"s1", "", "s2", "s1"}},
            {"playlists", QJsonArray{
                              QJsonObject{{"id", ""}, {"name", "无ID"}},
                              QJsonObject{{"id", "p-empty"}, {"name", "   "}},
                              QJsonObject{{"id", "p1"},
                                          {"name", "有效歌单"},
                                          {"createdAt", 1000},
                                          {"trackIDs", QJsonArray{"t1", "", "t2", "t1"}}},
                          }},
        };
        QVERIFY(writeText(filePath, QJsonDocument(dirty).toJson(QJsonDocument::Compact)));
        LocalCollections cleaned(QStringLiteral("siren"), dir.path());
        QCOMPARE(cleaned.likedIDs(), QStringList({QStringLiteral("s2"), QStringLiteral("s1")}));
        QCOMPARE(cleaned.playlists().size(), 1);
        QCOMPARE(cleaned.tracks(QStringLiteral("p1")), QStringList({QStringLiteral("t2"), QStringLiteral("t1")}));

        // setLiked 拒绝空 ID，重复喜欢/取消保持幂等。
        QVERIFY(!cleaned.setLiked(QString(), true));
        QVERIFY(cleaned.setLiked(QStringLiteral("s1"), true));
        QCOMPARE(cleaned.likedIDs().size(), 2);
        QVERIFY(cleaned.setLiked(QStringLiteral("nonexistent"), false));
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(LocalCollectionsTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    LocalCollectionsTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "LocalCollectionsChecks.moc"
