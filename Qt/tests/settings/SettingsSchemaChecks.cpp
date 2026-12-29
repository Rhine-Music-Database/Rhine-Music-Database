#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "Host.h"
#include "SettingsSchema.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <limits>

namespace {

// 构造隔离的偏好存储上下文，避免污染用户配置。
struct SchemaRig {
    QTemporaryDir storage;
    std::unique_ptr<Host> host;
    SettingsSchema::SettingsContext context;

    SchemaRig() {
        if (storage.isValid() && AppStorage::initializePortable(storage.path()).isEmpty()) {
            host = std::make_unique<Host>(QString(), true);
            context.host = host.get();
        }
    }
};

} // namespace

class SettingsSchemaTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(validate_registry_and_defaults, "校验设置注册表完整性与默认值合法性") {
        SchemaRig rig;
        QVERIFY(rig.host != nullptr);

        const auto errors = SettingsSchema::validateRegistry();
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral("\n"))));
        QVERIFY(!SettingsSchema::descriptors().isEmpty());

        for (const auto &descriptor : SettingsSchema::descriptors()) {
            if (descriptor.storage == SettingsSchema::StorageType::None) {
                continue;
            }
            const auto fallback = SettingsSchema::resolvedDefault(descriptor, rig.context);
            const auto fromEmpty = SettingsSchema::normalize(descriptor, rig.context, QString());
            const auto fromDefault = SettingsSchema::normalize(descriptor, rig.context, fallback);
            // 标准化必须是幂等的：二次标准化结果与首次完全一致。
            const auto secondPass = SettingsSchema::normalize(descriptor, rig.context, fromEmpty);
            QVERIFY2(fromEmpty == secondPass,
                     qPrintable(QStringLiteral("非幂等设置项: %1 (%2 -> %3)")
                                    .arg(descriptor.id, fromEmpty, secondPass)));
            QVERIFY2(fromEmpty == fromDefault,
                     qPrintable(QStringLiteral("空值回退与默认值不一致: %1 (%2 vs %3)")
                                    .arg(descriptor.id, fromEmpty, fromDefault)));
        }
    }

    RHINE_TEST(normalize_numeric_limits, "校验数值设置上下界、离散档位与极端整数") {
        SchemaRig rig;
        QVERIFY(rig.host != nullptr);

        const auto *msaa = SettingsSchema::find(QStringLiteral("msaa"));
        QVERIFY(msaa != nullptr);
        // 离散档位 {2, 4, 8}：精确匹配、等距时保留较低档位、极端上下界不溢出。
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QStringLiteral("2")), QStringLiteral("2"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QStringLiteral("4")), QStringLiteral("4"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QStringLiteral("8")), QStringLiteral("8"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QStringLiteral("3")), QStringLiteral("2"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QStringLiteral("6")), QStringLiteral("4"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QStringLiteral("abc")), QStringLiteral("4"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QString::number(std::numeric_limits<int>::max())),
                 QStringLiteral("8"));
        QCOMPARE(SettingsSchema::normalize(*msaa, rig.context, QString::number(std::numeric_limits<int>::min())),
                 QStringLiteral("2"));

        // 连续整数设置项校验上下界裁剪、非法文本回退与幂等性。
        bool checkedRangeInt = false;
        for (const auto &descriptor : SettingsSchema::descriptors()) {
            if ((descriptor.storage != SettingsSchema::StorageType::Integer &&
                 descriptor.storage != SettingsSchema::StorageType::HudCachedInt) ||
                !descriptor.steps.isEmpty() || descriptor.id == QStringLiteral("render-scale") ||
                descriptor.maximum <= descriptor.minimum) {
                continue;
            }
            checkedRangeInt = true;
            const auto below = SettingsSchema::normalize(descriptor, rig.context,
                                                         QString::number(descriptor.minimum - 100));
            const auto above = SettingsSchema::normalize(descriptor, rig.context,
                                                         QString::number(descriptor.maximum + 100));
            const auto nonNumeric =
                SettingsSchema::normalize(descriptor, rig.context, QStringLiteral("not-a-number"));
            QCOMPARE(below, QString::number(descriptor.minimum));
            QCOMPARE(above, QString::number(descriptor.maximum));
            QCOMPARE(SettingsSchema::normalize(descriptor, rig.context, nonNumeric), nonNumeric);
        }
        QVERIFY(checkedRangeInt);

        if (const auto *band = SettingsSchema::find(QStringLiteral("dsp-band-1000"))) {
            QCOMPARE(SettingsSchema::normalize(*band, rig.context, QStringLiteral("-25.5")),
                     QString::number(band->minimum));
            QCOMPARE(SettingsSchema::normalize(*band, rig.context, QStringLiteral("25.5")),
                     QString::number(band->maximum));
            QCOMPARE(SettingsSchema::normalize(*band, rig.context, QStringLiteral("3.6")),
                     QStringLiteral("4"));
            QCOMPARE(SettingsSchema::normalize(*band, rig.context, QStringLiteral("NaN")),
                     SettingsSchema::resolvedDefault(*band, rig.context));
        }
    }

    RHINE_TEST(restore_invalid_values, "非法布尔与未知枚举值恢复为默认值") {
        SchemaRig rig;
        QVERIFY(rig.host != nullptr);

        const QStringList invalidInputs{
            QStringLiteral("invalid-option"), QStringLiteral("true"), QStringLiteral("1"),
            QStringLiteral("   "),            QStringLiteral("ON"),
        };
        for (const auto &descriptor : SettingsSchema::descriptors()) {
            if (descriptor.storage == SettingsSchema::StorageType::None ||
                descriptor.storage == SettingsSchema::StorageType::Integer ||
                descriptor.storage == SettingsSchema::StorageType::HudCachedInt) {
                continue;
            }
            const auto expected = SettingsSchema::normalize(descriptor, rig.context, QString());
            for (const auto &raw : invalidInputs) {
                const auto normalized = SettingsSchema::normalize(descriptor, rig.context, raw);
                QVERIFY2(normalized == expected,
                         qPrintable(QStringLiteral("非法输入未回退默认值: %1 raw=%2 got=%3 expected=%4")
                                        .arg(descriptor.id, raw, normalized, expected)));
            }
        }
    }

    RHINE_TEST(migrate_legacy_values, "历史文字缩放与抗锯齿设置值兼容迁移") {
        SchemaRig rig;
        QVERIFY(rig.host != nullptr);

        if (const auto *textScale = SettingsSchema::find(QStringLiteral("text-scale"))) {
            for (const QString &legacy : {QStringLiteral("125"), QStringLiteral("150"),
                                          QStringLiteral("175"), QStringLiteral("200")}) {
                QCOMPARE(SettingsSchema::normalize(*textScale, rig.context, legacy), QStringLiteral("130"));
            }
            QCOMPARE(SettingsSchema::normalize(*textScale, rig.context, QStringLiteral("999")),
                     SettingsSchema::normalize(*textScale, rig.context, QString()));
        }

        if (const auto *aaMode = SettingsSchema::find(QStringLiteral("aa-mode"))) {
            const auto fsrCanonical = SettingsSchema::normalize(*aaMode, rig.context, QStringLiteral("fsr"));
            QCOMPARE(SettingsSchema::normalize(*aaMode, rig.context, QStringLiteral("fsr1")), fsrCanonical);
            QCOMPARE(SettingsSchema::normalize(*aaMode, rig.context, QStringLiteral("fsr3")), fsrCanonical);
        }

        if (const auto *backend = SettingsSchema::find(QStringLiteral("graphics-backend"))) {
            QCOMPARE(SettingsSchema::normalize(*backend, rig.context, QStringLiteral("d3d11")),
                     SettingsSchema::normalize(*backend, rig.context, QString()));
        }
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(SettingsSchemaTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    SettingsSchemaTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "SettingsSchemaChecks.moc"
