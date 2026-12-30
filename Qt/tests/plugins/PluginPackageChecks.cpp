#include "../support/QtTestDiscovery.h"
#include "PluginPackage.h"

#include <QCoreApplication>
#include <QJsonObject>

class PluginPackageTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(reject_traversal_and_reserved, "拒绝路径穿越、Windows 保留设备名与非法插件 ID") {
        // 合法插件 ID 与官方/第三方徽章文案。
        QVERIFY(PluginPackage::validId(QStringLiteral("demo-source-1")));
        QVERIFY(PluginPackage::validId(QString(40, QLatin1Char('a'))));
        QCOMPARE(PluginPackage::badge(QJsonObject{{"official", true}}), QStringLiteral("【官方】"));
        QCOMPARE(PluginPackage::badge(QJsonObject{{"official", false}}), QStringLiteral("【第三方】"));

        // 拒绝保留内置 ID、大小写、下划线、超长、空串与 Windows 保留设备名。
        for (const QString &badId : {QString(), QStringLiteral("local"), QStringLiteral("siren"),
                                     QStringLiteral("Upper"), QStringLiteral("under_score"),
                                     QString(41, QLatin1Char('a')), QStringLiteral("con"),
                                     QStringLiteral("nul"), QStringLiteral("com1"), QStringLiteral("lpt1")}) {
            QVERIFY2(!PluginPackage::validId(badId), qPrintable(badId));
        }

        // 合法相对路径。
        QVERIFY(PluginPackage::relativePath(QStringLiteral("index.cjs")));
        QVERIFY(PluginPackage::relativePath(QStringLiteral("lib/adapters/v2/entry.cjs")));

        // 拒绝路径穿越、绝对路径、反斜杠、URL/控制字符、末尾点/空格、超长与保留设备名。
        const QStringList badPaths{
            QString(),
            QStringLiteral("/etc/passwd"),
            QStringLiteral("a/"),
            QStringLiteral("a//b"),
            QStringLiteral("."),
            QStringLiteral(".."),
            QStringLiteral("a/../b"),
            QStringLiteral("a\\b.cjs"),
            QStringLiteral("C:index.cjs"),
            QStringLiteral("a%2fb.cjs"),
            QStringLiteral("a?x=1"),
            QStringLiteral("a#frag"),
            QStringLiteral("dir/file."),
            QStringLiteral("dir/file "),
            QStringLiteral("dir/CON.txt"),
            QStringLiteral("dir/aux"),
            QStringLiteral("dir/LPT1.cjs"),
            QStringLiteral("dir/bad\x01name.cjs"),
            QStringLiteral("dir/bad\x7fname.cjs"),
            QString(241, QLatin1Char('x')),
        };
        for (const QString &badPath : badPaths) {
            QVERIFY2(!PluginPackage::relativePath(badPath), qPrintable(badPath));
        }
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(PluginPackageTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    PluginPackageTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "PluginPackageChecks.moc"
