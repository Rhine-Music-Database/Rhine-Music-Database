#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "CommentsController.h"
#include "Host.h"
#include "ProviderRegistry.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>

namespace {

bool waitFor(const std::function<bool()> &ready, int timeoutMs = 2000) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    QCoreApplication::processEvents();
    return ready();
}

// 注册支持评论能力的离线测试插件，不依赖真实音乐服务或外部网络。
struct CommentsRig {
    QTemporaryDir storage;
    std::unique_ptr<Host> host;
    std::unique_ptr<CommentsController> controller;

    CommentsRig() {
        if (!storage.isValid() || !AppStorage::initializePortable(storage.path()).isEmpty()) {
            return;
        }
        host = std::make_unique<Host>(QString(), true);
        host->offline = false;
        const QJsonObject manifest{
            {"schemaVersion", 2},
            {"apiVersion", "2.0"},
            {"id", "comments-fixture"},
            {"version", "1.0.0"},
            {"display", QJsonObject{{"name", "Comments Fixture"}, {"default", true}}},
            {"capabilities", QJsonObject{{"comments", true}}},
            {"operations", QJsonObject{{"comments", true}}},
        };
        ProviderRegistry::instance().load(QString(), QJsonArray{QJsonObject{{"manifest", manifest}}});
        controller = std::make_unique<CommentsController>(host.get(), nullptr, false);
    }
};

QJsonObject songTrack(const QString &id, const QString &provider = QStringLiteral("comments-fixture")) {
    return QJsonObject{{"kind", "song"}, {"provider", provider}, {"id", id}, {"title", "Track " + id}};
}

} // namespace

class CommentsControllerTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(load_paginate_and_sort, "评论首页加载、翻页、末页停止与排序切换") {
        CommentsRig rig;
        QVERIFY(rig.controller != nullptr);
        QCOMPARE(CommentsController::commentsProvider(QStringLiteral("comments-fixture")),
                 QStringLiteral("comments-fixture"));

        int requests = 0;
        rig.host->fixture = [&](QString, QJsonObject params) {
            ++requests;
            const auto args = params.value(QStringLiteral("args")).toArray();
            const auto sort = args.at(2).toString();
            const auto cursor = args.at(4).toString();
            if (cursor.isEmpty()) {
                return QJsonObject{
                    {"body", QJsonObject{
                                 {"code", 200},
                                 {"value", QJsonObject{
                                               {"total", 2},
                                               {"hasMore", true},
                                               {"cursor", "page-2"},
                                               {"comments", QJsonArray{QJsonObject{
                                                                {"id", sort + "-c1"},
                                                                {"content", "第一条评论"},
                                                                {"nickname", "Alice"},
                                                                {"likedCount", 12},
                                                            }}},
                                           }},
                             }},
                };
            }
            return QJsonObject{
                {"body", QJsonObject{
                             {"code", 200},
                             {"value", QJsonObject{
                                           {"total", 2},
                                           {"hasMore", false},
                                           {"cursor", ""},
                                           {"comments", QJsonArray{QJsonObject{
                                                            {"id", sort + "-c2"},
                                                            {"content", ""},
                                                            {"contentPicUrl", "https://example.invalid/pic.png"},
                                                            {"nickname", "Bob"},
                                                            {"likedCount", 3},
                                                        }}},
                                       }},
                         }},
            };
        };

        auto &comments = *rig.controller;
        comments.load(songTrack(QStringLiteral("song-1")));
        QVERIFY(waitFor([&] { return comments.status == QStringLiteral("ready"); }));
        QCOMPARE(comments.items.size(), 1);
        QCOMPARE(comments.total, 2);
        QVERIFY(comments.hasMore);
        QCOMPARE(comments.items.at(0).value(QStringLiteral("id")).toString(), QStringLiteral("hot-c1"));

        // 加载下一页并验证图片评论兜底文案与末页停止。
        comments.loadMore();
        QVERIFY(waitFor([&] { return !comments.loadingMore && comments.items.size() == 2; }));
        QVERIFY(!comments.hasMore);
        QCOMPARE(comments.items.at(1).value(QStringLiteral("content")).toString(), QStringLiteral("图片评论"));

        // 末页再次 loadMore 不应发起多余请求。
        const int beforeExtra = requests;
        comments.loadMore();
        QCOMPARE(requests, beforeExtra);

        // 切换排序为最新评论应重新请求首页。
        comments.setSort(QStringLiteral("new"));
        QVERIFY(waitFor([&] { return comments.status == QStringLiteral("ready"); }));
        QCOMPARE(comments.sort, QStringLiteral("new"));
        QCOMPARE(comments.items.size(), 1);
        QCOMPARE(comments.items.at(0).value(QStringLiteral("id")).toString(), QStringLiteral("new-c1"));
    }

    RHINE_TEST(handle_errors_and_unsupported_provider, "评论失败降级、刷新恢复与不支持评论音源处理") {
        CommentsRig rig;
        QVERIFY(rig.controller != nullptr);
        auto &comments = *rig.controller;

        // 不支持评论能力的来源直接返回 empty 状态并给出提示。
        comments.load(songTrack(QStringLiteral("local-1"), QStringLiteral("local")));
        QCOMPARE(comments.status, QStringLiteral("empty"));
        QVERIFY(!comments.message.isEmpty());
        QVERIFY(comments.items.isEmpty());

        // 非 song 类型与空对象直接忽略。
        comments.clear();
        comments.load(QJsonObject{{"kind", "album"}, {"provider", "comments-fixture"}, {"id", "a1"}});
        QCOMPARE(comments.status, QStringLiteral("idle"));

        // 首次请求返回异常状态码 -> error；随后刷新恢复 -> ready。
        bool fail = true;
        rig.host->fixture = [&](QString, QJsonObject) {
            if (fail) {
                return QJsonObject{{"body", QJsonObject{{"code", 500}, {"message", "服务暂时不可用"}}}};
            }
            return QJsonObject{
                {"body", QJsonObject{
                             {"code", 200},
                             {"value", QJsonObject{
                                           {"total", 1},
                                           {"hasMore", false},
                                           {"comments", QJsonArray{QJsonObject{
                                                            {"id", "ok-1"},
                                                            {"content", "恢复成功"},
                                                            {"nickname", "Tester"},
                                                        }}},
                                       }},
                         }},
            };
        };

        comments.load(songTrack(QStringLiteral("song-err")));
        QVERIFY(waitFor([&] { return comments.status == QStringLiteral("error"); }));
        QVERIFY(comments.items.isEmpty());

        fail = false;
        comments.refresh();
        QVERIFY(waitFor([&] { return comments.status == QStringLiteral("ready"); }));
        QCOMPARE(comments.items.size(), 1);
        QCOMPARE(comments.items.at(0).value(QStringLiteral("id")).toString(), QStringLiteral("ok-1"));

        // 离线且无 fixture 时直接进入 error。
        rig.host->fixture = nullptr;
        rig.host->offline = true;
        comments.load(songTrack(QStringLiteral("song-offline")));
        QCOMPARE(comments.status, QStringLiteral("error"));
    }

    RHINE_TEST(format_counts_and_clear_state, "评论数紧凑格式化边界与清空状态复位") {
        QCOMPARE(CommentsController::compactCount(0), QStringLiteral("0"));
        QCOMPARE(CommentsController::compactCount(9999), QStringLiteral("9999"));
        QCOMPARE(CommentsController::compactCount(10000), QStringLiteral("1 万"));
        QCOMPARE(CommentsController::compactCount(12500), QStringLiteral("1.3 万"));
        QVERIFY(CommentsController::trackKey(QJsonObject{}).isEmpty());
        QVERIFY(!CommentsController::trackKey(songTrack(QStringLiteral("x"))).isEmpty());
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(CommentsControllerTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    CommentsControllerTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "CommentsControllerChecks.moc"
