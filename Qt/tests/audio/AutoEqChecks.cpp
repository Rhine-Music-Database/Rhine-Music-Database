#include "../support/QtTestDiscovery.h"
#include "AutoEq.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

class AutoEqTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(apply_and_reject_invalid, "校验 AutoEq 参数应用、原子回滚与非法滤波器拒绝") {
        // 合法配置包含 PK / LS / HS 三种滤波器与合法前级增益。
        const QJsonObject validProfile{
            {"pa", -4.5},
            {"g", QJsonArray{
                      QJsonArray{60.0, 3.0, 0.71, "LSC"},
                      QJsonArray{1000.0, -2.5, 1.4, "PK"},
                      QJsonArray{8000.0, 1.5, 0.71, "HSC"},
                  }},
        };

        RhineDspConfig config{};
        QVERIFY(AutoEq::apply(validProfile, config));
        QCOMPARE(config.autoEq, 1u);
        QCOMPARE(config.count, 3u);
        QCOMPARE(config.preampDb, -4.5f);
        QCOMPARE(config.bands[0].kind, 1u);
        QCOMPARE(config.bands[1].kind, 0u);
        QCOMPARE(config.bands[2].kind, 2u);

        // 非法配置必须返回 false，且原子保留原有 config 不被破坏。
        auto expectRejected = [&](const QJsonObject &badProfile, const char *label) {
            RhineDspConfig preserved = config;
            QVERIFY2(!AutoEq::apply(badProfile, preserved), label);
            QCOMPARE(preserved.count, config.count);
            QCOMPARE(preserved.preampDb, config.preampDb);
            QCOMPARE(preserved.autoEq, config.autoEq);
        };

        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{}}}, "empty bands");
        expectRejected(QJsonObject{{"pa", 25.0}, {"g", QJsonArray{QJsonArray{1000.0, 1.0, 1.0, "PK"}}}},
                       "preamp above +24dB");
        expectRejected(QJsonObject{{"pa", -25.0}, {"g", QJsonArray{QJsonArray{1000.0, 1.0, 1.0, "PK"}}}},
                       "preamp below -24dB");
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{QJsonArray{5.0, 1.0, 1.0, "PK"}}}},
                       "frequency below 10Hz");
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{QJsonArray{30000.0, 1.0, 1.0, "PK"}}}},
                       "frequency above 24kHz");
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{QJsonArray{1000.0, 30.0, 1.0, "PK"}}}},
                       "gain above +24dB");
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{QJsonArray{1000.0, 1.0, 0.05, "PK"}}}},
                       "Q below 0.1");
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{QJsonArray{1000.0, 1.0, 1.0, "BP"}}}},
                       "unknown filter kind");
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", QJsonArray{QJsonArray{1000.0, 1.0, 1.0}}}},
                       "truncated band tuple");

        // 超过 31 个频段必须拒绝。
        QJsonArray tooMany;
        for (int i = 0; i < 32; ++i) {
            tooMany.append(QJsonArray{100.0 + i * 20.0, 1.0, 1.0, "PK"});
        }
        expectRejected(QJsonObject{{"pa", 0.0}, {"g", tooMany}}, "more than 31 bands");

        // 文本解析：标准 AutoEq 文本应成功解析，损坏文本返回空对象。
        const QByteArray text =
            "Preamp: -3.2 dB\n"
            "Filter 1: ON PK Fc 105 Hz Gain 2.4 dB Q 0.80\n"
            "Filter 2: ON LSC Fc 100 Hz Gain 1.5 dB Q 0.71\n";
        const auto parsed = AutoEq::parse(text);
        RhineDspConfig parsedConfig{};
        QVERIFY(AutoEq::apply(parsed, parsedConfig));
        QCOMPARE(parsedConfig.count, 2u);

        QVERIFY(AutoEq::parse("corrupted garbage without filters").isEmpty());
        QCOMPARE(AutoEq::normalize(QStringLiteral("Sony WH-1000XM5!")),
                 AutoEq::normalize(QStringLiteral("sony wh 1000xm5")));
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(AutoEqTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    AutoEqTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "AutoEqChecks.moc"
