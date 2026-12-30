#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "Host.h"
#include "MusicApi.h"
#include "PlaybackQueue.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace {

QJsonObject makeSong(const QString &id, const QString &title = {}) {
    return QJsonObject{{"kind", "song"},
                       {"provider", "fixture"},
                       {"id", id},
                       {"title", title.isEmpty() ? ("Song " + id) : title},
                       {"artist", "Fixture Artist"}};
}

struct QueueRig {
    QTemporaryDir storage;
    std::unique_ptr<Host> host;
    std::unique_ptr<MusicApi> api;
    std::unique_ptr<PlaybackQueue> queue;

    QueueRig() {
        if (storage.isValid() && AppStorage::initializePortable(storage.path()).isEmpty()) {
            host = std::make_unique<Host>(QString(), true);
            api = std::make_unique<MusicApi>(host.get());
            queue = std::make_unique<PlaybackQueue>(api.get());
        }
    }
};

} // namespace

class PlaybackQueueBoundaryTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(handle_empty_and_single, "空队列、单曲循环与越界索引安全边界") {
        QueueRig rig;
        QVERIFY(rig.queue != nullptr);
        auto &queue = *rig.queue;

        // 空队列下所有导航、读取与删除操作均应安全返回无效状态。
        QVERIFY(queue.isEmpty());
        QCOMPARE(queue.size(), 0);
        QCOMPARE(queue.index(), -1);
        QVERIFY(queue.current().isEmpty());
        QVERIFY(queue.at(-1).isEmpty());
        QVERIFY(queue.at(0).isEmpty());
        QVERIFY(!queue.remove(-1));
        QVERIFY(!queue.remove(0));
        QCOMPARE(queue.nextIndex(QStringLiteral("sequence")), -1);
        QCOMPARE(queue.nextIndex(QStringLiteral("loop")), -1);
        QCOMPARE(queue.nextIndex(QStringLiteral("single")), -1);
        QCOMPARE(queue.navigate(1, QStringLiteral("sequence")), -1);
        QCOMPARE(queue.navigate(-1, QStringLiteral("loop")), -1);

        // 单曲队列在不同播放模式下的切歌边界（off 顺序停止 / all 列表循环 / one 单曲循环）。
        const auto single = makeSong(QStringLiteral("s1"));
        queue.replace(QJsonArray{single}, single);
        QCOMPARE(queue.size(), 1);
        QCOMPARE(queue.index(), 0);
        QCOMPARE(queue.nextIndex(QStringLiteral("off")), -1);
        QCOMPARE(queue.nextIndex(QStringLiteral("all")), 0);
        QCOMPARE(queue.nextIndex(QStringLiteral("one")), 0);
        QCOMPARE(queue.navigate(1, QStringLiteral("off")), -1);
        QCOMPARE(queue.navigate(1, QStringLiteral("all")), 0);
        QCOMPARE(queue.navigate(-1, QStringLiteral("all")), 0);
        QCOMPARE(queue.navigate(1, QStringLiteral("one")), 0);
        QCOMPARE(queue.navigate(-1, QStringLiteral("one")), 0);

        // 越界选择不破坏当前有效索引。
        queue.select(-5);
        QCOMPARE(queue.index(), 0);
        queue.select(99);
        QCOMPARE(queue.index(), 0);

        // 队列保护当前正在播放项：直接 remove(currentIndex) 必须拒绝并返回 false。
        QVERIFY(!queue.remove(0));
        QCOMPARE(queue.size(), 1);
        queue.clear();
        QVERIFY(queue.isEmpty());
        QCOMPARE(queue.index(), -1);
    }

    RHINE_TEST(remove_and_shuffle_edges, "删除当前/首尾曲目、身份校验与随机顺序恢复") {
        QueueRig rig;
        QVERIFY(rig.queue != nullptr);
        auto &queue = *rig.queue;

        const QJsonArray tracks{
            makeSong(QStringLiteral("a")),
            makeSong(QStringLiteral("b")),
            makeSong(QStringLiteral("c")),
            makeSong(QStringLiteral("d")),
        };
        queue.replace(tracks, makeSong(QStringLiteral("b")));
        QCOMPARE(queue.index(), 1);

        // updateCurrent 必须校验曲目身份，身份不一致时忽略，避免错覆盖元数据。
        queue.updateCurrent(makeSong(QStringLiteral("z"), QStringLiteral("Wrong")));
        QCOMPARE(queue.current().value(QStringLiteral("title")).toString(), QStringLiteral("Song b"));
        queue.updateCurrent(makeSong(QStringLiteral("b"), QStringLiteral("Updated B")));
        QCOMPARE(queue.current().value(QStringLiteral("title")).toString(), QStringLiteral("Updated B"));

        // 删除当前项之前的曲目时，当前索引前移以继续指向同一首歌；删除当前项本身被拒绝。
        QVERIFY(!queue.remove(1));
        QVERIFY(queue.remove(0));
        QCOMPARE(queue.size(), 3);
        QCOMPARE(queue.index(), 0);
        QCOMPARE(queue.current().value(QStringLiteral("id")).toString(), QStringLiteral("b"));

        // 删除队尾非当前曲目后，队列缩减且当前索引不变。
        QVERIFY(queue.remove(2));
        QCOMPARE(queue.size(), 2);
        QCOMPARE(queue.index(), 0);
        QCOMPARE(queue.current().value(QStringLiteral("id")).toString(), QStringLiteral("b"));

        // 开启随机再关闭随机，应恢复原始顺序且保持当前曲目不变。
        queue.replace(tracks, makeSong(QStringLiteral("c")));
        QCOMPARE(queue.index(), 2);
        queue.setShuffle(true);
        QCOMPARE(queue.current().value(QStringLiteral("id")).toString(), QStringLiteral("c"));
        QCOMPARE(queue.orderBeforeShuffle().size(), 4);
        queue.setShuffle(false);
        QCOMPARE(queue.current().value(QStringLiteral("id")).toString(), QStringLiteral("c"));
        QCOMPARE(queue.at(0).value(QStringLiteral("id")).toString(), QStringLiteral("a"));
        QCOMPARE(queue.at(1).value(QStringLiteral("id")).toString(), QStringLiteral("b"));
        QCOMPARE(queue.at(2).value(QStringLiteral("id")).toString(), QStringLiteral("c"));
        QCOMPARE(queue.at(3).value(QStringLiteral("id")).toString(), QStringLiteral("d"));

        // clearUpcoming 保留当前曲目，移除后续待播项。
        queue.clearUpcoming(queue.current());
        QCOMPARE(queue.size(), 1);
        QCOMPARE(queue.index(), 0);
        QCOMPARE(queue.current().value(QStringLiteral("id")).toString(), QStringLiteral("c"));
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(PlaybackQueueBoundaryTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    PlaybackQueueBoundaryTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "PlaybackQueueBoundaryChecks.moc"
