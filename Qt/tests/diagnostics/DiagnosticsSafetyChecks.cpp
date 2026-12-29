#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "DiagnosticsDirectory.h"
#include "SentryTelemetry.h"

#include <QCoreApplication>
#include <QTemporaryDir>

class DiagnosticsSafetyTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(telemetry_consent_and_degradation, "遥测授权偏好校验、隔离持久化与未激活静默降级") {
        QTemporaryDir storage;
        QVERIFY(storage.isValid());
        QVERIFY(AppStorage::initializePortable(storage.path()).isEmpty());
        QVERIFY(!diagnosticsDirectory().isEmpty());

        // PR 构建不注入 DSN。在独立测试进程中覆盖两种配置，避免依赖本机或发布密钥。
        QVERIFY(qputenv("SENTRY_DSN", " "));
        QVERIFY(!RhineSentry::configured());
        QVERIFY(RhineSentry::newConsent().isEmpty());
        QVERIFY(qputenv("SENTRY_DSN", "https://test@telemetry.invalid/1"));
        QVERIFY(RhineSentry::configured());

        // 授权偏好判定：空值与 off 为关闭，新生成的同意标识为开启。
        QVERIFY(!RhineSentry::preferenceEnabled(QString()));
        QVERIFY(!RhineSentry::preferenceEnabled(QString::fromLatin1(RhineSentry::DisabledPreference)));
        const auto consent = RhineSentry::newConsent();
        QVERIFY(!consent.isEmpty());
        QVERIFY(RhineSentry::preferenceEnabled(consent));

        // 偏好写入与读取在隔离存储中生效，关闭后不激活遥测。
        QVERIFY(RhineSentry::savePreference(QLatin1String(RhineSentry::DisabledPreference)));
        QCOMPARE(RhineSentry::preference(), QLatin1String(RhineSentry::DisabledPreference));
        QVERIFY(!RhineSentry::enabled());
        QVERIFY(!RhineSentry::active());

        // 未激活状态下各类埋点与上下文上报应静默降级、不崩溃。
        RhineSentry::foreground();
        RhineSentry::playbackActive();
        RhineSentry::playbackAction(RhineSentry::PlaybackAction::Play);
        RhineSentry::page(QStringLiteral("detail"), QString(), true, false, false);
        RhineSentry::action(QStringLiteral("probe"));
        RhineSentry::renderEvent(QStringLiteral("noop"));
        RhineSentry::audioBackend(RhineSentry::AudioBackend::Apple);
        RhineSentry::pluginInstallEvent(QStringLiteral("noop"));
        void *trace = RhineSentry::beginPlaybackPreparation();
        RhineSentry::finishPlaybackPreparation(trace, false);
        RhineSentry::stop();
        QVERIFY(!RhineSentry::active());
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(DiagnosticsSafetyTests::staticMetaObject);
    }
    QCoreApplication app(argc, argv);
    DiagnosticsSafetyTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "DiagnosticsSafetyChecks.moc"
