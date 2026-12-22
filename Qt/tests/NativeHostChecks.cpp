#include "Host.h"
#include "AppStorage.h"
#include "AccountService.h"
#include "PluginControl.h"
#include "PluginInstaller.h"
#include "PluginMarketRelease.h"
#include "PluginMarketSource.h"
#include "PluginTestPackage.h"
#include "ProviderRegistry.h"
#include "PoolTaskGuard.h"
#include "render/CoverPrepBudget.h"
#include "render/SceneTaskRecovery.h"
#include "NativeScene.h"
#include "NativeHud.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QUrl>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QRunnable>
#include <QThread>
#include "Glyphs.h"
#include "SongDetailCard.h"
#include "ResponsiveHudLayout.h"
#include "RhiScene.h"
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <atomic>
#include <stdexcept>

#ifdef Q_OS_WIN
#include "WindowsWindowSize.h"
#endif

#if defined(Q_OS_WIN) && __has_include("DesktopMiniPlayer.h")
#include "DesktopMiniPlayer.h"
#include "Engine.h"
#include "LocalCollections.h"
#include "LocalMusicLibrary.h"
#include <QAbstractButton>
#include <QApplication>
#include <QDataStream>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>
#include <cmath>
#define RHINE_ISSUE269_DESKTOP_MINI_TEST 1
#endif

#ifdef Q_OS_IOS
bool runIOSBridgeChecks(const QString &root);
#endif
bool checkIssue148RecordGate();
bool checkIssue148SheetScale(Glyphs &glyphs);
bool checkIssue148ArchiveRows(Glyphs &glyphs);
bool checkIssue197SongNav(Glyphs &glyphs);
bool checkIssue197SongHits(Glyphs &glyphs);
bool checkIssue197GlassSong(Glyphs &glyphs);

namespace {
bool waitFor(const std::function<bool()> &ready, int timeoutMs = 2000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return ready();
}
QJsonObject marketAsset(const QString &name, const QByteArray &bytes) {
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    QUrl download;
    download.setPath(name);
    return {{"name", name},
            {"size", bytes.size()},
            {"digest", "sha256:" + QString::fromLatin1(digest)},
            {"download_url", download.toString(QUrl::FullyEncoded)}};
}

#ifdef Q_OS_WIN
/** 启动尺寸保险：舞台永不超出客户区；不可信的 Qt 几何一律取保守一侧。 */
bool checkStartupWindowSizing() {
    using namespace WindowsWindowSize;
    bool ok = true;
    const auto expect = [&ok](const char *name, const QSize &actual, const QSize &expected) {
        if (actual != expected) {
            qCritical().noquote() << "FAIL: startup sizing" << name << "expected" << expected << "actual"
                                  << actual;
            ok = false;
        } else {
            qInfo().noquote() << "PASS: startup sizing" << name << expected;
        }
    };
    const auto clamp = [&expect](const char *name, QSize stage, QSize client, QSize expected) {
        expect(name, clampStageToClient(stage, client), expected);
    };
    const auto resolve = [&expect](const char *name, QSize qt, QSize client, qreal dpr, QSize expected) {
        expect(name, resolvedWindowSize(qt, client, dpr), expected);
    };
    clamp("clamp: width overflow", {1920, 1080}, {1600, 900}, {1600, 900});
    clamp("clamp: height overflow", {1600, 1300}, {1600, 900}, {1600, 900});
    clamp("clamp: both overflow", {2000, 1200}, {1600, 900}, {1600, 900});
    clamp("clamp: already fits", {1600, 900}, {1600, 900}, {1600, 900});
    clamp("clamp: client width zero", {1920, 1080}, {0, 900}, {1920, 1080});
    clamp("clamp: client height negative", {1920, 1080}, {1600, -5}, {1920, 1080});
    clamp("clamp: stage zero", {0, 0}, {1600, 900}, {0, 0});
    clamp("clamp: stage negative", {-1, 1080}, {1600, 900}, {-1, 1080});
    clamp("clamp: 3d stage 2880x1620", {2880, 1620}, {1920, 1080}, {1920, 1080});

    // native == qt * dpr 时 client 只是物理像素漏入，必须保留 Qt 逻辑尺寸。
    resolve("resolve: stale dpr=1.0", {860, 507}, {1290, 760}, 1.0, {860, 507});
    resolve("resolve: consistent dpr=1.5", {860, 507}, {1290, 760}, 1.5, {860, 507});
    resolve("resolve: client lags 3px", {1293, 763}, {1290, 760}, 1.0, {1290, 760});
    resolve("resolve: client empty", {860, 507}, {}, 1.0, {860, 507});
    resolve("resolve: one axis consistent", {1293, 763}, {1293, 760}, 1.0, {1293, 760});
    return ok;
}
#endif

bool checkMarketReleaseCompatibility() {
    using namespace PluginMarketRelease;
    const PluginMarketSource source{QUrl(PluginMarketSource::defaultUrl())};
    const QJsonArray assets{marketAsset("fixture-1.0.0.rhineplugin", "fixture")};
    const QJsonObject latest{{"tag_name", "v2.0.0"}, {"assets", assets},
                             {"body", "Minimum client version: v2.0.0\r\n\r\nSDK commit: fixture"}};
    const QJsonObject proxyLatest{{"tag", "v2.0.0"}, {"files", assets}, {"body", latest["body"]}};
    const auto historical = [&assets](const QString &tag, const QString &body) {
        return QJsonObject{{"tag_name", tag}, {"body", body}, {"assets", assets}};
    };
    auto withoutPackage = historical("v1.15.0", "Minimum client version: v1.3.25");
    withoutPackage["assets"] = QJsonArray{QJsonObject{{"name", "index.json"}}};
    auto draft = historical("v1.12.0", "Minimum client version: v1.3.25");
    draft["draft"] = true;
    auto prerelease = historical("v1.11.0", "Minimum client version: v1.3.25");
    prerelease["prerelease"] = true;
    const QJsonArray history{
        historical("v1.9.0", "Minimum client version: v1.3.25"),
        historical("v1.13.0", "Unrecognized release note"),
        historical("v1.14.0", "Minimum client version: v1.4.1"),
        historical("v1.10.0", "Client version: v1.4.0"),
        historical("v3.0.0", "Minimum client version: v1.4.0"),
        prerelease,
        draft,
        withoutPackage,
    };
    const auto v140 = version("1.4.0");
    const auto latestRelease = version(latestTag(latest));
    const QJsonObject firstRelease{{"tag", "v1.0.0"}, {"body", "SDK commit: fixture"}};
    const bool ok = latestTag(latest) == "v2.0.0" && latestTag(proxyLatest) == "v2.0.0" &&
                    latestAssets(latest).toArray() == assets && latestAssets(proxyLatest).toArray() == assets &&
                    canUseLatest(latest, version("2.0.1"), true) &&
                    canUseLatest(latest, version("2.0.0"), true) &&
                    !canUseLatest(latest, v140, true) &&
                    canUseLatest(latest, version("1.4.0-dev"), true) &&
                    canUseLatest(latest, version({}), true) &&
                    source.newestCompatible(history, v140, latestRelease)["tag_name"] == "v1.10.0" &&
                    source.newestCompatible(history, version("1.3.24"), latestRelease).isEmpty() &&
                    canUseLatest(firstRelease, version("1.3.25"), true) &&
                    !canUseLatest(firstRelease, version("1.3.24"), true) &&
                    !canUseLatest(firstRelease, version("1.3.25"), false);
    if (!ok) {
        qCritical() << "Marketplace release compatibility selection failed";
    }
    return ok;
}

bool checkLocalPluginPackage(Host &host) {
    QTemporaryDir temporary;
    if (!temporary.isValid()) {
        return false;
    }
    const auto id = QStringLiteral("native-zip-fixture");
    const auto directory = AppStorage::dataDirectory() + "/plugins/" + id;
    const auto packagePath = temporary.filePath(id + "-1.0.0.rhineplugin");
    const QByteArray javascript = "module.exports = { create() { return { dispatchNative() {} }; } };\n";
    QJsonObject manifest{{"schemaVersion", 2},
                         {"apiVersion", "2.0"},
                         {"id", id},
                         {"publisher", "Rhine Lab"},
                         {"version", "1.0.0"},
                         {"requiresHost", ">=9999.0.0"},
                         {"requiresClient", "=9999.0.0"},
                         {"display", QJsonObject{{"name", "Offline ZIP"}, {"label", "ZIP"}, {"detail", ""}}},
                         {"capabilities", QJsonObject{{"search", true}}}};
    const auto write = [&] {
        return PluginTestPackage::write(packagePath, PluginTestPackage::encode(manifest, javascript));
    };
    QString failure;
    QJsonObject preview;
    QObject notifier;
    QObject::connect(&host, &Host::pluginInstallConfirmation, &notifier,
                     [&](QJsonObject prepared) { preview = std::move(prepared); });
    QObject::connect(&host, &Host::pluginInstallFinished, &notifier,
                     [&](const QString &error) { failure = error; });
    const auto folder = temporary.filePath("folder");
    const auto folderWithPackageSuffix = temporary.filePath("folder.rhineplugin");
    if (!QDir().mkpath(folder) || !QDir().mkpath(folderWithPackageSuffix) ||
        host.importPluginPackage(QUrl::fromLocalFile(folder)).isEmpty() ||
        host.importPluginPackage(QUrl::fromLocalFile(folderWithPackageSuffix)).isEmpty() ||
        host.pluginInstallPending()) {
        qCritical() << "Local plugin import did not reject directories";
        return false;
    }

    const auto url = QUrl::fromLocalFile(packagePath);
    if (!write() || !host.importPluginPackage(url).isEmpty() ||
        !waitFor([&] { return !failure.isEmpty(); }) || !failure.contains("9999.0.0") ||
        QFileInfo::exists(directory)) {
        qCritical() << "Incompatible ZIP was not rejected before confirmation" << failure;
        return false;
    }
    const auto client = PluginControl::clientVersion();
    manifest.remove("requiresHost");
    manifest["requiresClient"] = client.isEmpty() ? QStringLiteral("=9999.0.0") : "=" + client;
    failure.clear();
    if (!write() || !host.importPluginPackage(url).isEmpty() ||
        !waitFor([&] { return !preview.isEmpty(); }) || preview["format"] != "zip" ||
        preview["official"] != false || QFileInfo::exists(directory)) {
        qCritical() << "Offline ZIP did not reach confirmation" << failure;
        return false;
    }
    host.cancelPluginInstall();
    if (host.pluginInstallPending() || QFileInfo::exists(directory)) {
        return false;
    }
    preview = {};
    if (!host.importPluginPackage(url).isEmpty() || !waitFor([&] { return !preview.isEmpty(); })) {
        return false;
    }
    host.confirmPluginInstall();
    bool ok = waitFor([&] { return !host.pluginInstallPending(); }) && failure.isEmpty() &&
              host.pluginEnabled(id) && host.pluginDetail(id)["official"] == false &&
              QFileInfo::exists(directory + "/plugin.cjs");
    const auto localManifest = directory + "/manifest.json";
    const auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const auto localBytes = read(localManifest);
    const auto archive = read(packagePath);
    const auto listing = marketAsset(QFileInfo(packagePath).fileName(), archive);
    const auto indexPath = temporary.filePath("files.json");
    ok &= PluginTestPackage::write(
        indexPath, QJsonDocument(QJsonObject{{"body", "Minimum client version: v0.0.0"}, {"files", QJsonArray{listing}}}).toJson());
    ok &= host.uninstallPlugin(id).isEmpty();
    preview = {};
    qputenv("RHINE_PLUGIN_MARKETPLACE_URL", QUrl::fromLocalFile(indexPath).toString().toUtf8());
    host.refreshPluginMarketplace();
    const auto marketError = host.installMarketplacePlugin(id);
    qunsetenv("RHINE_PLUGIN_MARKETPLACE_URL");
    ok &= marketError.isEmpty() && waitFor([&] { return !preview.isEmpty(); });
    ok &= preview["format"] == "zip" && preview["origin"] == "插件市场";
    host.confirmPluginInstall();
    ok &= waitFor([&] { return !host.pluginInstallPending(); }) && failure.isEmpty() &&
          host.pluginEnabled(id) && localBytes == read(localManifest) && javascript == read(directory + "/plugin.cjs");
    // 模拟原版本已经改名，进程在候选提交前退出。
    QDir pluginRoot(AppStorage::dataDirectory() + "/plugins");
    const auto backup = ".backup-" + id;
    QFile journal(pluginRoot.filePath(".install-transaction.json"));
    const QJsonObject interrupted{{"id", id}, {"hadPlugin", true}, {"hadBackup", false}};
    ok &= pluginRoot.rename(id, backup) && journal.open(QIODevice::WriteOnly) &&
          journal.write(QJsonDocument(interrupted).toJson()) > 0;
    journal.close();
    ok &= PluginInstaller::recover(pluginRoot.path()).isEmpty() &&
          !journal.exists() && javascript == read(directory + "/plugin.cjs");
    QFile installed(localManifest);
    manifest = QJsonDocument::fromJson(localBytes).object();
    manifest["requiresHost"] = ">=9999.0.0";
    ok &= installed.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
          installed.write(QJsonDocument(manifest).toJson()) > 0;
    installed.close();
    host.reloadPlugins();
    ok &= !host.pluginEnabled(id) && QFileInfo::exists(localManifest) &&
          host.pluginDetail(id)["compatibilityProblem"].toString().contains("9999.0.0");
    ok &= host.uninstallPlugin(id).isEmpty();
    if (!ok) {
        qCritical() << "Offline ZIP install or revalidation failed" << failure;
    }
    return ok;
}

/** 相机目标失效/阈值/缩小动画与详情收敛判据：防止旋转后相机因 m_changed 提前休眠而停在半途。 */
bool checkIssue154CameraSettlement(const QString &root) {
    bool ok = true;
    NativeScene fresh(root);
    if (!fresh.ready()) {
        qCritical() << "Issue 154 scene assets unavailable" << root;
        return false;
    }
    if (fresh.cameraSettled()) {
        qCritical() << "Issue 154 cameraSettled accepted a scene without a camera target";
        ok = false;
    }

    NativeScene scene(root);
    if (!scene.ready()) {
        qCritical() << "Issue 154 scene assets unavailable" << root;
        return false;
    }
    scene.resize(1920, 1080);
    if (!scene.review("detail")) {
        qCritical() << "Issue 154 detail review failed to initialize";
        return false;
    }
    scene.setMode("detail");
    double time = 2.101;
    QJsonObject settled;
    bool settledState = false;
    int steps = 0;
    while (steps < 600 && !settledState) {
        time += 1.0 / 60.0;
        settled = scene.sample(time);
        settledState = scene.cameraSettled() && scene.detailSettled() && !scene.changed();
        ++steps;
    }
    if (!settledState) {
        qCritical() << "Issue 154 detail scene never settled"
                    << "cameraSettled" << scene.cameraSettled() << "detailSettled"
                    << scene.detailSettled() << "changed" << scene.changed() << "steps" << steps
                    << "time" << time;
        return false;
    }
    const auto settledStats = settled["stats"].toObject();
    if (settled["mode"].toString() != "detail" || settled["detail"].toDouble() < 0.99 ||
        settledStats["cameraPosition"].toArray().size() != 3 ||
        settled["eye"].toArray().size() != 3) {
        qCritical() << "Issue 154 settled detail frame is incomplete" << settled["mode"]
                    << settled["detail"] << settledStats;
        ok = false;
    }
    const auto repeat = scene.sample(time);
    const auto repeatStats = repeat["stats"].toObject();
    if (scene.changed() || repeat["eye"] != settled["eye"] ||
        repeatStats["cameraPosition"] != settledStats["cameraPosition"] ||
        repeatStats["fieldOfView"] != settledStats["fieldOfView"]) {
        qCritical() << "Issue 154 settled frame did not remain stable" << scene.changed()
                    << repeat["eye"] << repeatStats["cameraPosition"]
                    << repeatStats["fieldOfView"];
        ok = false;
    }

    // resize 清掉目标后，下一次 sample 设置的新目标相对当前相机有 5px/15px 构图差：
    // 位置差 0.0054 < 0.01 判稳定，0.0163 > 0.01 仍未收敛，且 sample 必须继续报 changed。
    scene.resize(1920, 1080);
    if (scene.cameraSettled() || scene.detailSettled()) {
        qCritical() << "Issue 154 resize kept a stale camera target valid"
                    << scene.cameraSettled() << scene.detailSettled();
        ok = false;
    }
    scene.sample(time);
    if (!scene.cameraSettled() || !scene.detailSettled() || scene.changed()) {
        qCritical() << "Issue 154 resize without a geometry change failed to recover"
                    << scene.cameraSettled() << scene.detailSettled() << scene.changed();
        ok = false;
    }
    scene.resize(1925, 1080);
    scene.sample(time);
    if (!scene.cameraSettled() || !scene.detailSettled() || scene.changed()) {
        qCritical() << "Issue 154 5px resize exceeded the camera position tolerance"
                    << scene.cameraSettled() << scene.detailSettled() << scene.changed();
        ok = false;
    }
    scene.resize(1935, 1080);
    scene.sample(time);
    if (scene.cameraSettled() || scene.detailSettled() || !scene.changed()) {
        qCritical() << "Issue 154 15px resize was accepted as settled"
                    << scene.cameraSettled() << scene.detailSettled() << scene.changed();
        ok = false;
    }
    time += 1.0 / 60.0;
    scene.sample(time);
    if (scene.cameraSettled() || scene.detailSettled() || !scene.changed()) {
        qCritical() << "Issue 154 camera interrupted early while still outside tolerance"
                    << scene.cameraSettled() << scene.detailSettled() << scene.changed();
        ok = false;
    }
    settledState = false;
    for (steps = 0; steps < 600 && !settledState; ++steps) {
        time += 1.0 / 60.0;
        settled = scene.sample(time);
        settledState = scene.cameraSettled() && scene.detailSettled() && !scene.changed();
    }
    if (!settledState) {
        qCritical() << "Issue 154 camera never returned to a sleepable state"
                    << scene.cameraSettled() << scene.detailSettled() << scene.changed();
        ok = false;
    }
    scene.resize(1955, 1080);
    scene.sample(time);
    if (scene.cameraSettled()) {
        qCritical() << "Issue 154 reduced-motion target was unexpectedly settled";
        ok = false;
    }
    scene.reduced(true);
    if (!scene.cameraSettled()) {
        qCritical() << "Issue 154 reduced-motion scene was not treated as camera-settled";
        ok = false;
    }
    scene.reduced(false);
    scene.review("detail");
    if (scene.detailSettled()) {
        qCritical() << "Issue 154 review() left detailSettled true";
        ok = false;
    }
    qInfo() << "Issue 154 camera settlement checks:" << (ok ? "passed" : "FAILED");
    return ok;
}

class GuardedPoolRunnable final : public QRunnable {
public:
    GuardedPoolRunnable(std::atomic<int> &executed, std::atomic<int> &caught)
        : m_executed(executed), m_caught(caught) {}
    void run() override {
        const bool ok = Rhine::runPoolTask("test-pool-runnable-failure",
                                           [] { throw std::runtime_error("pool runnable fixture"); });
        if (!ok) {
            ++m_caught;
        }
        ++m_executed;
    }

private:
    std::atomic<int> &m_executed;
    std::atomic<int> &m_caught;
};

class CountingPoolRunnable final : public QRunnable {
public:
    explicit CountingPoolRunnable(std::atomic<int> &executed) : m_executed(executed) {}
    void run() override { ++m_executed; }

private:
    std::atomic<int> &m_executed;
};

bool checkSceneTaskRecovery() {
    using namespace RhineRendering;
    RhineRender::CoverPrepBudget budget(CoverMailbox::Capacity);
    CoverMailbox mailbox;
    QObject receiver;
    mailbox.completionReceiver = &receiver;
    std::atomic<int> notifications{0};
    QThreadPool pool;
    for (int i = 1; i <= CoverMailbox::Capacity; ++i) {
        if (!budget.acquire(i).acquired) {
            return false;
        }
        pool.start([&, i] {
            CoverPrepareResult result;
            result.serial = i;
            result.revision = 100 + i;
            mailbox.complete(std::move(result), [](CoverPrepareResult &output) {
                output.baseSize = 1;
                output.bytes = 4;
                output.levelBytes.append(4);
                output.pixels.resize(4);
                if (output.serial == 1) {
                    throw std::bad_alloc();
                }
            }, [&](QObject *) {
                if (++notifications == 1) {
                    throw std::bad_alloc();
                }
            });
        });
    }
    pool.waitForDone();
    CoverMailbox::Batch batch;
    const int count = mailbox.take(batch);
    bool ok = count == CoverMailbox::Capacity && notifications == count + 1;
    for (int i = 0; i < count; ++i) {
        const auto &result = batch[i];
        ok &= budget.release(result.serial);
        ok &= result.revision == 100 + qint64(result.serial);
        ok &= result.serial == 1 ? !result.valid() && result.pixels.isEmpty() : result.valid();
    }
    ok &= mailbox.take(batch) == 0 && budget.inflight() == 0;
    ok &= budget.acquire(99).acquired;
    CoverPrepareResult next;
    next.serial = 99;
    mailbox.complete(std::move(next), [](CoverPrepareResult &) {}, [](QObject *) { throw 42; });
    ok &= mailbox.take(batch) == 1 && budget.release(batch[0].serial);

    std::atomic<int> attempts{0};
    auto rasterize = [&]() -> QImage {
        if (++attempts == 1) {
            throw std::bad_alloc();
        }
        return QImage(1, 1, QImage::Format_RGBA8888);
    };
    ArchiveDigitsCache cache;
    const auto now = ArchiveDigitsCache::Clock::now();
    const auto later = now + std::chrono::seconds(2);
    bool pending = false;
    ok &= cache.get(rasterize, true, pending, now).isNull() && !pending;
    ok &= cache.get(rasterize, false, pending, now).isNull() && !pending && attempts == 1;
    ok &= !cache.get(rasterize, true, pending, later).isNull() && !pending;
    ok &= !cache.get(rasterize, false, pending, later).isNull() && !pending && attempts == 2;
    qInfo() << "Scene task recovery checks:" << (ok ? "passed" : "FAILED");
    return ok;
}

bool checkPoolTaskGuard() {
    bool ok = true;
    std::atomic<int> calls{0};
    const bool success = Rhine::runPoolTask("test-pool-success", [&] { ++calls; });
    if (!success || calls.load() != 1) {
        qCritical() << "runPoolTask success path" << success << calls.load();
        ok = false;
    }
    const bool runtimeCaught = Rhine::runPoolTask(
        "test-pool-runtime-error", [] { throw std::runtime_error("pool runtime error fixture"); });
    const bool afterRuntime = Rhine::runPoolTask("test-pool-after-runtime", [&] { ++calls; });
    if (runtimeCaught || !afterRuntime || calls.load() != 2) {
        qCritical() << "runPoolTask std::runtime_error" << runtimeCaught << afterRuntime << calls.load();
        ok = false;
    }
    const bool intCaught = Rhine::runPoolTask("test-pool-int-error", [] { throw 42; });
    const bool afterInt = Rhine::runPoolTask("test-pool-after-int", [&] { ++calls; });
    if (intCaught || !afterInt || calls.load() != 3) {
        qCritical() << "runPoolTask non-std exception" << intCaught << afterInt << calls.load();
        ok = false;
    }
    const bool rangeCaught = Rhine::runPoolTask(
        "test-pool-range-error", [] { throw std::out_of_range("pool range fixture"); });
    const bool afterRange = Rhine::runPoolTask("test-pool-after-range", [&] { ++calls; });
    if (rangeCaught || !afterRange || calls.load() != 4) {
        qCritical() << "runPoolTask std::out_of_range" << rangeCaught << afterRange << calls.load();
        ok = false;
    }

    std::atomic<int> valueCalls{0};
    const int value = Rhine::runPoolTaskValue(
        "test-pool-value-success", [&] { ++valueCalls; return 17; }, -1);
    if (value != 17 || valueCalls.load() != 1) {
        qCritical() << "runPoolTaskValue success path" << value << valueCalls.load();
        ok = false;
    }
    const QString runtimeFallback = QStringLiteral("pool-fallback-runtime");
    std::atomic<int> runtimeValueCalls{0};
    const QString runtimeValue = Rhine::runPoolTaskValue(
        "test-pool-value-runtime",
        [&]() -> QString {
            ++runtimeValueCalls;
            throw std::runtime_error("pool value runtime fixture");
        },
        runtimeFallback);
    if (runtimeValue != runtimeFallback || runtimeValueCalls.load() != 1 ||
        runtimeFallback != QStringLiteral("pool-fallback-runtime")) {
        qCritical() << "runPoolTaskValue std::runtime_error fallback" << runtimeValue
                    << runtimeValueCalls.load() << runtimeFallback;
        ok = false;
    }
    std::atomic<int> intValueCalls{0};
    const int intValue = Rhine::runPoolTaskValue(
        "test-pool-value-int",
        [&]() -> int {
            ++intValueCalls;
            throw 42;
        },
        -2);
    if (intValue != -2 || intValueCalls.load() != 1) {
        qCritical() << "runPoolTaskValue non-std fallback" << intValue << intValueCalls.load();
        ok = false;
    }
    std::atomic<int> rangeValueCalls{0};
    const int rangeValue = Rhine::runPoolTaskValue(
        "test-pool-value-range",
        [&]() -> int {
            ++rangeValueCalls;
            throw std::out_of_range("pool value range fixture");
        },
        -7);
    if (rangeValue != -7 || rangeValueCalls.load() != 1) {
        qCritical() << "runPoolTaskValue std::out_of_range fallback" << rangeValue
                    << rangeValueCalls.load();
        ok = false;
    }

    auto concurrentFailure = QtConcurrent::run([] {
        return Rhine::runPoolTask("test-pool-concurrent-failure",
                                  [] { throw std::runtime_error("pool concurrent fixture"); });
    });
    concurrentFailure.waitForFinished();
    const bool concurrentCaught = !concurrentFailure.result();
    auto concurrentFollowUp = QtConcurrent::run([] { return 23; });
    concurrentFollowUp.waitForFinished();
    if (!concurrentCaught || concurrentFollowUp.result() != 23) {
        qCritical() << "QtConcurrent guarded task" << concurrentCaught << concurrentFollowUp.result();
        ok = false;
    }

    QThreadPool pool;
    pool.setMaxThreadCount(1);
    std::atomic<int> runnableExecuted{0};
    std::atomic<int> runnableCaught{0};
    std::atomic<int> laterExecuted{0};
    pool.start(new GuardedPoolRunnable(runnableExecuted, runnableCaught));
    pool.start(new CountingPoolRunnable(laterExecuted));
    pool.waitForDone();
    if (runnableExecuted.load() != 1 || runnableCaught.load() != 1 || laterExecuted.load() != 1) {
        qCritical() << "QThreadPool guarded runnable" << runnableExecuted.load()
                    << runnableCaught.load() << laterExecuted.load();
        ok = false;
    }
    qInfo() << "Pool task guard checks:" << (ok ? "passed" : "FAILED");
    return ok;
}

}

#if defined(Q_OS_WIN) && __has_include("DesktopMiniPlayer.h")
namespace {
QByteArray issue269Chunk(const char *name, const QByteArray &payload) {
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData(name, 4);
    stream << quint32(payload.size());
    stream.writeRawData(payload.constData(), payload.size());
    if (payload.size() % 2) {
        stream << quint8(0);
    }
    return bytes;
}

QByteArray issue269Wave(const QByteArray &title, const QByteArray &artist) {
    QByteArray format;
    QDataStream stream(&format, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    QByteArray samples;
    QDataStream pcm(&samples, QIODevice::WriteOnly);
    pcm.setByteOrder(QDataStream::LittleEndian);
    for (int i = 0; i < 160000; ++i) {
        pcm << qint16(80 * std::sin(i * 440.0 * 2 * 3.141592653589793 / 8000));
    }
    const QByteArray name = title + '\0';
    const QByteArray performer = artist + '\0';
    const auto info = QByteArray("INFO") + issue269Chunk("INAM", name) +
                      issue269Chunk("IART", performer) +
                      issue269Chunk("IPRD", QByteArray("Native Verification\0", 19));
    return issue269Chunk("RIFF", QByteArray("WAVE") + issue269Chunk("fmt ", format) +
                                     issue269Chunk("LIST", info) + issue269Chunk("data", samples));
}

int issue269ChangedPixels(const QImage &before, const QImage &after, const QRect &region) {
    if (before.size() != after.size()) {
        return -1;
    }
    int changed = 0;
    const QRect bounded = region.intersected(QRect(QPoint(0, 0), before.size()));
    for (int y = bounded.top(); y <= bounded.bottom(); ++y) {
        for (int x = bounded.left(); x <= bounded.right(); ++x) {
            if (before.pixel(x, y) != after.pixel(x, y)) {
                ++changed;
            }
        }
    }
    return changed;
}

bool checkIssue269DesktopMini(const QString &root) {
    bool ok = true;
    const auto expect = [&ok](bool condition, const QString &message) {
        if (condition) {
            qInfo().noquote() << "PASS: issue269 desktop mini" << message;
        } else {
            qCritical().noquote() << "FAIL: issue269 desktop mini" << message;
            ok = false;
        }
        return condition;
    };
    QTemporaryDir temp;
    if (!expect(temp.isValid(), QStringLiteral("临时目录可用"))) {
        return false;
    }
    const QString audioPath = temp.filePath(QStringLiteral("fixtures/199.wav"));
    QDir().mkpath(QFileInfo(audioPath).absolutePath());
    {
        QFile file(audioPath);
        const QByteArray bytes = issue269Wave("Alpha", "Rhine Artist");
        if (!expect(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(),
                    QStringLiteral("测试 WAV 写入"))) {
            return false;
        }
    }
    const QString betaPath = temp.filePath(QStringLiteral("fixtures/200.wav"));
    {
        QFile file(betaPath);
        const QByteArray bytes = issue269Wave("Beta", "Second Artist");
        if (!expect(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(),
                    QStringLiteral("第二首测试 WAV 写入"))) {
            return false;
        }
    }

    Engine engine(root, true);
    if (!expect(engine.app != nullptr, QStringLiteral("离线 Engine 创建"))) {
        return false;
    }
    auto &music = engine.app->music;
    music.provider = QStringLiteral("local");
    music.providerVariant.clear();
    music.api.provider = QStringLiteral("local");
    music.status.clear();
    music.collections = std::make_unique<LocalCollections>(QStringLiteral("local"),
                                                          temp.filePath(QStringLiteral("collections.json")));
    music.local = std::make_unique<LocalMusicLibrary>(temp.filePath(QStringLiteral("index")), false);
    QObject::connect(music.local.get(), &LocalMusicLibrary::changed, &music, [&music] {
        if (music.isLocal()) {
            music.refreshLocal();
        }
    });
    music.importLocal(QStringList{audioPath, betaPath});
    const bool indexed = waitFor([&] { return !music.local->busy && music.local->songs().size() == 2; }, 10000);
    if (!expect(indexed, QStringLiteral("两首本地曲目索引完成"))) {
        return false;
    }
    const QJsonArray songs = music.local->songs();
    QJsonObject alpha;
    QJsonObject beta;
    for (const auto &entry : songs) {
        const QJsonObject song = entry.toObject();
        if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Alpha")) {
            alpha = song;
        } else if (song.value(QStringLiteral("title")).toString() == QStringLiteral("Beta")) {
            beta = song;
        }
    }
    if (!expect(!alpha.isEmpty() && !beta.isEmpty(), QStringLiteral("索引包含 Alpha/Beta 曲目"))) {
        return false;
    }
    music.refreshLocal();
    music.refreshArchive();

    const QString longTitle = QStringLiteral("Magic Theorem (Instrumental) - Extended Version");
    alpha[QStringLiteral("title")] = longTitle;
    alpha[QStringLiteral("artist")] = QStringLiteral("Rhine Artist");
    alpha[QStringLiteral("quality")] = QStringLiteral("Lossless");
    auto &player = music.player;
    player.queue.replace(QJsonArray{alpha, beta}, alpha);
    player.current = alpha;
    player.loading = false;
    player.failed = false;
    player.state = QJsonObject{{QStringLiteral("requested"), true}, {QStringLiteral("playing"), true},
                               {QStringLiteral("position"), 15000.0}, {QStringLiteral("duration"), 227900.0},
                               {QStringLiteral("seekable"), false}};
    engine.host.mediaControl(QStringLiteral("volume"), 0.0);
    const bool audioLoaded = engine.host.mediaLoad(QUrl::fromLocalFile(audioPath).toString(), false, 0, false);
    if (audioLoaded) {
        waitFor([&] { return engine.host.mediaState().value(QStringLiteral("requested")).toBool(); }, 1500);
    } else {
        qWarning() << "issue269: QMediaPlayer could not load the local fixture; audio transport assertions are unavailable";
    }
    player.state = QJsonObject{{QStringLiteral("requested"), true}, {QStringLiteral("playing"), true},
                               {QStringLiteral("position"), 15000.0}, {QStringLiteral("duration"), 227900.0},
                               {QStringLiteral("seekable"), true}};
    emit player.changed();

    QWindow mainWindow;
    mainWindow.resize(800, 600);
    DesktopMiniPlayer mini(&mainWindow, &engine);
    mini.setAttribute(Qt::WA_DontShowOnScreen, true);

    QAbstractButton *back = mini.findChild<QAbstractButton *>(QStringLiteral("miniBackButton"));
    QAbstractButton *previous = mini.findChild<QAbstractButton *>(QStringLiteral("miniPreviousButton"));
    QAbstractButton *play = mini.findChild<QAbstractButton *>(QStringLiteral("miniPlayButton"));
    QAbstractButton *next = mini.findChild<QAbstractButton *>(QStringLiteral("miniNextButton"));
    QAbstractButton *like = mini.findChild<QAbstractButton *>(QStringLiteral("miniLikeButton"));
    if (!expect(back && previous && play && next && like, QStringLiteral("五个原生按钮存在"))) {
        return false;
    }
    const QString expectedTitle = longTitle + QStringLiteral(" — Rhine Mini 播放器");
    expect(mini.windowTitle() == expectedTitle, QStringLiteral("完整标题进入窗口标题：") + mini.windowTitle());
    expect(mini.accessibleDescription().contains(QStringLiteral("Rhine Artist")) &&
               mini.accessibleDescription().contains(QStringLiteral("00:15 / 03:47")),
           QStringLiteral("无障碍描述含歌手与进度：") + mini.accessibleDescription());
    expect(play->accessibleName() == QStringLiteral("暂停") && play->isEnabled(),
           QStringLiteral("请求播放时主按钮为暂停且可用"));
    expect(previous->isEnabled() && next->isEnabled() && like->isEnabled(),
           QStringLiteral("有本地歌曲时切歌与喜欢可用"));
    expect(like->toolTip() == QStringLiteral("喜欢歌曲"), QStringLiteral("初始喜欢提示：") + like->toolTip());

    expect(mini.minimumSize() == QSize(432, 164) && mini.maximumSize() == QSize(432, 164),
           QStringLiteral("窗口为固定 432×164"));
    const QList<QAbstractButton *> buttons{back, previous, play, next, like};
    for (auto *button : buttons) {
        const QRect box = button->geometry();
        expect(!box.isEmpty() && mini.rect().contains(box, true),
               QStringLiteral("%1 命中框在窗口内 %2,%3 %4×%5")
                   .arg(button->objectName()).arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height()));
    }
    for (int i = 0; i < buttons.size(); ++i) {
        for (int j = i + 1; j < buttons.size(); ++j) {
            expect(!buttons[i]->geometry().intersects(buttons[j]->geometry()),
                   QStringLiteral("%1/%2 命中框不相交").arg(buttons[i]->objectName(), buttons[j]->objectName()));
        }
    }

    const QVariantMap beforePerf = engine.performance();
    const quint64 stepsBefore = engine.steps();
    const quint64 sceneBefore = engine.sceneUpdates();
    const quint64 hudBefore = engine.hudUpdates();
    const bool entered = mini.enterMini();
    expect(entered && mini.isActive() && mini.isVisible(), QStringLiteral("enterMini 显示激活"));
    QCoreApplication::processEvents();
    const QImage baseline = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(!baseline.isNull() && baseline.size() == mini.size(),
           QStringLiteral("离屏抓取最终 QPainter 输出 %1×%2").arg(baseline.width()).arg(baseline.height()));
    for (auto *button : buttons) {
        expect(mini.childAt(button->geometry().center()) == button,
               QStringLiteral("%1 中心命中实际按钮").arg(button->objectName()));
    }
    const QVariantMap enteredPerf = engine.performance();
    const quint64 enteredPolls = enteredPerf.value(QStringLiteral("mediaPolls")).toULongLong();
    const bool heartbeatAdvanced = waitFor([&] {
        const QVariantMap perf = engine.performance();
        return perf.value(QStringLiteral("mediaTimerActive")).toBool() &&
               perf.value(QStringLiteral("mediaPolls")).toULongLong() >= enteredPolls + 2;
    }, 2400);
    const QVariantMap activePerf = engine.performance();
    expect(heartbeatAdvanced,
           QStringLiteral("Mini 激活期间真实媒体心跳推进：mediaTimerActive=%1 mediaPolls=%2→%3")
               .arg(activePerf.value(QStringLiteral("mediaTimerActive")).toBool())
               .arg(enteredPolls)
               .arg(activePerf.value(QStringLiteral("mediaPolls")).toULongLong()));
    expect(!activePerf.value(QStringLiteral("timerActive")).toBool(),
           QStringLiteral("Mini 激活期间主场景 timerActive=false"));
    expect(engine.steps() == stepsBefore && engine.sceneUpdates() == sceneBefore && engine.hudUpdates() == hudBefore,
           QStringLiteral("Mini 激活期间主场景 steps/scene/hud 不推进 %1/%2/%3 -> %4/%5/%6")
               .arg(stepsBefore).arg(sceneBefore).arg(hudBefore).arg(engine.steps()).arg(engine.sceneUpdates()).arg(engine.hudUpdates()));
    expect(activePerf.value(QStringLiteral("renderFrames")).toULongLong() ==
               beforePerf.value(QStringLiteral("renderFrames")).toULongLong(),
           QStringLiteral("仅 Mini 自绘未伪增 GPU renderFrames"));

    if (audioLoaded) {
        const double liveStartPosition = player.state.value(QStringLiteral("position")).toDouble();
        QCoreApplication::processEvents();
        const QImage liveBeforeShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
        const bool liveAdvanced = waitFor([&] {
            return player.playIntent() && player.state.contains(QStringLiteral("position")) &&
                   player.state.value(QStringLiteral("position")).toDouble() >= liveStartPosition + 600.0;
        }, 4000);
        QCoreApplication::processEvents();
        const QImage liveAfterShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
        expect(liveAdvanced && engine.host.mediaState().value(QStringLiteral("requested")).toBool(),
               QStringLiteral("真实播放期间模型进度自行推进 %1→%2")
                   .arg(liveStartPosition, 0, 'f', 1)
                   .arg(player.state.value(QStringLiteral("position")).toDouble(), 0, 'f', 1));
        expect(liveAdvanced && issue269ChangedPixels(liveBeforeShot, liveAfterShot, QRect(146, 84, 272, 14)) > 0,
               QStringLiteral("真实播放期间时间文字随进度自更新重绘"));
        expect(liveAdvanced && issue269ChangedPixels(liveBeforeShot, liveAfterShot, QRect(146, 75, 272, 4)) > 0,
               QStringLiteral("真实播放期间进度条随进度自更新重绘"));
    }
    const QJsonObject playingState = player.state;

    player.current = alpha;
    emit player.changed();
    QCoreApplication::processEvents();
    const QImage initialShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    QJsonObject retitled = alpha;
    retitled[QStringLiteral("title")] = QStringLiteral("Short Title");
    player.current = retitled;
    emit player.changed();
    QCoreApplication::processEvents();
    const QImage titleShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(issue269ChangedPixels(initialShot, titleShot, QRect(146, 16, 208, 24)) > 0,
           QStringLiteral("标题像素随真实模型重绘"));
    player.current = alpha;
    emit player.changed();

    player.state[QStringLiteral("position")] = 90000.0;
    emit player.changed();
    QCoreApplication::processEvents();
    const QImage timeShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(issue269ChangedPixels(initialShot, timeShot, QRect(146, 84, 272, 14)) > 0,
           QStringLiteral("时间文字随 position 重绘"));
    expect(issue269ChangedPixels(initialShot, timeShot, QRect(146, 75, 272, 4)) > 0,
           QStringLiteral("进度条随 position 重绘"));
    player.state = playingState;
    emit player.changed();

    const QString alphaId = alpha.value(QStringLiteral("id")).toString();
    expect(!music.collections->isLiked(alphaId), QStringLiteral("隔离收藏初始未喜欢"));
    like->click();
    const bool likedSettled = waitFor([&] {
        return music.collections->isLiked(alphaId) &&
               mini.accessibleDescription().contains(QStringLiteral("已加入喜欢"));
    }, 1500);
    const QImage likedShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(music.collections->isLiked(alphaId), QStringLiteral("点击喜欢实际写入隔离 collections"));
    expect(like->toolTip() == QStringLiteral("取消喜欢") && like->accessibleDescription() == QStringLiteral("已喜欢"),
           QStringLiteral("喜欢按钮图标态/无障碍同步：") + like->toolTip() + QStringLiteral("/") + like->accessibleDescription());
    expect(likedSettled, QStringLiteral("喜欢后最终状态进入无障碍描述：") + mini.accessibleDescription());
    expect(issue269ChangedPixels(initialShot, likedShot, QRect(349, 102, 69, 44)) > 0,
           QStringLiteral("喜欢反馈在最终状态文字区域重绘"));
    like->click();
    const bool unlikedSettled = waitFor([&] {
        return !music.collections->isLiked(alphaId) &&
               mini.accessibleDescription().contains(QStringLiteral("已从喜欢的歌曲移除"));
    }, 1500);
    expect(unlikedSettled && !music.collections->isLiked(alphaId) && like->toolTip() == QStringLiteral("喜欢歌曲") &&
               like->accessibleDescription() == QStringLiteral("未喜欢"),
           QStringLiteral("再次点击取消喜欢并同步最终状态：") + like->accessibleDescription() +
               QStringLiteral(" / ") + mini.accessibleDescription());

    if (audioLoaded) {
        const bool initiallyRequested = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
        expect(initiallyRequested, QStringLiteral("静音测试音频已进入播放态"));
        play->click();
        const bool paused = waitFor([&] {
            const bool hostRequested = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
            const bool modelRequested = player.state.value(QStringLiteral("requested")).toBool();
            return !hostRequested && !modelRequested && !player.playIntent() &&
                   play->accessibleName() == QStringLiteral("播放");
        }, 3500);
        const bool hostAfterPause = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
        expect(paused,
               QStringLiteral("点击暂停完整轮询后停止媒体请求并切到播放图标：host=%1 model=%2 intent=%3 name=%4")
                   .arg(hostAfterPause).arg(player.state.value(QStringLiteral("requested")).toBool())
                   .arg(player.playIntent()).arg(play->accessibleName()));
        play->click();
        const bool resumed = waitFor([&] {
            const bool hostRequested = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
            const bool modelRequested = player.state.value(QStringLiteral("requested")).toBool();
            return hostRequested && modelRequested && player.playIntent() &&
                   play->accessibleName() == QStringLiteral("暂停");
        }, 3500);
        const bool hostAfterResume = engine.host.mediaState().value(QStringLiteral("requested")).toBool();
        expect(resumed,
               QStringLiteral("再次点击恢复完整轮询后恢复媒体请求并切回暂停图标：host=%1 model=%2 intent=%3 name=%4")
                   .arg(hostAfterResume).arg(player.state.value(QStringLiteral("requested")).toBool())
                   .arg(player.playIntent()).arg(play->accessibleName()));
    }
    const QString betaId = beta.value(QStringLiteral("id")).toString();
    QCoreApplication::processEvents();
    const QImage beforeNextShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    next->click();
    const bool movedNext = waitFor([&] { return player.current.value(QStringLiteral("id")).toString() == betaId; }, 3000);
    QCoreApplication::processEvents();
    const QImage betaShot = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(movedNext && mini.windowTitle().contains(QStringLiteral("Beta")),
           QStringLiteral("点击下一首切换真实播放模型：") + mini.windowTitle());
    expect(issue269ChangedPixels(beforeNextShot, betaShot, QRect(146, 16, 208, 24)) > 0,
           QStringLiteral("切歌后最终标题像素改变"));
    const bool betaReady = waitFor([&] {
        return player.current.value(QStringLiteral("id")).toString() == betaId && !player.loading && !player.failed;
    }, 3000);
    QCoreApplication::processEvents();
    const QImage betaBeforeStale = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    emit music.favoriteFeedback(QStringLiteral("已设为喜爱"));
    QCoreApplication::processEvents();
    const QImage betaAfterStale = mini.grab().toImage().convertToFormat(QImage::Format_RGBA8888);
    expect(betaReady && !music.collections->isLiked(betaId) && like->accessibleDescription() == QStringLiteral("未喜欢"),
           QStringLiteral("切歌后 Beta 自身收藏状态仍未喜欢"));
    expect(!mini.accessibleDescription().contains(QStringLiteral("已设为喜爱")),
           QStringLiteral("Alpha 迟到的收藏反馈不串到 Beta 无障碍状态：") + mini.accessibleDescription());
    expect(issue269ChangedPixels(betaBeforeStale, betaAfterStale, QRect(349, 102, 69, 44)) == 0,
           QStringLiteral("Alpha 迟到的收藏反馈不重绘到 Beta 最终画面"));
    previous->click();
    const bool movedPrevious = waitFor([&] {
        return player.current.value(QStringLiteral("id")).toString() == alphaId && !player.loading && !player.failed &&
               like->accessibleDescription() == QStringLiteral("未喜欢") && like->toolTip() == QStringLiteral("喜欢歌曲");
    }, 3000);
    QCoreApplication::processEvents();
    expect(movedPrevious && mini.windowTitle() == expectedTitle && !music.collections->isLiked(alphaId),
           QStringLiteral("点击上一首回到首曲并保留已取消收藏：") + mini.windowTitle() + QStringLiteral(" / ") +
               like->accessibleDescription());
    expect(!mini.accessibleDescription().contains(QStringLiteral("已加入喜欢")) &&
               !mini.accessibleDescription().contains(QStringLiteral("已从喜欢")),
           QStringLiteral("切回首曲不残留 Beta 期间的收藏反馈：") + mini.accessibleDescription());
    back->click();
    QCoreApplication::processEvents();
    expect(!mini.isActive() && mainWindow.isVisible(), QStringLiteral("点击返回退出 Mini 并恢复主窗可见性"));
    qInfo().noquote() << "issue269 desktop mini checks:" << (ok ? "passed" : "FAILED");
    return ok;
}
} // namespace
#endif

/** 不创建脚本引擎，验证原生业务可直接使用缓存、账号代数、封面和官方播放边界。 */
bool runNativeHostChecks(const QString &root) {
    Host host(root, true);
    int requests = 0;
    host.fixture = [&](QString, QJsonObject parameters) {
        ++requests;
        return QJsonObject{{"body", QJsonObject{{"code", 200}, {"query", parameters["keywords"]}}}};
    };
    int replies = 0;
    bool ok = checkMarketReleaseCompatibility();
    ok &= checkIssue148RecordGate();
#ifdef Q_OS_WIN
    ok &= checkStartupWindowSizing();
#endif
    ok &= checkIssue154CameraSettlement(root);
    ok &= checkPoolTaskGuard();
    ok &= checkSceneTaskRecovery();
    // descriptor 在桥启动前加载；core-only 时仍保留 siren/local。
    const auto &registry = ProviderRegistry::instance();
    ok &= registry.contains("siren") && registry.contains("local");
    ok &= registry.sessionLabel("siren") == "MONSTER SIREN";
    ok &= registry.columns("siren").size() == 5;
    ok &= registry.qualityOptions("siren").size() == 1;
    for (const auto &id : registry.ids()) {
        if (id == "local" || id == "siren") {
            continue;
        }
        ok &= !registry.name(id).isEmpty();
        ok &= !registry.columns(id).isEmpty();
        ok &= registry.maxQueryLength(id) > 0;
    }
    QTemporaryDir emptyRoot;
    ProviderRegistry::instance().load(emptyRoot.path());
    ok &= ProviderRegistry::instance().ids() == QStringList{"siren", "local"};
    ok &= ProviderRegistry::instance().defaultId().isEmpty();
    ok &= ProviderRegistry::instance().fallbackId() == "siren";
    ProviderRegistry::instance().load(root);
#ifdef Q_OS_MACOS
    ok &= Host::isPreferenceKey("menu-bar-layout");
    ok &= Host::isPreferenceKey("menu-bar-lyrics-translation");
#endif

    // 插件市场：本地 file:// 索引、下载、安装与启用/禁用。
    QTemporaryDir market;
    ok &= market.isValid();
    const QJsonObject fixtureManifest{
        {"schemaVersion", 2},
        {"apiVersion", "2.0"},
        {"id", "fixture"},
        {"display", QJsonObject{{"name", "Fixture"}}},
        {"capabilities", QJsonObject{{"search", true}}},
    };
    const QByteArray javascript = "module.exports = { create() { return { dispatchNative() {} }; } };\n";
    const auto indexPath = market.filePath("files.json");
    enum class IndexFixture { Missing, Valid, WrongDigest, MalformedDigest, Empty };
    const auto writeMarket = [&](const QString &version, const QByteArray &script, bool badDigest = false,
                                 IndexFixture indexFixture = IndexFixture::Missing) {
        auto manifest = fixtureManifest;
        manifest["version"] = version;
        const auto name = "fixture-" + version + ".rhineplugin";
        const auto bytes = PluginTestPackage::encode(manifest, script);
        auto listing = marketAsset(name, bytes);
        if (badDigest) {
            listing["digest"] = "sha256:" + QString(64, '0');
        }
        QJsonArray files{listing};
        if (indexFixture != IndexFixture::Missing) {
            const auto sha256 =
                QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
            const QJsonObject marketIndex{
                {"plugins",
                 QJsonArray{QJsonObject{
                     {"id", "fixture"},
                     {"name", "测试插件"},
                     {"version", version},
                     {"package",
                      QJsonObject{{"url", name},
                                  {"size", bytes.size()},
                                  {"sha256", badDigest ? QString(64, '0') : sha256}}}}}}};
            const auto indexBytes =
                QJsonDocument(indexFixture == IndexFixture::Empty ? QJsonObject{{"plugins", QJsonArray{}}}
                                                                  : marketIndex)
                    .toJson();
            if (!PluginTestPackage::write(market.filePath("index.json"), indexBytes)) {
                return false;
            }
            auto indexAsset = marketAsset("index.json", indexBytes);
            if (indexFixture == IndexFixture::WrongDigest) {
                indexAsset["digest"] = "sha256:" + QString(64, '0');
            }
            if (indexFixture == IndexFixture::MalformedDigest) {
                indexAsset["digest"] = "sha256:truncated";
            }
            files.append(indexAsset);
        } else {
            files.append(QJsonObject{{"name", "index.json"}});
        }
        return PluginTestPackage::write(market.filePath(name), bytes) &&
               PluginTestPackage::write(indexPath, QJsonDocument(QJsonObject{{"body", "Minimum client version: v0.0.0"}, {"files", files}}).toJson());
    };
    qputenv("RHINE_PLUGIN_MARKETPLACE_URL", QUrl::fromLocalFile(indexPath).toString().toUtf8());
    Host marketplaceHost(root, true);
    int pluginReloads = 0;
    QString marketInstallError;
    QJsonObject installPreview;
    QObject::connect(&marketplaceHost, &Host::pluginInstallConfirmation,
                     [&installPreview](QJsonObject preview) { installPreview = std::move(preview); });
    QObject::connect(&marketplaceHost, &Host::pluginInstallFinished,
                     [&marketInstallError](const QString &error) { marketInstallError = error; });
    QObject::connect(&marketplaceHost, &Host::pluginsReloaded, [&] { ++pluginReloads; });
    const auto checkIndexFallback = [&](IndexFixture indexFixture, const QString &version,
                                        const char *scenario) {
        if (!writeMarket(version, javascript, false, indexFixture)) {
            return false;
        }
        marketplaceHost.refreshPluginMarketplace();
        const bool finished =
            waitFor([&] { return !marketplaceHost.pluginMarketplaceState()["loading"].toBool(); });
        const auto state = marketplaceHost.pluginMarketplaceState();
        const auto plugins = state["plugins"].toArray();
        const auto fallback = plugins.at(0).toObject();
        const auto package = fallback["package"].toObject();
        if (!finished || plugins.size() != 1 || fallback["id"] != "fixture" ||
            fallback["name"] != "fixture" || fallback["version"] != version ||
            QUrl(package["url"].toString()).fileName() != "fixture-" + version + ".rhineplugin" ||
            !state["status"].toString().startsWith("已载入")) {
            qCritical() << "Marketplace did not fall back to the release package" << scenario
                        << state["status"];
            return false;
        }
        return true;
    };
    ok &= checkIndexFallback(IndexFixture::WrongDigest, "1.0.1", "valid index with a mismatched digest");
    ok &= checkIndexFallback(IndexFixture::MalformedDigest, "1.0.3", "malformed index digest");
    ok &= checkIndexFallback(IndexFixture::Empty, "1.0.2", "verified index with no packages");
    ok &= writeMarket("1.0.0", javascript, false, IndexFixture::Valid);
    marketplaceHost.refreshPluginMarketplace();
    ok &= waitFor([&] {
        const auto state = marketplaceHost.pluginMarketplaceState();
        return !state["loading"].toBool() && state["plugins"].toArray().size() == 1;
    });
    ok &= marketplaceHost.pluginMarketplaceState()["plugins"].toArray().first().toObject()["name"] == "测试插件";
    // 引导页仅显示官方插件，非官方测试插件不得出现在引导列表中。
    {
        Glyphs glyphs(root);
        MusicLibrary music(&marketplaceHost, QJsonDocument::fromJson(marketplaceHost.read("slots.json").toUtf8()).object());
        NativeHud guide(&marketplaceHost, &glyphs, &music, {});
        guide.action("onboarding:open");
        guide.action("onboarding:platform");
        const auto platforms = guide.state()["onboarding"].toObject()["platforms"].toArray();
        ok &= platforms.size() >= 1 && platforms.first().toObject()["id"] == "siren" &&
              platforms.first().toObject()["builtin"].toBool();
        if (PlatformFeatures::LocalMusic) {
            ok &= platforms.size() == 2 && platforms[1].toObject()["id"] == "local" &&
                  platforms[1].toObject()["builtin"].toBool();
            guide.commentsMode = true;
            guide.query = QStringLiteral("stale");
            guide.action("onboarding:select:local");
            const auto afterLocal = guide.state()["onboarding"].toObject()["platforms"].toArray();
            ok &= music.provider == "local" && afterLocal[1].toObject()["connected"].toBool() &&
                  !guide.commentsMode && guide.query.isEmpty();
        } else {
            ok &= platforms.size() == 1;
        }
        guide.action("onboarding:select:siren");
        const auto afterSiren = guide.state()["onboarding"].toObject()["platforms"].toArray();
        ok &= music.provider == "siren" && afterSiren.first().toObject()["connected"].toBool();
        guide.action("onboarding:select:fixture");
        ok &= guide.onboardingVisible() && guide.modal.isEmpty() && !marketplaceHost.pluginInstallPending();
        ok &= !guide.state()["onboarding"].toObject()["installing"].toBool();
        ok &= !QFile::exists(AppStorage::dataDirectory() + "/plugins/fixture/plugin.cjs");
        installPreview = {};
    }
    ok &= marketplaceHost.installMarketplacePlugin("fixture").isEmpty();
    ok &= waitFor([&] { return !installPreview.isEmpty(); });
    ok &= installPreview["action"] == "新安装";
    ok &= !QFile::exists(AppStorage::dataDirectory() + "/plugins/fixture/plugin.cjs");
    marketplaceHost.confirmPluginInstall();
    ok &= waitFor(
        [&] { return marketplaceHost.pluginMarketplaceState()["status"].toString().startsWith("已安装"); });
    ok &= QFile::exists(AppStorage::dataDirectory() + "/plugins/fixture/plugin.cjs");
    if (pluginReloads != 1) {
        qCritical() << "Marketplace install reload count" << pluginReloads << marketInstallError
                    << marketplaceHost.pluginMarketplaceState()["status"].toString();
        ok = false;
    }
    ok &= marketplaceHost.pluginEnabled("fixture");
    marketplaceHost.setPluginEnabled("fixture", false);
    ok &= !marketplaceHost.pluginEnabled("fixture");
    ok &= !ProviderRegistry::instance().contains("fixture");
    marketplaceHost.setPluginEnabled("fixture", true);
    ok &= ProviderRegistry::instance().contains("fixture");
    ok &= writeMarket("2.0.0", javascript);
    marketplaceHost.checkPluginUpdates();
    ok &= waitFor([&] { return !marketplaceHost.pluginMarketplaceState()["loading"].toBool(); });
    const auto beforeUpdate = marketplaceHost.pluginMarketplaceState();
    bool managerDetectedUpdate = false;
    for (const auto &entry : marketplaceHost.pluginManagerState()) {
        if (entry.toObject()["id"].toString() == "fixture") {
            managerDetectedUpdate = entry.toObject()["updateAvailable"].toBool();
            break;
        }
    }
    if (beforeUpdate["updatesAvailable"].toInt() != 1 || !managerDetectedUpdate) {
        qCritical() << "Plugin update was not detected" << beforeUpdate["status"].toString()
                    << beforeUpdate["updatesAvailable"].toInt();
        ok = false;
    }
    installPreview = {};
    ok &= marketplaceHost.installMarketplacePlugin("fixture").isEmpty();
    ok &= waitFor([&] { return !installPreview.isEmpty(); });
    ok &= installPreview["action"] == "升级";
    marketplaceHost.confirmPluginInstall();
    ok &= waitFor([&] {
        return marketplaceHost.pluginMarketplaceState()["status"].toString().startsWith("已安装") &&
               ProviderRegistry::instance().manifest("fixture")["version"].toString() == "2.0.0";
    });
    if (pluginReloads != 4) {
        qCritical() << "Marketplace update reload count" << pluginReloads << marketInstallError
                    << marketplaceHost.pluginMarketplaceState()["status"].toString();
        ok = false;
    }
    {
        ok &= writeMarket("2.0.0", javascript, true);
        marketplaceHost.refreshPluginMarketplace();
        installPreview = {};
        marketInstallError.clear();
        ok &= marketplaceHost.installMarketplacePlugin("fixture").isEmpty();
        ok &= waitFor([&] { return !marketInstallError.isEmpty(); });
        ok &= marketInstallError.contains("SHA-256") && installPreview.isEmpty();
        ok &= ProviderRegistry::instance().manifest("fixture")["version"] == "2.0.0";

        ok &= writeMarket("2.0.0", "module.exports = { create() { throw Error('fixture failure'); } };\n");
        marketplaceHost.refreshPluginMarketplace();
        installPreview = {};
        ok &= marketplaceHost.installMarketplacePlugin("fixture").isEmpty();
        ok &= waitFor([&] { return !installPreview.isEmpty(); });
        ok &= installPreview["action"] == "覆盖安装";
        QString installError;
        const auto connection = QObject::connect(&marketplaceHost, &Host::pluginInstallFinished,
                                                 [&installError](QString error) { installError = error; });
        marketplaceHost.confirmPluginInstall();
        ok &= waitFor([&] { return !installError.isEmpty(); });
        QObject::disconnect(connection);
        QFile current(AppStorage::dataDirectory() + "/plugins/fixture/plugin.cjs");
        ok &= current.open(QIODevice::ReadOnly) && !current.readAll().contains("fixture failure");
        ok &= ProviderRegistry::instance().manifest("fixture")["version"] == "2.0.0";
    }
    qInfo() << "market re-enabled" << ok << ProviderRegistry::instance().contains("fixture");
    qunsetenv("RHINE_PLUGIN_MARKETPLACE_URL");
    QDir(AppStorage::dataDirectory() + "/plugins/.backup-fixture").removeRecursively();
    QDir(AppStorage::dataDirectory() + "/plugins/fixture").removeRecursively();
    marketplaceHost.reloadPlugins();
    ok &= checkLocalPluginPackage(marketplaceHost);
#if defined(Q_OS_IOS) && !defined(RHINE_APP_STORE)
    ok &= runIOSBridgeChecks(root);
#endif
    const auto receive = [&](QJsonObject response, QString error) {
        ++replies;
        ok &= error.isEmpty() && response["body"].toObject()["query"] == "native" &&
              response["_epoch"].toInt() == host.epoch;
    };
    host.requestJson("/native/siren/search", {{"keywords", "native"}}, receive);
    host.requestJson("/native/siren/search", {{"keywords", "native"}}, receive);
    ok &= waitFor([&] { return replies == 2; }) && requests == 1;
    host.requestJson("/native/siren/search", {{"keywords", "native"}}, receive);
    ok &= waitFor([&] { return replies == 3; }) && requests == 1;

    const auto originalEpoch = host.epoch;
    bool staleReceived = false;
    host.requestJson("/login/qr/check", {}, [&](QJsonObject response, QString error) {
        staleReceived = error.isEmpty() && response["_epoch"].toInt() == originalEpoch &&
                        response["_epoch"].toInt() != host.epoch;
    });
    host.logout();
    ok &= waitFor([&] { return staleReceived; });

    // v2 凭据原样保存；旧扁平 jar 的迁移映射由插件 manifest 声明。
    const QJsonObject credentials{{"version", 2},
                                  {"providers", QJsonObject{{"alpha", QJsonObject{{"cookies", QJsonObject{{"a", "1"}}}}}}}};
    ok &= Host::storageCredential(credentials) == credentials;
    const auto migrated = Host::migrateCredential(credentials);
    ok &= migrated["version"].toInt() == 2 && migrated["providers"].isObject();
    const bool idempotent = Host::migrateCredential(migrated) == migrated;
    ok &= idempotent;

    // Cookie 按 provider 写入不同切片；旧代数的响应不能覆盖新登录。
    const auto available = ProviderRegistry::instance().ids();
    if (!available.contains("local") || !available.contains("siren")) {
        qCritical() << "Core providers missing after plugin reload" << available;
        return false;
    }
    {
        const auto first = QStringLiteral("local");
        const auto second = QStringLiteral("siren");
        Host scoped(root, true);
        scoped.setProvider(first);
        scoped.acceptCookies(R"(["alpha=one; Path=/"])", scoped.epoch, {}, first);
        scoped.setProvider(second);
        scoped.acceptCookies(R"(["beta=two; Path=/"])", scoped.epoch, {}, second);
        const auto firstCookies = Host::credentialCookies(scoped.credentials, first);
        const auto secondCookies = Host::credentialCookies(scoped.credentials, second);
        ok &= firstCookies["alpha"].toString() == "one" && !firstCookies.contains("beta");
        ok &= secondCookies["beta"].toString() == "two" && !secondCookies.contains("alpha");
        const auto staleEpoch = scoped.epoch;
        scoped.bumpEpoch();
        ok &= scoped.epoch == staleEpoch + 1;
        scoped.acceptCookies(R"(["beta=stale; Path=/"])", staleEpoch, {}, second);
        ok &= Host::credentialCookies(scoped.credentials, second)["beta"].toString() == "two";
        // 跨命名空间写入只落在当前来源，不能改写其他来源的账号。
        scoped.acceptCookies(R"(["alpha=leak; Path=/"])", scoped.epoch, {}, second);
        ok &= Host::credentialCookies(scoped.credentials, first)["alpha"].toString() == "one";
        scoped.logout();
        ok &= AccountService::hasStoredCredentials(scoped.credentials);
        ok &= Host::credentialCookies(scoped.credentials, first)["alpha"].toString() == "one";
        scoped.setProvider(first);
        scoped.logout();
        ok &= Host::credentialCookies(scoped.credentials, first).isEmpty();
        ok &= !AccountService::hasStoredCredentials(scoped.credentials);
#ifndef Q_OS_IOS
        // 使用实际打包的 Worker，覆盖冷启动排队和运行中的第二次发送。只解析内存歌词。
        scoped.offline = false;
        for (const auto &marker : {QStringLiteral("cold"), QStringLiteral("warm")}) {
            int replies = 0;
            bool parsed = false;
            scoped.requestJson("/local/lyrics", {{"content", "[00:01.00]" + marker}},
                               [&](QJsonObject response, QString error) {
                                   ++replies;
                                   const auto doc = response["body"].toObject()["document"].toObject();
                                   parsed = error.isEmpty() && doc["source"] == "local" &&
                                            QJsonDocument(doc).toJson().contains(marker.toUtf8());
                               });
            if (!waitFor([&] { return replies > 0; }, 10000) || replies != 1 || !parsed) {
                qCritical() << "Local lyrics round trip failed" << marker;
                scoped.offline = true;
                return false;
            }
        }
        scoped.offline = true;
#endif
    }
    qInfo() << "host check scoped" << ok;

    QImage image(2, 2, QImage::Format_RGBA8888);
    image.fill(Qt::red);
    const QString cover = "https://hycdn.cn/native-fixture.jpg";
    host.fixtureImage(cover, image);
    bool coverReady = false;
    host.loadCover(cover, [&](QString key) { coverReady = key == cover && host.image(key) == image; });
    ok &= coverReady;
    QImage largeCover(1024, 1024, QImage::Format_RGBA8888);
    largeCover.fill(Qt::blue);
    host.fixtureImage("current-cover", largeCover);
    host.fixtureImage("playing-cover", largeCover);
    host.trimMemory({"current-cover", "playing-cover"});
    ok &= host.image("current-cover") == largeCover && host.image("playing-cover") == largeCover;
    bool invalidId = false;
    bool official = false;
#ifdef Q_OS_IOS
    host.playOfficial("invalid", [&](QString error) { invalidId = error == "当前平台仅支持面板内播放"; });
    host.playOfficial("42", [&](QString value) { official = value == "当前平台仅支持面板内播放"; });
    host.mediaControl("volume", 0.2);
    ok &= host.mediaState()["volume"].toDouble() == 1.0;
#else
    host.playOfficial("invalid", [&](QString error) { invalidId = error == "请先选择一首歌曲"; });
    host.playOfficial("42", [&](QString value) { official = value == "OFFLINE_PLAY:42"; });
#endif
    ok &= invalidId && official;
    bool delayed = false;
    host.schedule(0, [&] { delayed = true; });
    ok &= !delayed && waitFor([&] { return delayed; });
    bool afterShutdown = false;
    host.schedule(0, [&] { afterShutdown = true; });
    host.shutdown();
    QCoreApplication::processEvents();
    ok &= !afterShutdown;
    {
        Glyphs layoutGlyphs(root);
        ok &= checkIssue148SheetScale(layoutGlyphs);
        ok &= checkIssue148ArchiveRows(layoutGlyphs);
        ok &= checkIssue197SongNav(layoutGlyphs);
        ok &= checkIssue197SongHits(layoutGlyphs);
        ok &= checkIssue197GlassSong(layoutGlyphs);
    }
#ifdef RHINE_ISSUE269_DESKTOP_MINI_TEST
    ok &= checkIssue269DesktopMini(root);
#else
    qCritical().noquote() << "FAIL: issue269 desktop mini: DesktopMiniPlayer product capability is absent";
    ok = false;
#endif
    qInfo() << "Native Host callbacks, request merging, cache, epoch, images and shutdown:"
            << (ok ? "passed" : "FAILED");
    return ok;
}

// ===== issue #148：正方形窗口修复的自我检查 =====
namespace {
constexpr double PanelNeed148 = 36. + 354. + 34.; // titleReserve + 控制区 + 手势区 = 424
QJsonObject recordGateFrame148(double aspect) {
    return QJsonObject{{"mobileHud", true},
                       {"mode", QStringLiteral("detail")},
                       {"viewer", false},
                       {"songPanelTop", .42},
                       {"aspect", aspect}};
}
struct SongLayoutProbe148 {
    double mHeight = 0;
    double panelTop = 0;
    double sheetScale = 0;
};
SongLayoutProbe148 probeSongLayout148(Glyphs &glyphs, double aspect) {
    ResponsiveHudLayout layout;
    layout.resize(1080. * aspect);
    PlayerBar::State player;
    player.title = QStringLiteral("Magic Theorem (Instrumental)");
    player.artist = QStringLiteral("塞壬唱片-MSR");
    player.hasTrack = true;
    player.durationMs = 243000;
    layout.setPlayer(player);
    SongDetailCard::Model song;
    song.title = player.title;
    song.artist = player.artist;
    song.dark = true;
    layout.setSong(song);
    const QJsonObject source{{"dark", true}, {"mode", QStringLiteral("detail")}, {"selectedSongIsCurrent", true}};
    QJsonArray commands;
    QJsonArray hits;
    layout.arrange(commands, hits, source, QStringLiteral("detail"), glyphs);
    const auto state = layout.state(source);
    SongLayoutProbe148 probe;
    probe.mHeight = 1080. / layout.unit();
    const auto top = state["songPanelTop"];
    probe.panelTop = top.toDouble() * probe.mHeight;
    probe.sheetScale = (probe.mHeight - probe.panelTop) / PanelNeed148;
    return probe;
}
struct ArchiveMaskProbe148 {
    double listTop = 0;
    double mHeight = 0;
    double maskEnd = 0;
    double maskStart = 0;
    bool hasMask = false;
};
ArchiveMaskProbe148 probeArchiveMask148(Glyphs &glyphs, double aspect) {
    ResponsiveHudLayout layout;
    layout.resize(1080. * aspect);
    PlayerBar::State player;
    player.title = QStringLiteral("Magic Theorem (Instrumental)");
    player.artist = QStringLiteral("塞壬唱片-MSR");
    player.hasTrack = true;
    layout.setPlayer(player);
    QJsonArray rows;
    for (int i = 0; i < 8; ++i) {
        rows.append(QJsonObject{{"id", QString::number(900 + i)},
                                {"title", QStringLiteral("Magic Theorem %1").arg(i)},
                                {"artist", QStringLiteral("塞壬唱片-MSR")},
                                {"stamp", QStringLiteral("3:1%1").arg(i % 10)},
                                {"key", QString::number(900 + i)}});
    }
    const QJsonObject source{{"dark", true},
                             {"mode", QStringLiteral("archive")},
                             {"archiveRows", rows},
                             {"archiveIndex", 0},
                             {"archiveTotal", 944},
                             {"canPlayArchive", true}};
    QJsonArray commands;
    QJsonArray hits;
    layout.arrange(commands, hits, source, QStringLiteral("archive"), glyphs);
    const auto state = layout.state(source);
    ArchiveMaskProbe148 probe;
    probe.listTop = state["archiveListY"].toDouble() / layout.unit();
    probe.mHeight = 1080. / layout.unit();
    for (const auto &value : commands) {
        const auto command = value.toArray();
        if (command.at(0).toString() != QLatin1String("vertical-mask")) {
            continue;
        }
        const double height = command.at(5).toDouble();
        if (height <= 0.) {
            continue;
        }
        probe.maskStart = command.at(3).toDouble();
        probe.maskEnd = probe.maskStart + height;
        probe.hasMask = true;
        break;
    }
    return probe;
}} // namespace

bool checkIssue148RecordGate() {
    bool ok = true;
    const auto expect = [&](const char *label, const QJsonObject &frame, bool wanted) {
        const bool actual = hideRecordForShortSongPage(frame);
        if (actual != wanted) {
            qCritical() << "[148] record gate mismatch" << label << "expected" << wanted << "actual" << actual
                        << frame;
            ok = false;
        }
        qInfo().noquote() << "[148] gate" << label << "expected=" << (wanted ? 1 : 0)
                          << "actual=" << (actual ? 1 : 0) << (actual == wanted ? "PASS" : "FAIL");
    };
    for (const double aspect : {0.460, 0.600, 0.7380}) {
        expect("aspect", recordGateFrame148(aspect), false);
    }
    for (const double aspect : {0.7391, 0.750, 0.920, 1.000}) {
        expect("aspect", recordGateFrame148(aspect), true);
    }
    expect("aspect=0.7389", recordGateFrame148(.7389), false);
    expect("aspect=0.7390", recordGateFrame148(.7390), false);
    auto frame = recordGateFrame148(.920);
    frame["mode"] = QStringLiteral("archive");
    expect("mode=archive", frame, false);
    frame = recordGateFrame148(.920);
    frame["viewer"] = true;
    expect("viewer", frame, false);
    frame = recordGateFrame148(.920);
    frame["songPanelTop"] = 0.;
    expect("songPanelTop=0", frame, false);
    frame = recordGateFrame148(.920);
    frame["mobileHud"] = false;
    expect("mobileHud=false", frame, false);
    frame = recordGateFrame148(.920);
    frame.remove("aspect");
    expect("aspect missing", frame, false);
    return ok;
}

bool checkIssue197SongNav(Glyphs &glyphs) {
    bool ok = true;
    constexpr double navBottom = 108.;
    constexpr double panelNeed = 424.;
    constexpr double titleWidth = 310.;
    for (const double aspect : {0.460, 0.600, 0.739, 0.750, 0.800, 0.850, 0.900, 0.920, 0.950, 0.990}) {
        ResponsiveHudLayout layout;
        layout.resize(1080. * aspect);
        const double mHeight = 1080. / layout.unit();
        PlayerBar::State player;
        player.title = QStringLiteral("Magic Theorem (Instrumental)");
        player.artist = QStringLiteral("塞壬唱片-MSR");
        player.durationMs = 243000;
        layout.setPlayer(player);
        SongDetailCard::Model song;
        song.title = player.title;
        song.artist = player.artist;
        song.dark = true;
        layout.setSong(song);
        QJsonObject source{{"dark", true},
                           {"mode", QStringLiteral("detail")},
                           {"selectedSongIsCurrent", true},
                           {"songPanelTop", .42}};
        QJsonArray commands;
        QJsonArray hits;
        layout.arrange(commands, hits, source, QStringLiteral("detail"), glyphs);
        const QJsonObject state = layout.state(source);
        const double panelTop = state[QStringLiteral("songPanelTop")].toDouble() * mHeight;
        double contentTop = mHeight;
        double contentBottom = 0.;
        for (const QJsonValue &entry : commands) {
            const QJsonArray command = entry.toArray();
            if (command.size() < 5 || command.at(0).toString() != QStringLiteral("text")) {
                continue;
            }
            const double y = command.at(3).toDouble();
            const double size = command.at(4).toDouble();
            if (y >= navBottom - 0.5) {
                contentTop = std::min(contentTop, y);
                contentBottom = std::max(contentBottom, y + size * 1.2);
            }
        }
        // 右侧爱心在最宽形态下左沿 373-22=351；标题块 20+310=330，留 21pt 间距。
        const double titleRight = 20. + titleWidth;
        const double likeLeft = 373. - 22.;
        const bool clearsNav = panelTop >= navBottom - 0.5 && contentTop >= navBottom - 0.5;
        const bool clearsLike = titleRight <= likeLeft - 0.5;
        const bool fits = contentBottom <= mHeight + 0.5;
        qInfo("[197] aspect %.3f height %.2f panelTop %.2f content %.2f..%.2f titleRight %.1f "
              "likeLeft %.1f nav %s like %s fit %s",
              aspect, mHeight, panelTop, contentTop, contentBottom, titleRight, likeLeft,
              clearsNav ? "ok" : "FAIL", clearsLike ? "ok" : "FAIL", fits ? "ok" : "FAIL");
        if (!clearsNav || !clearsLike || !fits) {
            ok = false;
        }
        if (aspect <= 0.600) {
            const bool unchanged = std::abs(panelTop - std::max(0., mHeight - panelNeed)) < 1e-6;
            if (!unchanged) {
                qCritical() << "[197] tall layout changed for aspect" << aspect << "panelTop"
                            << panelTop;
                ok = false;
            }
        }
    }
    return ok;
}

namespace {
QRectF hitRect197(const QJsonArray &hits, const QString &action, double unit) {
    for (const QJsonValue &value : hits) {
        const QJsonObject hit = value.toObject();
        if (hit.value(QStringLiteral("action")).toString() == action) {
            return QRectF(hit.value(QStringLiteral("x")).toDouble() / unit,
                          hit.value(QStringLiteral("y")).toDouble() / unit,
                          hit.value(QStringLiteral("width")).toDouble() / unit,
                          hit.value(QStringLiteral("height")).toDouble() / unit);
        }
    }
    return {};
}
QRectF fieldRect197(const QJsonObject &state, const QString &name, double unit) {
    const QJsonObject field = state.value(name).toObject();
    return QRectF(field.value(QStringLiteral("x")).toDouble() / unit,
                  field.value(QStringLiteral("y")).toDouble() / unit,
                  field.value(QStringLiteral("width")).toDouble() / unit,
                  field.value(QStringLiteral("height")).toDouble() / unit);
}
} // namespace

// 直接读取 arrange() 产出的真实命中矩形：必须存在、没有被裁短、没有越过底部手势区、互不重叠。
bool checkIssue197SongHits(Glyphs &glyphs) {
    struct Expected {
        const char *action;
        double minHeight;
    };
    const QVector<Expected> expected{{"player:prev", 48.}, {"player:toggle", 48.}, {"player:next", 48.},
                                     {"player:lyrics", 44.}, {"player:mode", 44.}, {"player:open", 44.},
                                     {"mobile:song-options", 44.}};
    bool ok = true;
    for (const double aspect : {0.750, 0.850, 0.920, 0.950, 0.990}) {
        for (const bool twoLineTitle : {false, true}) {
            ResponsiveHudLayout layout;
            layout.resize(1080. * aspect);
            const double mHeight = 1080. / layout.unit();
            PlayerBar::State player;
            player.title = twoLineTitle ? QStringLiteral("Magic Theorem (Instrumental) - Extended Version")
                                        : QStringLiteral("Magic Theorem");
            player.artist = QStringLiteral("Rhine Artist");
            player.hasTrack = true;
            player.seekable = true;
            player.durationMs = 243000;
            layout.setPlayer(player);
            SongDetailCard::Model song;
            song.title = player.title;
            song.artist = player.artist;
            song.dark = true;
            layout.setSong(song);
            const QJsonObject source{{"dark", true},
                                     {"mode", QStringLiteral("detail")},
                                     {"selectedSongIsCurrent", true},
                                     {"playerAudioVariant", QStringLiteral("Lossless")}};
            QJsonArray commands;
            QJsonArray hits;
            layout.arrange(commands, hits, source, QStringLiteral("detail"), glyphs);
            const QJsonObject state = layout.state(source);
            const double unit = layout.unit();
            const double safeBottom = mHeight - ResponsiveHudLayout::BottomGestureInset;
            QVector<QPair<QString, QRectF>> rects;
            for (const Expected &entry : expected) {
                const QString action = QString::fromLatin1(entry.action);
                const QRectF rect = hitRect197(hits, action, unit);
                const bool present = !rect.isEmpty();
                const bool tall = rect.height() >= entry.minHeight - 0.5;
                const bool inside = rect.bottom() <= safeBottom + 0.5 && rect.top() >= 0.;
                qInfo().noquote() << "[197] hits aspect=" << QString::number(aspect, 'f', 3)
                                  << (twoLineTitle ? "two-line" : "one-line") << action << "y="
                                  << QString::number(rect.y(), 'f', 2) << "h="
                                  << QString::number(rect.height(), 'f', 2) << "safeBottom="
                                  << QString::number(safeBottom, 'f', 2)
                                  << (present && tall && inside ? "PASS" : "FAIL");
                if (!present || !tall || !inside) {
                    qCritical() << "[197] song hit rect invalid" << action << aspect << twoLineTitle << rect
                                << safeBottom;
                    ok = false;
                }
                rects.append({action, rect});
            }
            const QRectF quality = hitRect197(hits, QStringLiteral("quality:open"), unit);
            const QRectF seek = fieldRect197(state, QStringLiteral("seek"), unit);
            if (quality.isEmpty() || seek.isEmpty()) {
                qCritical() << "[197] quality or seek rect missing" << aspect << twoLineTitle << quality << seek;
                ok = false;
            } else {
                rects.append({QStringLiteral("quality:open"), quality});
                rects.append({QStringLiteral("seek"), seek});
            }
            for (int first = 0; first < rects.size(); ++first) {
                for (int second = first + 1; second < rects.size(); ++second) {
                    const QRectF overlap = rects.at(first).second.intersected(rects.at(second).second);
                    if (overlap.width() > 0.5 && overlap.height() > 0.5) {
                        qCritical() << "[197] song hit rects overlap" << rects.at(first).first
                                    << rects.at(second).first << aspect << twoLineTitle << overlap;
                        ok = false;
                    }
                }
            }
        }
    }
    return ok;
}

// 透明主题的两行标题在近正方形窗口里不能压到进度条：歌手行的文字底边必须在进度轨道之上。
bool checkIssue197GlassSong(Glyphs &glyphs) {
    bool ok = true;
    const QString artist = QStringLiteral("Rhine Artist");
    for (const double aspect : {0.600, 0.750, 0.850, 0.920, 0.950, 0.990}) {
        for (const bool twoLineTitle : {false, true}) {
            ResponsiveHudLayout layout;
            layout.resize(1080. * aspect);
            const double unit = layout.unit();
            PlayerBar::State player;
            player.title = twoLineTitle ? QStringLiteral("Magic Theorem (Instrumental) - Extended Version")
                                        : QStringLiteral("Magic Theorem");
            player.artist = artist;
            player.hasTrack = true;
            player.seekable = true;
            player.durationMs = 243000;
            layout.setPlayer(player);
            SongDetailCard::Model song;
            song.title = player.title;
            song.artist = artist;
            song.dark = true;
            layout.setSong(song);
            const QJsonObject source{{"dark", true},
                                     {"glassCase", true},
                                     {"mode", QStringLiteral("detail")},
                                     {"selectedSongIsCurrent", true}};
            QJsonArray commands;
            QJsonArray hits;
            layout.arrange(commands, hits, source, QStringLiteral("detail"), glyphs);
            const QJsonObject state = layout.state(source);
            const QRectF seek = fieldRect197(state, QStringLiteral("seek"), unit);
            // 透明主题的进度轨道中心在拖动区顶之下 18，厚度 4。
            const double trackTop = seek.top() + 18. - 2.;
            double artistBottom = -1.;
            for (const QJsonValue &entry : commands) {
                const QJsonArray command = entry.toArray();
                if (command.size() >= 5 && command.at(0).toString() == QStringLiteral("text") &&
                    command.at(1).toString() == artist) {
                    artistBottom = command.at(3).toDouble() + command.at(4).toDouble() * 1.2;
                    break;
                }
            }
            const bool found = artistBottom >= 0. && !seek.isEmpty();
            const bool clear = found && artistBottom <= trackTop + 0.5;
            qInfo().noquote() << "[197] glass aspect=" << QString::number(aspect, 'f', 3)
                              << (twoLineTitle ? "two-line" : "one-line") << "artistBottom="
                              << QString::number(artistBottom, 'f', 2) << "trackTop="
                              << QString::number(trackTop, 'f', 2) << (clear ? "PASS" : "FAIL");
            if (!clear) {
                qCritical() << "[197] glass artist row reaches the progress track" << aspect << twoLineTitle
                            << artistBottom << trackTop;
                ok = false;
            }
        }
    }
    return ok;
}

bool checkIssue148SheetScale(Glyphs &glyphs) {
    bool ok = true;
    for (const double aspect : {0.600, 0.750, 0.920, 0.950, 0.999}) {
        const auto probe = probeSongLayout148(glyphs, aspect);
        // 面板顶来自真实排版；是否越界由 checkIssue197SongHits 直接检查控件命中区。
        const bool fits = probe.panelTop >= -1e-6 && probe.sheetScale <= 1. + 1e-6;
        qInfo().noquote() << "[148] sheet aspect=" << QString::number(aspect, 'f', 3) << "m_height="
                          << QString::number(probe.mHeight, 'f', 2) << "panelTop="
                          << QString::number(probe.panelTop, 'f', 2) << "sheetScale="
                          << QString::number(probe.sheetScale, 'f', 4) << (fits ? "PASS" : "FAIL");
        if (!fits) {
            qCritical() << "[148] song panel scale is invalid at aspect" << aspect << probe.mHeight
                        << probe.panelTop << probe.sheetScale;
            ok = false;
        }
    }
    const auto below = probeSongLayout148(glyphs, 393. / 533.);
    const auto above = probeSongLayout148(glyphs, 393. / 531.);
    const bool boundaryOk = std::abs(below.sheetScale - 1.) < 1e-6 && above.sheetScale < 1. - 1e-6;
    qInfo().noquote() << "[148] sheet boundary 0.737=" << QString::number(below.sheetScale, 'f', 4)
                      << " 0.740=" << QString::number(above.sheetScale, 'f', 4)
                      << (boundaryOk ? "PASS" : "FAIL");
    if (!boundaryOk) {
        qCritical() << "[148] sheet scale boundary is not at aspect 393/(424+108)=0.7387"
                    << below.sheetScale
                    << above.sheetScale;
        ok = false;
    }
    return ok;
}

bool checkIssue148ArchiveRows(Glyphs &glyphs) {
    // 与实现同源：矮画布下 maskEnd 收敛到 listBottom = listTop + slots*48（ResponsiveHudPages.cpp:78-90,200）。
    bool ok = true;
    for (const auto &entry : QVector<QPair<double, int>>{{0.460, 4}, {0.600, 4}, {0.750, 2}, {0.920, 2},
                                                         {0.950, 2}, {0.999, 2}}) {
        const auto probe = probeArchiveMask148(glyphs, entry.first);
        const double canvasBottom = probe.mHeight - 34. - 110.;
        const double expected = std::min(canvasBottom, probe.listTop + 48. * entry.second);
        const int predicted = probe.listTop + 48. * 4. > canvasBottom ? 2 : 4;
        const bool shortArchive = entry.second == 2;
        // 4 槽时 maskEnd 仍由画布底决定，只要求它不低于 listBottom。
        const bool okCase = std::abs(probe.maskEnd - expected) < .5 && predicted == entry.second;
        qInfo().noquote() << "[148] archive aspect=" << QString::number(entry.first, 'f', 3)
                          << "slots=" << entry.second << "listTop=" << QString::number(probe.listTop, 'f', 1)
                          << "expectedBottom=" << QString::number(expected, 'f', 1) << "maskEnd="
                          << QString::number(probe.maskEnd, 'f', 1) << (okCase ? "PASS" : "FAIL");
        if (!okCase) {
            qCritical() << "[148] archive mask end does not match slot bottom" << entry.first << entry.second
                        << probe.listTop << expected << probe.maskEnd;
            ok = false;
        }
    }
    return ok;
}// ===== end issue #148 =====

