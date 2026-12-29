#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "DesktopLyricsAppearance.h"
#include "DesktopLyricsSettings.h"
#include "Host.h"

#include <QCoreApplication>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace {

// 创建带隔离便携存储的 Host，确保桌面歌词偏好可读写且不污染用户目录。
struct LyricsSettingsRig {
    QTemporaryDir storage;
    std::unique_ptr<Host> host;

    LyricsSettingsRig() {
        if (storage.isValid() && AppStorage::initializePortable(storage.path()).isEmpty()) {
            host = std::make_unique<Host>(QString(), true);
            host->offline = false;
        }
    }
};

} // namespace

class DesktopLyricsSettingsTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(toggle_and_lock_signals, "桌面歌词开关、锁定与重复设置防冗余信号") {
        LyricsSettingsRig rig;
        QVERIFY(rig.host != nullptr);

        DesktopLyricsSettings settings(rig.host.get());
        QVERIFY(!settings.enabled());
        QVERIFY(settings.locked());

        QSignalSpy enabledSpy(&settings, &DesktopLyricsSettings::enabledChanged);
        QSignalSpy lockedSpy(&settings, &DesktopLyricsSettings::lockedChanged);

        // 重复设置相同值不应触发信号。
        settings.setEnabled(false);
        settings.setLocked(true);
        QCOMPARE(enabledSpy.count(), 0);
        QCOMPARE(lockedSpy.count(), 0);

        // 切换开关与锁定状态应各发射一次信号并持久化到 Host。
        settings.setEnabled(true);
        settings.setEnabled(true);
        QCOMPARE(enabledSpy.count(), 1);
        QCOMPARE(enabledSpy.at(0).at(0).toBool(), true);
        QCOMPARE(rig.host->preference(QLatin1String(DesktopLyrics::EnabledKey)), QStringLiteral("on"));

        settings.setLocked(false);
        settings.setLocked(false);
        QCOMPARE(lockedSpy.count(), 1);
        QCOMPARE(lockedSpy.at(0).at(0).toBool(), false);
        QCOMPARE(rig.host->preference(QLatin1String(DesktopLyrics::LockedKey)), QStringLiteral("off"));

        // 重建控制器后应完整恢复开关与锁定状态。
        DesktopLyricsSettings restored(rig.host.get());
        QVERIFY(restored.enabled());
        QVERIFY(!restored.locked());
    }

    RHINE_TEST(persist_and_restore_position, "多显示器负坐标持久化、重建恢复与非法位置降级") {
        LyricsSettingsRig rig;
        QVERIFY(rig.host != nullptr);

        DesktopLyricsSettings settings(rig.host.get());
        QSignalSpy positionSpy(&settings, &DesktopLyricsSettings::positionChanged);
        QVERIFY(!settings.position().has_value());

        // 左侧扩展屏常见负坐标。
        const QPoint negativeAnchor(-960, -120);
        settings.setPosition(negativeAnchor);
        settings.setPosition(negativeAnchor);
        QCOMPARE(positionSpy.count(), 1);
        QVERIFY(settings.position().has_value());
        QCOMPARE(*settings.position(), negativeAnchor);
        QCOMPARE(rig.host->preference(QLatin1String(DesktopLyrics::PositionKey)), QStringLiteral("-960,-120"));

        // 重建后恢复负坐标。
        {
            DesktopLyricsSettings restored(rig.host.get());
            QVERIFY(restored.position().has_value());
            QCOMPARE(*restored.position(), negativeAnchor);
        }

        // 重置位置后清空持久化值，再次重置不重复发信号。
        settings.resetPosition();
        settings.resetPosition();
        QCOMPARE(positionSpy.count(), 2);
        QVERIFY(!settings.position().has_value());
        QVERIFY(rig.host->preference(QLatin1String(DesktopLyrics::PositionKey)).isEmpty());

        // 写入非法位置字符串后，重建控制器应安全降级为空位置。
        for (const QString &broken : {QStringLiteral("bad"), QStringLiteral("100,"),
                                      QStringLiteral("100,200,300"), QStringLiteral("x,y")}) {
            rig.host->setPreference(QLatin1String(DesktopLyrics::PositionKey), broken);
            DesktopLyricsSettings fallback(rig.host.get());
            QVERIFY2(!fallback.position().has_value(), qPrintable(broken));
        }
    }

    RHINE_TEST(normalize_appearance_values, "非法外观偏好裁剪回退与重置默认值") {
        LyricsSettingsRig rig;
        QVERIFY(rig.host != nullptr);

        // 写入越界字号/透明度、非法颜色/字重、越界与 NaN 描边。
        rig.host->setPreference(QLatin1String(DesktopLyrics::LineSizeKey), QStringLiteral("999"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::TranslationSizeKey), QStringLiteral("-10"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::OpacityKey), QStringLiteral("5"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::LineColorKey), QStringLiteral("not-a-color"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::TranslationColorKey), QStringLiteral("#AABBCC"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::LineWeightKey), QStringLiteral("ultra-heavy"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::TranslationWeightKey), QStringLiteral("demibold"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::LineOutlineKey), QStringLiteral("9.9"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::TranslationOutlineKey), QStringLiteral("nan"));

        const auto appearance = DesktopLyrics::readAppearance(rig.host.get());
        QCOMPARE(appearance.lineSize, DesktopLyrics::MaximumLineSize);
        QCOMPARE(appearance.translationSize, DesktopLyrics::MinimumTranslationSize);
        QCOMPARE(appearance.opacity, DesktopLyrics::MinimumOpacity);
        QCOMPARE(appearance.lineColor, QString::fromLatin1(DesktopLyrics::DefaultLineColor));
        QCOMPARE(appearance.translationColor, QStringLiteral("#aabbcc"));
        QCOMPARE(appearance.lineWeight, QString::fromLatin1(DesktopLyrics::DefaultLineWeight));
        QCOMPARE(appearance.translationWeight, QStringLiteral("demibold"));
        QCOMPARE(appearance.lineOutline, DesktopLyrics::MaximumOutline);
        QCOMPARE(appearance.translationOutline, 0.0);

        // 重置外观后所有字段应恢复默认值。
        DesktopLyrics::resetAppearance(rig.host.get());
        const auto defaults = DesktopLyrics::readAppearance(rig.host.get());
        QCOMPARE(defaults, DesktopLyrics::Appearance{});
    }

    RHINE_TEST(sync_external_preferences, "外部偏好变化同步与无关设置隔离") {
        LyricsSettingsRig rig;
        QVERIFY(rig.host != nullptr);

        DesktopLyricsSettings settings(rig.host.get());
        QSignalSpy enabledSpy(&settings, &DesktopLyricsSettings::enabledChanged);
        QSignalSpy lockedSpy(&settings, &DesktopLyricsSettings::lockedChanged);
        QSignalSpy positionSpy(&settings, &DesktopLyricsSettings::positionChanged);
        QSignalSpy appearanceSpy(&settings, &DesktopLyricsSettings::appearanceChanged);

        // 修改无关偏好不应触发任何桌面歌词刷新信号。
        rig.host->setPreference(QStringLiteral("theme"), QStringLiteral("dark"));
        rig.host->setPreference(QStringLiteral("msaa"), QStringLiteral("8"));
        QCOMPARE(enabledSpy.count(), 0);
        QCOMPARE(lockedSpy.count(), 0);
        QCOMPARE(positionSpy.count(), 0);
        QCOMPARE(appearanceSpy.count(), 0);

        // 外部直接修改偏好键时，控制器应同步状态并发射对应信号。
        rig.host->setPreference(QLatin1String(DesktopLyrics::EnabledKey), QStringLiteral("on"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::LockedKey), QStringLiteral("off"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::PositionKey), QStringLiteral("420,880"));
        rig.host->setPreference(QLatin1String(DesktopLyrics::OpacityKey), QStringLiteral("60"));

        QCOMPARE(enabledSpy.count(), 1);
        QCOMPARE(lockedSpy.count(), 1);
        QCOMPARE(positionSpy.count(), 1);
        QCOMPARE(appearanceSpy.count(), 1);
        QVERIFY(settings.enabled());
        QVERIFY(!settings.locked());
        QCOMPARE(settings.position(), std::optional<QPoint>(QPoint(420, 880)));
        QCOMPARE(settings.style().opacity, 0.6);

        // 写入导致相同标准化结果的越界外观偏好不应重复发射 appearanceChanged。
        rig.host->setPreference(QLatin1String(DesktopLyrics::OpacityKey), QStringLiteral("60"));
        QCOMPARE(appearanceSpy.count(), 1);
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(DesktopLyricsSettingsTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    DesktopLyricsSettingsTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "DesktopLyricsSettingsChecks.moc"
