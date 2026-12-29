#include "../support/QtTestDiscovery.h"
#include "HudScroll.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <limits>

class HudScrollTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(flick_and_row_boundaries, "惯性滚动非法速度拒绝、行列表像素同步与轨道裁剪边界") {
        // 非法速度（NaN/Inf）、过低速度、无滚动余量与贴边反向惯性均返回空。
        QVERIFY(!HudScroll::Flick::begin(100, 500, std::numeric_limits<double>::quiet_NaN(), 0).has_value());
        QVERIFY(!HudScroll::Flick::begin(100, 500, std::numeric_limits<double>::infinity(), 0).has_value());
        QVERIFY(!HudScroll::Flick::begin(100, 500, 50.0, 0).has_value());
        QVERIFY(!HudScroll::Flick::begin(0, 0, 500.0, 0).has_value());
        QVERIFY(!HudScroll::Flick::begin(0, 500, -500.0, 0).has_value());
        QVERIFY(!HudScroll::Flick::begin(500, 500, 500.0, 0).has_value());

        const auto flick = HudScroll::Flick::begin(100, 1000, 5000.0, 1.0);
        QVERIFY(flick.has_value());
        QCOMPARE(flick->velocity, 2300.0);
        QVERIFY(flick->sample(1.0) == 100.0);
        QVERIFY(flick->sample(1.0 + flick->duration) > 100.0);
        QVERIFY(flick->finished(1.0 + flick->duration, 900.0, 1000.0));

        // RowScroll：零行高与空列表安全归零；正常同步、外部修改覆盖与越界裁剪。
        HudScroll::RowScroll rowScroll;
        int field = 5;
        QCOMPARE(rowScroll.sync(field, 0.0, 10), 0.0);
        QCOMPARE(field, 0);
        QCOMPARE(rowScroll.sync(field, 40.0, 0), 0.0);
        QCOMPARE(field, 0);

        field = 2;
        rowScroll.sync(field, 40.0, 5);
        QCOMPARE(rowScroll.position, 80.0);
        rowScroll.scrollBy(20.0, 5, field);
        QCOMPARE(field, 2);
        QCOMPARE(rowScroll.shift(), 20.0);
        rowScroll.scrollBy(9999.0, 5, field);
        QCOMPARE(field, 5);
        rowScroll.scrollBy(-9999.0, 5, field);
        QCOMPARE(field, 0);

        // 可见范围与滚动轨道在空列表/无溢出场景安全降级。
        const auto emptyRange = HudScroll::visibleRange(0, 400, 40, 0);
        QCOMPARE(emptyRange.last, -1);
        const auto hiddenRail = HudScroll::rail(QRectF(0, 0, 8, 200), 150, 200, 0);
        QVERIFY(!hiddenRail.visible);
        const auto activeRail = HudScroll::rail(QRectF(0, 0, 8, 200), 1000, 200, 400);
        QVERIFY(activeRail.visible);
        QVERIFY(activeRail.thumb.height() >= 30.0 && activeRail.thumb.height() <= 40.0);

        // clipHits 移除视口外命中项并裁剪半截项。
        QJsonArray hits{
            QJsonObject{{"action", "header"}, {"x", 0}, {"y", 0}, {"width", 100}, {"height", 20}},
            QJsonObject{{"action", "outside"}, {"x", 0}, {"y", 300}, {"width", 100}, {"height", 20}},
            QJsonObject{{"action", "partial"}, {"x", 0}, {"y", 90}, {"width", 100}, {"height", 40}},
        };
        HudScroll::clipHits(hits, 1, QRectF(0, 20, 100, 80));
        QCOMPARE(hits.size(), 2);
        QCOMPARE(hits.at(0).toObject().value(QStringLiteral("action")).toString(), QStringLiteral("header"));
        QCOMPARE(hits.at(1).toObject().value(QStringLiteral("action")).toString(), QStringLiteral("partial"));
        QCOMPARE(hits.at(1).toObject().value(QStringLiteral("height")).toDouble(), 10.0);
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(HudScrollTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    HudScrollTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "HudScrollChecks.moc"
