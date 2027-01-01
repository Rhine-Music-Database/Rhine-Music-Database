#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "MusicPlayer.h"
#include "ProviderRegistry.h"
#include "storage/AudioCacheStore.h"

#include <QDataStream>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QUrl>

namespace {
const QString provider = QStringLiteral("preview-test");
const QJsonObject song{
    {"provider", provider}, {"kind", "song"}, {"id", "1"}, {"title", "Test"}, {"duration", 180000}};
const QJsonObject denied{{"code", 403}, {"message", "VIP required"}, {"failureLayer", "plugin"}};
const QJsonObject expired{{"code", 401}, {"message", "Login expired"}, {"authExpired", true}};

void registerSource(bool preview) {
    const QJsonObject manifest{
        {"id", provider},
        {"display", QJsonObject{{"name", "Preview fixture"}}},
        {"capabilities", QJsonObject{{"preview", preview}}},
        {"quality",
         QJsonObject{{"options", QJsonArray{QJsonObject{{"id", "high"}}, QJsonObject{{"id", "standard"}}}}}}};
    ProviderRegistry::instance().load({}, {QJsonObject{{"manifest", manifest}}});
}

QJsonObject source(const QString &url) {
    return {{"code", 200}, {"value", QJsonObject{{"url", url}, {"tier", "standard"}}}};
}

bool writeWave(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    constexpr int bytes = 8000 * 2 * 2;
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + bytes);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2)
           << quint16(16);
    stream.writeRawData("data", 4);
    stream << quint32(bytes);
    return file.write(QByteArray(bytes, '\0')) == bytes;
}
}

class PlaybackPreviewTests : public QObject {
    Q_OBJECT
  private:
    QTemporaryDir storage;
    std::unique_ptr<Host> host;
    std::unique_ptr<MusicApi> api;
    std::unique_ptr<MusicPlayer> player;
    QJsonObject playback, preview;
    QStringList calls;
    QString url;
    bool stopDuringPreview = false;

    Q_SLOT void init() {
        QVERIFY(storage.isValid());
        QVERIFY(AppStorage::initializePortable(storage.path()).isEmpty());
        const auto path = storage.filePath("preview.wav");
        QVERIFY(writeWave(path));
        url = QUrl::fromLocalFile(path).toString();
        host = std::make_unique<Host>(QString(), true);
        registerSource(true);
        QVERIFY(ProviderRegistry::instance().capability(provider, "preview", false));
        host->setProvider(provider);
        host->mediaControl("volume", 0);
        api = std::make_unique<MusicApi>(host.get());
        api->provider = provider;
        player = std::make_unique<MusicPlayer>(host.get(), api.get());
        player->quality = "high";
        playback = denied;
        preview = source(url);
        calls.clear();
        stopDuringPreview = false;
        host->fixture = [this](const QString &route, const QJsonObject &params) -> QJsonObject {
            const auto operation = route.section('/', -1);
            if (operation != "playback" && operation != "preview") {
                return {{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{}}}}};
            }
            const auto args = params["args"].toArray();
            calls.append(operation + ":" + args.at(1).toString());
            if (operation == "preview" && stopDuringPreview) {
                player->stop();
            }
            return {{"body", operation == "preview" ? preview : playback}};
        };
    }

    Q_SLOT void cleanup() {
        player.reset();
        api.reset();
        host.reset();
    }

    RHINE_TEST(prefer_full_source, "完整音源可用时不请求试听") {
        playback = source(url);
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, QStringList{"playback:high"});
        QVERIFY(!player->failed && !player->trial);
    }

    RHINE_TEST(prefer_cached_song, "完整取址失败后优先播放其他音质的本地缓存") {
        const auto cache = host->audioCacheStore();
        QVERIFY(cache && cache->isEnabled());
        AudioCacheMeta meta;
        meta.provider = provider;
        meta.trackId = song["id"].toString();
        meta.quality = "standard";
        const auto path = cache->allocateStagingPath("preview-test");
        QVERIFY(writeWave(path));
        QVERIFY(cache->commitStaging(path, "wav", meta).has_value());
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, QStringList{"playback:high"});
        QVERIFY(!player->failed && player->cachedPlayback && !player->trial);
    }

    RHINE_TEST(fallback_on_missing_url, "空地址回退为试听且不改变完整播放意图") {
        playback = source({});
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high"}));
        QVERIFY(!player->failed && player->trial && !player->cachedPlayback);
        QVERIFY(!player->previewRequested);
        QCOMPARE(player->status, QStringLiteral("当前音源为试听片段"));
    }

    RHINE_TEST(retry_full_on_quality_change, "权限受限自动试听后切换音质重新请求完整音源") {
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QVERIFY(player->trial);
        playback = source(url);
        player->setQuality("standard");
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high", "playback:standard"}));
        QVERIFY(!player->trial && !player->failed);
    }

    RHINE_TEST(restore_full_intent, "自动试听不写入主动试听偏好，恢复会话重试完整歌曲") {
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QVERIFY(player->trial);
        const auto saved = player->sessionState();
        playback = source(url);
        player->restoreSessionState(saved);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high", "playback:high"}));
        QVERIFY(!saved["preview"].toBool() && !player->trial && !player->failed);
    }

    RHINE_TEST(keep_manual_intent, "用户主动试听只请求试听，保留试听意图") {
        player->play(song, std::nullopt, std::nullopt, true);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, QStringList{"preview:high"});
        QVERIFY(player->trial && player->sessionState()["preview"].toBool());
    }

    RHINE_TEST(restart_preview_paused, "完整歌曲进度超过片段时长时从零载入并保留暂停") {
        player->play(song, std::nullopt, std::nullopt, false,
                     QJsonObject{{"position", 90000}, {"requested", false}});
        QTRY_VERIFY(!player->loading);
        QVERIFY(player->trial && !player->failed);
        const auto media = host->mediaState();
        QVERIFY(!media.value("requested").toBool());
        QCOMPARE(media.value("position").toLongLong(), 0);
    }

    RHINE_TEST(retry_after_rejected_preview, "试听地址加载失败后手动重试完整播放") {
        preview = source("https://invalid.example/preview.mp3");
        player->play(song);
        QTRY_VERIFY(player->failed);
        playback = source(url);
        player->toggle();
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high", "playback:high"}));
        QVERIFY(!player->trial && !player->failed);
    }

    RHINE_TEST(report_expired_preview, "试听接口返回登录过期时优先展示鉴权错误") {
        preview = expired;
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high"}));
        QVERIFY(player->failed);
        QCOMPARE(player->status, expired["message"].toString());
    }

    RHINE_TEST(preserve_primary_failure, "试听无可用音源时保留完整播放失败原因") {
        preview = QJsonObject{{"code", 403}, {"message", "No preview"}};
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high"}));
        QVERIFY(player->failed && !player->trial);
        QCOMPARE(player->status, denied["message"].toString());
    }

    RHINE_TEST(preserve_missing_url, "完整与试听地址均为空时保留缺少音源提示") {
        playback = preview = source({});
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, (QStringList{"playback:high", "preview:high"}));
        QVERIFY(player->failed && !player->trial);
        QCOMPARE(player->status, QStringLiteral("此歌曲暂无可用音源，请检查登录和歌曲权限"));
    }

    RHINE_TEST(skip_unsupported_source, "不支持试听的音源不调用试听接口") {
        registerSource(false);
        player->play(song);
        QTRY_VERIFY(!player->loading);
        QVERIFY(player->failed);
        QCOMPARE(calls, QStringList{"playback:high"});
    }

    RHINE_TEST(ignore_late_preview, "等待试听时停止播放，迟到响应不恢复音源") {
        stopDuringPreview = true;
        player->play(song);
        QTRY_COMPARE(calls.size(), 2);
        QVERIFY(player->current.isEmpty() && !player->trial && !player->loading && !player->failed);
        QVERIFY(player->history.isEmpty());
    }

    RHINE_TEST(stop_after_retry_budget, "可重试网络故障耗尽六次重试后保留网络错误，不再请求试听") {
        host->offline = false;
        playback = QJsonObject{{"code", 503}, {"message", "Offline"}, {"retryable", true}};
        player->play(song);
        QTRY_VERIFY_WITH_TIMEOUT(!player->loading, 25000);
        QCOMPARE(calls.size(), 7);
        QCOMPARE(calls.count("playback:high"), 7);
        QVERIFY(player->failed && !player->trial);
        QCOMPARE(player->status, playback["message"].toString());
    }

    Q_SLOT void reject_unrelated_errors_data() {
        QTest::addColumn<QJsonObject>("failure");
        QTest::newRow("auth") << expired;
        QTest::newRow("timeout") << QJsonObject{{"code", 503}, {"message", "Timeout"}, {"retryable", true}};
        QTest::newRow("plugin") << QJsonObject{{"code", 503},
                                               {"message", "Connection reset"},
                                               {"failureLayer", "plugin"},
                                               {"failureReason", "unknown"}};
        QTest::newRow("rate-limit") << QJsonObject{
            {"code", 429}, {"message", "Slow down"}, {"retryAfterMs", 60000}};
        QTest::newRow("network") << QJsonObject{
            {"code", 403}, {"message", "Network failure"}, {"failureReason", "network.timeout"}};
        QTest::newRow("retryable-denied")
            << QJsonObject{{"code", 403}, {"message", "Temporary"}, {"retryable", true}};
        QTest::newRow("bridge") << QJsonObject{
            {"code", 403}, {"message", "Bridge failure"}, {"failureLayer", "bridge"}};
    }

    RHINE_TEST(reject_unrelated_errors, "登录失效、网络异常、限流与桥接失败不触发试听") {
        QFETCH(QJsonObject, failure);
        playback = failure;
        host->offline = false;
        player->play(song, std::nullopt, std::nullopt, false, std::nullopt, std::nullopt, true);
        QTRY_VERIFY(!player->loading);
        QCOMPARE(calls, QStringList{"playback:high"});
        QVERIFY(player->failed);
        QCOMPARE(player->status, failure["message"].toString());
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(PlaybackPreviewTests::staticMetaObject);
    }
    QGuiApplication app(argc, argv);
    PlaybackPreviewTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "PlaybackPreviewChecks.moc"
