#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

class StorageBoundaryTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(initialize_and_reject_invalid, "便携存储初始化隔离路径并拒绝不可写文件占位") {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        // 正常初始化应在目标目录下创建独立的 data/cache/tmp 子目录与独立配置。
        const auto validDir = root.path() + QStringLiteral("/portable-ok");
        QVERIFY(QDir().mkpath(validDir));
        const auto error = AppStorage::initializePortable(validDir);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(AppStorage::dataDirectory().startsWith(validDir));
        QVERIFY(AppStorage::cacheDirectory().startsWith(validDir));
        QVERIFY(AppStorage::temporaryDirectory().startsWith(validDir));

        auto settings = AppStorage::settings();
        settings.setValue(QStringLiteral("probe/key"), QStringLiteral("value"));
        settings.sync();
        QCOMPARE(AppStorage::settings().value(QStringLiteral("probe/key")).toString(), QStringLiteral("value"));

        // 用普通文件占据目标路径时，初始化必须返回明确错误而不是崩溃。
        const auto blockedPath = root.path() + QStringLiteral("/blocked-file");
        QFile blocker(blockedPath);
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.write("occupied");
        blocker.close();
        QVERIFY(QFileInfo(blockedPath).isFile());
        const auto failError = AppStorage::initializePortable(blockedPath);
        QVERIFY(!failError.isEmpty());
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(StorageBoundaryTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    StorageBoundaryTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "StorageBoundaryChecks.moc"
