#include "PlaybackConnection.h"
#if RHINE_REHEARSAL
#include "storage/AudioCacheStore.h"
#endif
#include <QAudioDevice>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <functional>
#include <memory>

namespace {
bool waitFor(const std::function<bool()> &ready, int timeoutMs = 10000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    return ready();
}

/** 静音 PCM 避免测试打扰用户，真实时长与 EOF 仍经过 FFmpeg 和输出设备。 */
bool writeWave(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    constexpr int sampleBytes = 8000 * 2 * 120;
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(36 + sampleBytes);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2)
           << quint16(16);
    stream.writeRawData("data", 4);
    stream << quint32(sampleBytes);
    return file.write(QByteArray(sampleBytes, '\0')) == sampleBytes;
}
}

/**
 * 用真实服务与 GUI 进程验证核心生命周期：
 * 独立服务持有播放、GUI 可以挂接和崩溃、显式退出会回收服务。
 * 所有数据和套接字均限定在本轮临时目录。
 */
bool runPlaybackServiceChecks(const QString &sourceResources, const QString &executable, const QString &gui) {
    QTemporaryDir directory;
    if (!directory.isValid() || !writeWave(directory.path() + "/silence.wav")) {
        return false;
    }
    // 恢复与跨进程用例只读取自身临时资源，不依赖终端的用户目录访问身份。
    const auto resources = directory.path() + "/resources";
    QDir().mkpath(resources);
    for (const auto &file : QDir(sourceResources).entryInfoList(QDir::Files)) {
        if (!QFile::copy(file.absoluteFilePath(), resources + '/' + file.fileName())) {
            return false;
        }
    }
    QDirIterator badges(sourceResources + "/quality", QDir::Files, QDirIterator::Subdirectories);
    while (badges.hasNext()) {
        const auto source = badges.next();
        const auto target =
            resources + "/quality/" + QDir(sourceResources + "/quality").relativeFilePath(source);
        QDir().mkpath(QFileInfo(target).absolutePath());
        if (!QFile::copy(source, target)) {
            return false;
        }
    }
    bool ok = true;
    auto check = [&](bool condition, const char *message) {
        if (!condition) {
            qCritical() << "FAIL:" << message;
            ok = false;
        }
    };
    const auto scope = QDir(directory.path()).absoluteFilePath("data").toUtf8();
    auto endpoint =
        "rhine-playback-" +
        QString::fromLatin1(QCryptographicHash::hash(scope, QCryptographicHash::Sha256).toHex().left(24));
#ifndef Q_OS_WIN
    endpoint.prepend("/tmp/");
#endif
    QProcess service;
#if RHINE_REHEARSAL
    auto serviceEnvironment = QProcessEnvironment::systemEnvironment();
    serviceEnvironment.insert("USERPROFILE", directory.path());
    serviceEnvironment.insert("HOME", directory.path());
    service.setProcessEnvironment(serviceEnvironment);
#endif
    service.setProcessChannelMode(QProcess::MergedChannels);
    service.start(executable, {"--resources", resources, "--gui", gui, "--offline-test", directory.path()});
    if (!service.waitForStarted()) {
        qCritical() << service.errorString();
        return false;
    }
    auto connection = std::make_unique<PlaybackConnection>();
    if (!waitFor([&] { return connection->connectToService(endpoint, 50); })) {
        qCritical() << "Playback service did not listen:" << service.readAll();
        service.kill();
        service.waitForFinished();
        return false;
    }
    check(connection->call("hello")["protocol"] == PlaybackConnection::ProtocolVersion,
          "real helper accepts IPC handshake");
    check(connection->snapshot()["servicePid"].toInteger() == service.processId(),
          "playback owner is the separate helper process");
    const auto storage = connection->call("storage.stats")["items"].toArray();
    check(!storage.isEmpty(), "service provides a storage status");
    const auto cleared = connection->call("storage.clearCaches")["items"].toArray();
    check(cleared.size() >= 3, "service acknowledges each cache operation");
    connection->call("host.setProvider", {{"provider", "local"}});
    connection->call("player.volume", {{"value", 0}});
    connection->call("host.diagnostics", {{"enabled", true}});
    QJsonArray queue;
    for (int index = 0; index < 3; ++index) {
        queue.append(QJsonObject{{"kind", "song"},
                                 {"provider", "local"},
                                 {"id", QString::number(index)},
                                 {"title", "IPC fixture"},
                                 {"path", directory.path() + "/silence.wav"},
                                 {"url", QUrl::fromLocalFile(directory.path() + "/silence.wav").toString()}});
    }
    const auto collection = QJsonObject{{"key", "fixture-album"}, {"ids", QJsonArray{"0", "1", "2"}}};
    connection->call("player.play", {{"track", queue[0]}, {"source", queue}, {"collection", collection}});
    auto next = queue[0].toObject();
    next["id"] = "inserted-next";
    connection->call("player.enqueue", {{"track", next}, {"next", true}});
    connection->call("player.play", {{"track", queue[1]}, {"source", queue}, {"collection", collection}});
    const auto collectionSnapshot = connection->snapshot();
    check(collectionSnapshot["current"].toObject()["id"] == "1" &&
              collectionSnapshot["queue"].toArray().at(1).toObject()["id"] == "inserted-next" &&
              collectionSnapshot["queue"].toArray().size() == 4,
          "collection playback IPC preserves the service queue when selecting another song");
    check(collectionSnapshot["selectedTrack"].toObject()["id"] == "1" &&
              collectionSnapshot["previousTrackIdentity"] == "local:0",
          "the selection snapshot carries the outgoing track identity");
    connection->call("player.play", {{"track", queue[0]}, {"source", queue}});
    connection->call("player.loadQueue", {{"ids", QJsonArray{}}, {"known", queue}});
    check(waitFor([&] {
              connection->call("hello");
              const auto snapshot = connection->snapshot();
              return snapshot["queue"].toArray().size() == 3 && snapshot["index"].toInt(-1) == 0 &&
                     snapshot["current"].toObject()["id"] == "0";
          }),
          "queue load command preserves the playback service queue");
    const QJsonObject move{{"from", 2}, {"to", 1}, {"fromKey", "local:2"}, {"toKey", "local:1"}};
    const auto moved = connection->call("player.moveUpcoming", move);
    const auto reordered = connection->snapshot();
    check(moved["moved"].toBool() && reordered["queueLoading"] == false &&
              reordered["queue"].toArray().at(1).toObject()["id"] == "2" && reordered["index"] == 0 &&
              reordered["current"].toObject()["id"] == "0",
          "the service accepts an upcoming move without restarting the current track");
    const auto stale = connection->call("player.moveUpcoming", move);
    check(stale["moved"] == false && connection->snapshot()["queue"] == reordered["queue"],
          "a stale IPC move cannot reorder replacement rows");
    connection->call("player.moveUpcoming",
                     {{"from", 1}, {"to", 2}, {"fromKey", "local:2"}, {"toKey", "local:1"}});
    check(connection->snapshot()["queue"].toArray().at(1).toObject()["id"] == "1",
          "the service can restore the original order");
    const auto original = connection->snapshot()["queue"].toArray();
    connection->call("player.enqueue", {{"track", queue[0]}, {"next", true}});
    const auto repeated = connection->snapshot()["queue"].toArray();
    check(repeated.size() == 4 && repeated[0].toObject()["id"] == "0" &&
              repeated[1].toObject()["id"] == "0" && repeated[2].toObject()["id"] == "1",
          "play next can repeat the current track without losing the following rows");
    connection->call("player.remove", {{"index", 2}, {"trackKey", "local:2"}});
    check(connection->snapshot()["queue"] == repeated, "reject a stale removal after a duplicate is queued");
    connection->call("player.remove", {{"index", 1}, {"trackKey", "local:0"}});
    check(connection->snapshot()["queue"] == original &&
              connection->snapshot()["index"] == 0,
          "remove the repeated upcoming song without changing the current one");
    connection->call("player.mode", {{"value", "off"}});
    // 应用包自检校验服务的播放意图和 IPC，设备实际消耗由音频回归覆盖。
    check(waitFor([&] {
              connection->call("hello");
              return connection->snapshot()["state"].toObject()["requested"].toBool();
          }),
          "play request reaches the service before GUI starts");
    connection->call("player.pause", {{"paused", true}});
    check(waitFor([&] {
              connection->call("hello");
              return !connection->snapshot()["state"].toObject()["requested"].toBool();
          }),
          "pause reaches the playback service");
#if RHINE_REHEARSAL
    const auto repeat = [&](const QString &job, const QString &track = {}) {
        connection->call("player.analysisRepeat", {{"job", job}, {"track", track}});
    };
    repeat("late", "local:1");
    check(connection->snapshot()["mode"] == "off", "a late analysis cannot repeat another song");
    repeat("manual", "local:0");
    const auto held = connection->snapshot();
    check(held["mode"] == "one" && held["modeBeforeAnalysis"] == "off" &&
              !held["state"].toObject()["requested"].toBool(),
          "the playback service repeats the song without resuming a pause");
    repeat("stale");
    check(connection->snapshot()["mode"] == "one", "only the active job can release its repeat");
#endif
    connection->call("player.toggle");
    check(waitFor([&] {
              connection->call("hello");
              return connection->snapshot()["state"].toObject()["requested"].toBool();
          }),
          "resume reaches the playback service");
#if RHINE_REHEARSAL
    connection->call("player.next", {{"direction", 1}, {"ended", true}});
    check(connection->snapshot()["current"].toObject()["id"] == "0" &&
              connection->snapshot()["index"] == 0 && connection->snapshot()["mode"] == "one",
          "the service restarts the same recording at natural end during manual analysis");
    repeat("manual");
    check(connection->snapshot()["mode"] == "off" &&
              connection->snapshot()["modeBeforeAnalysis"].toString().isEmpty(),
          "the service restores the previous mode without moving the queue");
    repeat("explicit", "local:0");
    connection->call("player.mode", {{"value", "all"}});
    repeat("explicit");
    check(connection->snapshot()["mode"] == "all", "a user-selected mode wins over analysis cleanup");
    connection->call("player.mode", {{"value", "off"}});
    // 只给服务提交生成的静音 WAV。预混未就绪时绝不恢复原曲或接受过期票据。
    const auto session = directory.filePath(".rhine-rehearsal/sessions/session-0123456789abcdef0123456789abcdef");
    const auto vocals = session + "/vocals.wav";
    const auto noDrums = session + "/noDrums.wav";
    const auto manifest = session + "/manifest.json";
    const auto prepareMix = [&] {
        QFile file(manifest);
        return QDir().mkpath(session) && writeWave(vocals) && writeWave(noDrums) &&
               file.open(QIODevice::WriteOnly) &&
               file.write(R"({"version":1,"purpose":"continuous","cache":false,"durationMs":120000,
                               "startMs":0,"leadInMs":0,"model":"demucs"})") > 0;
    };
    check(prepareMix(), "prepare continuous mixes");
    const auto ticket = [&] { return connection->snapshot()["mixTicket"].toInteger(); };
    const auto provide = [&](qint64 number, const QString &path) {
        connection->call("player.provideContinuousMix", {{"ticket", number}, {"path", path}});
    };
    connection->call("player.continuousMix", {{"value", "vocals"}});
    repeat("continuous", "local:0");
    check(connection->snapshot()["mode"] == "off", "continuous mixes cannot acquire an analysis repeat");
    const auto firstTicket = ticket();
    check(firstTicket > 0 && connection->snapshot()["preparingPlayback"].toBool() &&
              !connection->snapshot()["state"].toObject()["playing"].toBool(),
          "switching during playback waits without playing the original");
    auto timed = queue[0].toObject();
    timed["duration"] = 120000;
    connection->call("player.play", {{"track", timed}, {"index", 0}});
    const auto secondTicket = ticket();
    check(secondTicket && secondTicket != firstTicket, "reselecting the song invalidates the previous mix");
    connection->call("player.pause", {{"paused", true}});
    connection->call("player.seek", {{"value", .25}});
    provide(secondTicket, vocals);
    check(ticket() == secondTicket, "a mix without a temporary marker is refused");
    QFile marker(session + "/.rhine-temporary");
    check(marker.open(QIODevice::WriteOnly), "create mix marker");
    marker.close();
    provide(firstTicket, vocals);
    provide(secondTicket, directory.filePath("silence.wav"));
    provide(secondTicket, noDrums);
    check(ticket() == secondTicket && !connection->snapshot()["preparingPlayback"].toBool() &&
              connection->snapshot()["state"].toObject()["position"].toDouble() == 30000,
          "rejected paths and stale tickets preserve pause and seek");
    connection->call("player.continuousMix", {{"value", "noDrums"}});
    const auto thirdTicket = ticket();
    check(thirdTicket && thirdTicket != secondTicket &&
              connection->snapshot()["state"].toObject()["position"].toDouble() == 30000,
          "changing mix preserves the requested seek");
    provide(thirdTicket, noDrums);
    const auto mixed = connection->snapshot();
    check(!ticket() && !mixed["loading"].toBool() && !mixed["failed"].toBool() &&
              !mixed["state"].toObject()["requested"].toBool() &&
              mixed["mixManifest"] == QFileInfo(manifest).canonicalFilePath() &&
              mixed["current"].toObject()["url"] == timed["url"] && mixed["continuousMix"] == "noDrums",
          "the service starts the authorized mix paused and retains the original song identity");
    connection->call("player.next", {{"direction", 1}, {"ended", true}});
    check(ticket() && connection->snapshot()["mixManifest"].toString().isEmpty() &&
              connection->snapshot()["current"].toObject()["id"] == "1" &&
              connection->snapshot()["continuousMix"] == "noDrums",
          "the next song also waits for the selected mix");
    connection->call("player.mode", {{"value", "shuffle"}});
    connection->call("player.continuousMix", {{"value", "vocals"}});
    check(!ticket() && connection->snapshot()["mode"] == "shuffle" &&
              connection->snapshot()["continuousMix"] == "off" && !connection->snapshot()["loading"].toBool(),
          "shuffle restores normal playback and rejects continuous mixes");
    connection->call("player.mode", {{"value", "off"}});
    connection->call("player.play", {{"track", queue[0]}, {"source", queue}});
    const auto holdMix = [&](PlaybackConnection &client) {
        client.call("host.setProvider", {{"provider", "local"}});
        client.call("player.mode", {{"value", "one"}});
        client.call("player.play", {{"track", queue[0]}, {"source", queue}});
        client.call("player.pause", {{"paused", true}});
        client.call("player.continuousMix", {{"value", "vocals"}});
        const auto pending = client.snapshot()["mixTicket"].toInteger();
        client.call("player.provideContinuousMix", {{"ticket", pending}, {"path", vocals}});
        return pending && !client.snapshot()["mixTicket"].toInteger() &&
               client.snapshot()["mixManifest"] == QFileInfo(manifest).canonicalFilePath();
    };
    check(holdMix(*connection), "service holds a paused WAV across GUI attachment");
#endif
    auto launchGui = [&](QProcess &process, const QStringList &extra) {
        auto environment = QProcessEnvironment::systemEnvironment();
#if RHINE_REHEARSAL
        environment.insert("USERPROFILE", directory.path());
        environment.insert("HOME", directory.path());
#endif
        environment.insert("RHINE_RESOURCES", resources);
#ifdef Q_OS_MACOS
        // 测试控制器保持辅助身份，正常 GUI 仍沿用用户启动时的应用身份。
        environment.remove("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM");
#endif
        // 无显示服务器的默认测试不需要图形设备；真实 Metal 验收另外运行。
        if (environment.value("QT_QPA_PLATFORM") == "offscreen") {
            environment.insert("QT_QUICK_BACKEND", "software");
        }
        process.setProcessEnvironment(environment);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(gui, QStringList{"--playback-gui-test", directory.path()} + extra);
    };
    QProcess panel;
    launchGui(panel, {});
    QByteArray panelLog;
    const bool panelReady =
        panel.waitForStarted() && waitFor([&] {
            panelLog += panel.readAll();
            return panelLog.contains("PLAYBACK_GUI_READY") || panel.state() == QProcess::NotRunning;
        }) &&
        panelLog.contains("PLAYBACK_GUI_READY");
    check(panelReady, "real persistent GUI starts");
    if (!panelReady) {
        panelLog += panel.readAll();
        qCritical() << "GUI process state:" << panel.state() << "exit status:" << panel.exitStatus()
                    << "exit code:" << panel.exitCode() << "error:" << panel.errorString();
        qCritical().noquote() << panelLog;
    }
    check(waitFor([&] {
              connection->call("hello");
              return connection->snapshot()["interfaceConnected"].toBool() &&
                     connection->snapshot()["interfacePid"].toInteger() == panel.processId();
          }),
          "GUI attaches to the playback service");
    // 服务生命周期与界面绑定：界面进程结束（含崩溃）就必须停止播放并退出。
    panel.kill();
    panel.waitForFinished();
    check(service.waitForFinished(10000) && service.exitCode() == 0,
          "playback service exits with the GUI process");
#if RHINE_REHEARSAL
    check(!QDir(session).exists(), "service cleanup releases the WAV before removing its session");
#endif
    if (service.state() != QProcess::NotRunning) {
        service.kill();
        service.waitForFinished();
    }
    // 分别验证显式退出与真实关窗，服务都应随 GUI 断连结束。
    for (const auto &action :
         {QStringLiteral("--playback-test-quit"), QStringLiteral("--playback-test-close")}) {
        service.start(executable,
                      {"--resources", resources, "--gui", gui, "--offline-test", directory.path()});
        check(service.waitForStarted(), "playback service restarts");
        PlaybackConnection probe;
        check(waitFor([&] { return probe.connectToService(endpoint, 50); }),
              "restarted playback service accepts connections");
        QProcess exitInterface;
        launchGui(exitInterface, {action});
        const bool exited = exitInterface.waitForStarted() && exitInterface.waitForFinished(10000) &&
                            exitInterface.exitCode() == 0;
        check(exited, "quit and window close exit the interface");
        if (!exited) {
            qCritical() << action << exitInterface.readAll();
        }
        if (exitInterface.state() != QProcess::NotRunning) {
            exitInterface.kill();
            exitInterface.waitForFinished();
        }
        check(service.waitForFinished(10000) && service.exitCode() == 0,
              "quit and window close stop helper and playback");
        if (service.state() != QProcess::NotRunning) {
            service.kill();
            service.waitForFinished();
        }
    }
#ifdef Q_OS_WIN
    service.start(executable, {"--resources", resources, "--gui", gui, "--offline-test", directory.path()});
    check(service.waitForStarted(), "playback service starts for recovery");
    PlaybackConnection recovered;
    check(waitFor([&] { return recovered.connectToService(endpoint, 50); }), "recovery fixture listens");
    QProcess recoveringInterface;
    launchGui(recoveringInterface, {});
    check(recoveringInterface.waitForStarted(), "recovery fixture GUI starts");
    const auto guiPid = recoveringInterface.processId();
    const auto oldServicePid = service.processId();
    check(waitFor([&] {
              const auto snapshot = recovered.snapshot();
              return snapshot["interfaceReady"].toBool() && snapshot["interfacePid"].toInteger() == guiPid;
          }),
          "GUI is ready before its helper crashes");
    service.kill();
    check(service.waitForFinished(), "old helper exits unexpectedly");
    check(waitFor([&] {
              if (!recovered.isConnected() && !recovered.connectToService(endpoint, 50)) {
                  return false;
              }
              const auto snapshot = recovered.snapshot();
              return snapshot["servicePid"].toInteger() != oldServicePid &&
                     snapshot["interfaceReady"].toBool() && snapshot["interfacePid"].toInteger() == guiPid;
          }),
          "same GUI reattaches and becomes ready on a new helper");
    recovered.call("quit");
    check(recoveringInterface.waitForFinished(10000) && recoveringInterface.exitCode() == 0,
          "explicit service quit still closes the recovered GUI");
    if (recoveringInterface.state() != QProcess::NotRunning) {
        recoveringInterface.kill();
        recoveringInterface.waitForFinished();
    }
    check(waitFor([&] { return !recovered.isConnected(); }), "replacement helper exits after quit");
#endif

#if RHINE_REHEARSAL
    // 独立服务启动前写入离线缓存，测试进程随即交还索引的单写入锁。
    QString cachedPath;
    {
        auto cache = std::make_shared<AudioCacheStore>(directory.filePath("data/cache/audio"));
        if (!cache->open()) {
            return false;
        }
        const auto staging = cache->allocateStagingPath("rehearsal");
        AudioCacheMeta meta;
        meta.provider = "siren";
        meta.trackId = "cached";
        meta.quality = "standard";
        if (!writeWave(staging)) {
            return false;
        }
        const auto entry = cache->commitStaging(staging, "wav", meta);
        if (!entry) {
            return false;
        }
        cachedPath = entry->blobPath;
    }
#endif
    // 文件关联只请求主窗口显示安装确认。服务应保留尚未就绪的窗口请求并过滤无效路径。
    service.start(executable, {"--resources", resources, "--gui", gui, "--offline-test", directory.path()});
    check(service.waitForStarted(), "playback service starts for file association");
    PlaybackConnection packageReceiver;
    PlaybackConnection secondLaunch;
    check(waitFor([&] { return packageReceiver.connectToService(endpoint, 50); }) &&
              secondLaunch.connectToService(endpoint, 1000),
          "plugin package launchers connect to the playback service");
#ifdef Q_OS_LINUX
    bool earlyRestart = false;
    QObject::connect(&packageReceiver, &PlaybackConnection::restartRequested, &packageReceiver,
                     [&] { earlyRestart = true; });
#endif
    QStringList openedPackages;
    QObject::connect(&packageReceiver, &PlaybackConnection::pluginPackageOpened, &packageReceiver,
                     [&](const QString &path) { openedPackages.append(path); });
    const auto coldPackage = directory.path() + "/Cold plugin.rhineplugin";
    const auto beforeReady = directory.path() + "/Early second launch.rhineplugin";
    const auto warmPackage = directory.path() + "/Warm plugin.RHINEPLUGIN";
    const auto attached =
        packageReceiver.call("attach", {{"pid", 100}, {"pluginPackages", QJsonArray{coldPackage}}});
    check(!attached["existing"].toBool() && packageReceiver.error().isEmpty(),
          "cold package launch owns the interface");
    const auto early = secondLaunch.call("attach", {{"pid", 101}, {"pluginPackages", QJsonArray{beforeReady}}});
    check(early["existing"].toBool() && secondLaunch.error().isEmpty(),
          "second launch keeps the existing interface");
    packageReceiver.call("hello");
    check(openedPackages.isEmpty(), "package paths wait for the window to become ready");
    packageReceiver.call("interface.ready");
    check(openedPackages == QStringList{coldPackage, beforeReady},
          "ready window receives both pending package paths in order");
#ifdef Q_OS_LINUX
    check(!earlyRestart && !early["restarted"].toBool(),
          "second attach does not restart a GUI that becomes ready within the grace period");
#endif
    secondLaunch.call("attach", {{"pid", 101}, {"pluginPackages", QJsonArray{"relative.rhineplugin"}}});
    check(!secondLaunch.error().isEmpty(), "file association rejects a relative IPC path");

    QProcess packageLauncher;
    launchGui(packageLauncher, {"--import-plugin", warmPackage, warmPackage});
    const bool forwarded = packageLauncher.waitForStarted() && packageLauncher.waitForFinished(10000) &&
                           packageLauncher.exitCode() == 0;
    check(forwarded, "real second invocation hands a package path to the active interface and exits");
    if (!forwarded) {
        qCritical() << packageLauncher.readAll();
        if (packageLauncher.state() != QProcess::NotRunning) {
            packageLauncher.kill();
            packageLauncher.waitForFinished();
        }
    }
    packageReceiver.call("hello");
    check(openedPackages == QStringList{coldPackage, beforeReady, warmPackage},
          "warm package launch forwards one path to the ready window");
#if RHINE_REHEARSAL
    const QJsonObject cached{{"kind", "song"}, {"provider", "siren"}, {"id", "cached"}, {"title", "Cached"}};
    auto first = cached;
    first["id"] = "current";
    packageReceiver.call("host.setProvider", {{"provider", "siren"}});
    packageReceiver.call("player.mode", {{"value", "off"}});
    packageReceiver.call("player.continuousMix", {{"value", "vocals"}});
    packageReceiver.call("player.play", {{"track", first}, {"source", QJsonArray{first, cached}}});
    const auto acquire = QStringLiteral("audioCache.acquireRehearsal");
    const auto release = QStringLiteral("audioCache.releaseRehearsal");
    QJsonObject query{{"provider", "siren"}, {"trackId", "cached"}, {"quality", "auto"}, {"epoch", -1}};
    check(packageReceiver.call(acquire, query).isEmpty(), "the service rejects a stale account epoch");
    query["epoch"] = packageReceiver.snapshot()["accountEpoch"];
    const auto unauthorized = secondLaunch.call(acquire, query);
    check(unauthorized["path"].toString().isEmpty() && unauthorized["lease"].toString().isEmpty() &&
              !secondLaunch.error().isEmpty(),
          "only the attached GUI can borrow a cache entry");
    const auto ahead = packageReceiver.call(acquire, query);
    packageReceiver.call("player.play", {{"track", cached}, {"index", 1}});
    const auto current = packageReceiver.call(acquire, query);
    check(ahead["path"] == cachedPath && current["path"] == cachedPath &&
              !ahead["lease"].toString().isEmpty() && ahead["lease"] != current["lease"],
          "prefetch and current song use independent references to the complete cached audio");
    packageReceiver.call("audioCache.clear");
    packageReceiver.call(release, {{"lease", ahead["lease"]}});
    check(QFileInfo::exists(cachedPath) && packageReceiver.call(acquire, query).isEmpty(),
          "cache clear drops the index while keeping borrowed audio readable");
    packageReceiver.call(release, {{"lease", current["lease"]}});
    check(!QFileInfo::exists(cachedPath), "releasing the last analysis reference completes cache deletion");
#endif
    packageReceiver.call("quit");
    check(service.waitForFinished(10000) && service.exitCode() == 0,
          "file association test releases the playback service");
    if (service.state() != QProcess::NotRunning) {
        service.kill();
        service.waitForFinished();
    }
#ifdef Q_OS_LINUX
    service.start(executable, {"--resources", resources, "--gui", gui, "--offline-test", directory.path()});
    check(service.waitForStarted(), "playback service starts for late interface readiness");
    auto slowInterface = std::make_unique<PlaybackConnection>();
    PlaybackConnection requester;
    check(waitFor([&] { return requester.connectToService(endpoint, 50); }) &&
              slowInterface->connectToService(endpoint, 1000),
          "both interface clients can reach the service");
    bool restartRequested = false;
    QObject::connect(slowInterface.get(), &PlaybackConnection::restartRequested, slowInterface.get(),
                     [&] { restartRequested = true; });
    slowInterface->call("attach", {{"pid", 102}});
#if RHINE_REHEARSAL
    check(prepareMix() && marker.open(QIODevice::WriteOnly), "prepare a fresh restart session");
    marker.close();
    check(holdMix(*slowInterface), "old GUI selects a continuous mix");
#endif
    requester.call("attach", {{"pid", 103}});
    check(waitFor([&] { return restartRequested; }), "startup deadline requests one interface restart");
    slowInterface->call("interface.ready");
    requester.call("hello");
    check(!requester.snapshot()["interfaceReady"].toBool(),
          "late ready must not revive a GUI that already received restart");
    slowInterface.reset();
    check(waitFor([&] {
              requester.call("hello");
              return requester.snapshot()["interfaceReady"].toBool() &&
                     requester.snapshot()["interfacePid"].toInteger() != 102;
          }),
          "the service launches a replacement GUI after the old connection closes");
#if RHINE_REHEARSAL
    check(QFileInfo(vocals).exists() &&
              requester.snapshot()["mixManifest"] == QFileInfo(manifest).canonicalFilePath(),
          "the new interface receives the active mix across a restart");
    requester.call("player.continuousMix", {{"value", "noDrums"}});
    check(waitFor([&] {
              requester.call("hello");
              return !requester.snapshot()["mixTicket"].toInteger() &&
                     requester.snapshot()["continuousMix"] == "noDrums";
          }),
          "the replacement GUI switches presets without reanalysis");
#endif
    requester.call("quit");
    check(service.waitForFinished(10000) && service.exitCode() == 0,
          "explicit quit stops the service after interface replacement");
#if RHINE_REHEARSAL
    check(!QDir(session).exists(), "restart session is deleted only when playback shuts down");
#endif
    if (service.state() != QProcess::NotRunning) {
        service.kill();
        service.waitForFinished();
    }
#endif
    if (!ok) {
        qCritical().noquote() << service.readAll();
        qCritical().noquote() << panelLog;
    }
    qInfo() << "Independent playback service and persistent window:" << ok;
    return ok;
}
