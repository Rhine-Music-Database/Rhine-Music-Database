#include "AppStorage.h"
#include "MusicPlayer.h"
#include "PlaybackSourcePolicy.h"
#include "ProviderRegistry.h"
#include "MvController.h"
#include "RehearsalController.h"
#include "storage/AudioCacheStore.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QDrag>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QLocalServer>
#include <QMediaDevices>
#include <QMimeData>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <QWindow>
#include <cmath>
#include <cstdio>
#ifdef Q_OS_MACOS
#include <CoreFoundation/CFRunLoop.h>
#endif

struct RehearsalTestSource {
    static bool startInstaller(RehearsalEngine &engine) {
        if (!engine.prepare()) {
            return false;
        }
        engine.m_installing = true;
        engine.installRuntime(QCoreApplication::applicationFilePath(), "3.12");
        return true;
    }
    static bool exporting(const RehearsalController &room) {
        return room.m_exporting;
    }
    // Exercise the real source and MIME data without entering the native drag loop.
    static bool drag(RehearsalController &room, const QString &id,
                     std::function<Qt::DropAction(QDrag *)> drop = {}) {
        bool started = false;
        room.startTrackDrag(id, [&](QDrag *drag) {
            started = true;
            const auto action = drop ? drop(drag) : Qt::IgnoreAction;
            delete drag;
            return action;
        });
        return started;
    }
    static QString preview(const RehearsalController &room) {
        return QFileInfo(room.m_manifest).dir().filePath("listen.html");
    }
};

namespace {
bool waitUntil(std::function<bool()> done, int timeout = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeout) {
        if (done()) {
            return true;
        }
        QCoreApplication::processEvents();
#ifdef Q_OS_MACOS
        // Keep the offscreen geometry checks while also servicing AVPlayer's
        // load and seek callbacks on the native main run loop.
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, false);
#else
        QThread::msleep(5);
#endif
    }
    return done();
}
bool createSong(QString path) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    constexpr int length = 44100 * 4 * 3;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + length);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(2) << quint32(44100) << quint32(176400) << quint16(4)
        << quint16(16);
    out.writeRawData("data", 4);
    out << quint32(length);
    for (int i = 0; i < length / 4; ++i) {
        const qint16 x = qint16(5000 * std::sin(2 * 3.14159265359 * (i < 44100 ? 330 : 440) * i / 44100));
        out << x << x;
    }
    return out.status() == QDataStream::Ok;
}

bool checkLocalInstaller(const QString &file, bool install) {
    qunsetenv("RHINE_ANALYSIS_PYTHON");
    qunsetenv("DESKPET_ANALYSIS_PYTHON");
    RehearsalEngine engine;
    QJsonObject result;
    QObject::connect(&engine, &RehearsalEngine::event, &engine, [&](const QJsonObject &message) {
        if (message["type"] != "analysis.progress") {
            result = message;
        }
    });
    if (engine.installed()) {
        return false;
    }
    engine.submit({{"type", "analysis.start"},
                   {"job", "auto"},
                   {"path", file},
                   {"options", QJsonObject{{"purpose", "band"}, {"cache", false}}}});
    if (!waitUntil([&] { return result.value("job") == "auto"; }) || engine.approvalRequired() ||
        engine.installing() || result.value("type") != "analysis.error") {
        return false;
    }
    const QJsonObject request{
        {"type", "analysis.start"},
        {"job", "manual"},
        {"path", file},
        {"options", QJsonObject{{"mode", "mix"}, {"cache", false}, {"purpose", "continuous"}}}};
    engine.submit(request);
    if (!waitUntil([&] { return engine.approvalRequired(); })) {
        return false;
    }
    engine.decline();
    if (engine.approvalRequired() || !result.value("cancelled").toBool()) {
        return false;
    }
    result = {};
    engine.submit(request);
    if (!waitUntil([&] { return engine.approvalRequired(); })) {
        return false;
    }
    if (!install) {
        qputenv("POLYTRACK_OFFLINE", "1");
    }
    engine.install();
    if (!waitUntil([&] { return !result.isEmpty(); }, install ? 300000 : 3000)) {
        qWarning() << engine.status();
        return false;
    }
    if (install) {
        qInfo() << "Fresh environment" << engine.installed() << result;
        return engine.installed() && result.value("type") == "analysis.ready";
    }
    return !engine.installing() && !engine.installed() && result.value("type") == "analysis.error";
}
} // namespace

int main(int argc, char **argv) {
    // Stand in for uv. A failed junction must be retried using only the managed installation.
    if (argc > 2 && QString::fromLocal8Bit(argv[1]) == "--no-config") {
        fprintf(stderr, "error: Failed to create Python minor version link directory\n");
        return 1;
    }
    if (argc > 2 && QString::fromLocal8Bit(argv[1]) == "--no-python-downloads") {
        QCoreApplication child(argc, argv);
        return child.arguments().contains("--managed-python") ? 0 : 2;
    }
    QTemporaryDir temp;
    const bool live = argc > 2 && QString::fromLocal8Bit(argv[2]) == "--live-engine";
    if (!temp.isValid()) {
        return 1;
    }
    // Both the simulated and live engine must use their own socket namespace
    // and session directory. Supply the live interpreter and model paths explicitly.
    qputenv("USERPROFILE", temp.path().toUtf8());
    qputenv("HOME", temp.path().toUtf8());
    QGuiApplication application(argc, argv);
    if (!AppStorage::initializePortable(temp.path()).isEmpty()) {
        fprintf(stderr, "portable directory setup failed\n");
        return 1;
    }
    Host host(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString(), true);
    MusicApi api(&host);
    MusicPlayer player(&host, &api);
    MvController mv(&host, &player);
    const auto wave = temp.filePath("音频.wav");
    if (!createSong(wave)) {
        return 1;
    }
    // Network access is explicitly opt-in. Both variants use a disposable home.
    if (argc > 2 && QString::fromLocal8Bit(argv[2]) == "--fresh-engine") {
        return checkLocalInstaller(wave, true) ? 0 : 1;
    }
    if (!live) {
        RehearsalEngine engine;
        qputenv("RHINE_ANALYSIS_PYTHON", QCoreApplication::applicationFilePath().toUtf8());
        if (!RehearsalTestSource::startInstaller(engine) ||
            !waitUntil([&] { return !engine.installing(); }) || !engine.status().isEmpty()) {
            qWarning() << "Managed Python retry failed" << engine.status();
            return 1;
        }
    }
    if (!live && !checkLocalInstaller(wave, false)) {
        qWarning() << "Unexpected installer state";
        return 1;
    }
    player.current = {{"provider", "local"},
                      {"id", temp.path()},
                      {"kind", "song"},
                      {"title", "Rehearsal"},
                      {"url", QUrl::fromLocalFile(wave).toString()}};
    player.state = {{"position", 850.}, {"duration", 3000.}, {"playing", false}};
    QJsonObject first{{"startMs", 500},
                      {"endMs", 1400},
                      {"text", "第一句"},
                      {"words", QJsonArray{QJsonObject{{"startMs", 550}, {"text", "第一"}}}}};
    QJsonObject second{{"startMs", 1600}, {"endMs", 2350}, {"text", "第二句"}};
    player.lyrics.applyPlaybackSnapshot(
        {{"document", QJsonObject{{"lines", QJsonArray{first, second}}, {"offsetMs", 100}}},
         {"offsetMs", 50},
         {"globalOffsetMs", 20}});
    QLocalServer server;
    const auto hash = QCryptographicHash::hash(temp.path().toUtf8(), QCryptographicHash::Sha256);
    const auto endpoint = "rhine-pet-v1-" + hash.toHex().left(16);
    if (!live && !server.listen(endpoint)) {
        return 1;
    }
    QList<QJsonObject> analyses, notifications;
    bool privateDataSent = false;
    QLocalSocket *socket = nullptr;
    {
        RehearsalController firstVisit(&host, &player, &mv);
        if (firstVisit.termsAccepted()) {
            return 1;
        }
        firstVisit.setTermsAccepted(true);
    }
    RehearsalController room(&host, &player, &mv);
    if (!room.termsAccepted()) {
        return 1;
    }
    if (!live) {
        room.engine()->setTestHandler([&](QJsonObject request) { analyses.append(request); });
    } else {
        QObject::connect(room.engine(), &RehearsalEngine::event, &room, [](const QJsonObject &event) {
            if (event["type"] != "analysis.ready") {
                return;
            }
            QFile manifest(event["manifest"].toString());
            if (manifest.open(QIODevice::ReadOnly)) {
                const auto data = QJsonDocument::fromJson(manifest.readAll()).object();
                fprintf(stderr, "Engine %s %s %s %.0f ms\n", qUtf8Printable(data["purpose"].toString("mix")),
                        qUtf8Printable(data["model"].toString()),
                        qUtf8Printable(data["backendLabel"].toString()), data["durationMs"].toDouble());
            }
        });
    }
    const auto writeBand = [&](QJsonObject message) {
        message["v"] = 1;
        socket->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    };
    const auto reply = [&](const QJsonObject &event) {
        if (event["type"] == "band.settings") {
            writeBand(event);
            return;
        }
        QTimer::singleShot(0, &room, [&, event] { emit room.engine()->event(event); });
    };
    const auto handshake = [&](bool automatic) {
        if (!waitUntil([&] { return server.hasPendingConnections(); })) {
            return false;
        }
        socket = server.nextPendingConnection();
        if (!waitUntil([&] { return socket->canReadLine(); })) {
            return false;
        }
        const auto hello = QJsonDocument::fromJson(socket->readLine()).object();
        if (hello["type"] != "hello" || hello["automatic"].toBool() != automatic ||
            !hello["bandOnly"].toBool()) {
            return false;
        }
        notifications.clear();
        QObject::connect(socket, &QLocalSocket::readyRead, &room, [&, peer = socket] {
            while (peer->canReadLine()) {
                const auto message = QJsonDocument::fromJson(peer->readLine()).object();
                if ((message["type"] != "mix.changed" && message["type"] != "playback.sync") ||
                    message.contains("path") || message.contains("manifest") || message.contains("options") ||
                    message.contains("lyrics") || message.contains("title")) {
                    privateDataSent = true;
                }
                notifications.append(message);
            }
        });
        writeBand({{"type", "hello"}, {"bandOnly", true}, {"autoBand", automatic}});
        return waitUntil([&] { return room.connected(); });
    };
    const auto request = [&](const QString &type, bool automatic = false) {
        auto &messages = type.startsWith("analysis.") ? analyses : notifications;
        QJsonObject command;
        waitUntil([&] {
            while (!messages.isEmpty()) {
                const auto message = messages.takeFirst();
                if (message["type"] == type &&
                    (!automatic || type != "mix.changed" || message["automatic"].toBool())) {
                    command = message;
                    return true;
                }
            }
            return false;
        });
        return command;
    };
    // A periodic update can outlive a transport change or even its analysis job.
    // Match the session before checking which parts are active in its snapshot.
    const auto waitForBandSync = [&](const QJsonObject &session, bool waitForActivity = false) {
        const auto job = session["job"].toString();
        if (job.isEmpty()) {
            qWarning() << "Missing automatic band job ID";
            return QJsonObject{};
        }
        const bool playing = player.state["playing"].toBool();
        const bool muted = player.state["volume"].toDouble(1.) <= 0;
        const auto position = player.state.value("position");
        QJsonObject sync;
        const bool found = waitUntil([&] {
            while (!notifications.isEmpty()) {
                sync = notifications.takeFirst();
                if (sync["type"] == "playback.sync" && sync["job"] == job &&
                    sync["playing"] == playing && sync["muted"] == muted && sync["positionMs"] == position &&
                    sync["active"].isArray() && (!waitForActivity || !sync["active"].toArray().isEmpty())) {
                    return true;
                }
            }
            return false;
        });
        if (!found) {
            qWarning() << "Missing band sync" << job << playing << muted << position << "last message" << sync;
            return QJsonObject{};
        }
        return sync;
    };
    auto check = [&](bool ok, const char *message) {
        if (!ok) {
            qCritical() << message << room.property("status") << room.queueStatus() << room.audio()->error();
            fprintf(stderr, "Rehearsal check failed %s - %s - %s\n", message,
                    qUtf8Printable(room.property("status").toString()),
                    qUtf8Printable(room.audio()->error()));
        }
        return ok;
    };
    room.resize(true);
    room.open();
    if (!check(!room.property("opened").toBool(), "portrait guard")) {
        return 1;
    }
    room.resize(false);
    if (!live) {
        // Passive discovery is opt-in, and a rejected probe cannot become
        // a timer which repeatedly displaces the active player.
        player.state["playing"] = true;
        emit player.changed();
        if (!check(!waitUntil([&] { return server.hasPendingConnections(); }, 100),
                   "ordinary playback without auto-band makes no connection")) {
            return 1;
        }
        QFile marker(temp.filePath(".rhine-rehearsal/auto-band"));
        if (!QDir().mkpath(QFileInfo(marker).absolutePath()) || !marker.open(QIODevice::WriteOnly)) {
            return 1;
        }
        marker.write("1\n");
        marker.close();
        if (!check(waitUntil([&] { return server.hasPendingConnections(); }), "discover auto-band marker")) {
            return 1;
        }
        auto probe = server.nextPendingConnection();
        if (!check(waitUntil([&] { return probe->canReadLine(); }) &&
                       QJsonDocument::fromJson(probe->readLine()).object()["automatic"].toBool(),
                   "passive hello")) {
            return 1;
        }
        probe->write("{\"v\":1,\"type\":\"hello\",\"continuous\":true,\"autoBand\":true}\n");
        if (!check(waitUntil([&] { return probe->state() == QLocalSocket::UnconnectedState; }) &&
                       !room.connected() && analyses.isEmpty() &&
                       !waitUntil([&] { return server.hasPendingConnections(); }, 600),
                   "legacy service cannot trigger analysis or repeated passive connections")) {
            return 1;
        }
        server.close();
        player.state["playing"] = false;
        emit player.changed();
    }
    room.setBand(false);
    room.open();
    room.setTermsAccepted(false);
    room.analyze({{"mode", "mix"}});
    room.setQueueMix("vocals");
    if (!check(analyses.isEmpty() && !room.property("busy").toBool() && room.queueMix() == "off" &&
                   !AppStorage::settings().value("rehearsal/termsAccepted").toBool(),
               "unchecking terms prevents single and continuous analysis")) {
        return 1;
    }
    room.setTermsAccepted(true);
    if (!live && !check(room.property("status").toString().isEmpty(), "no cache is a clean first open")) {
        return 1;
    }
    room.analyze({{"mode", "mix"}, {"start", .25}, {"duration", 2.25}, {"device", "cpu"}});
    if (!check(player.mode == "one" && player.sessionState()["mode"] == "all" && !player.playIntent(),
               "manual analysis repeats only in the live session and does not resume a pause")) {
        return 1;
    }
    if (!live) {
        const auto local = request("analysis.start");
        if (!check(!room.connected() && !room.band() && local["path"] == wave &&
                       local["options"].toObject()["model"] == "demucs" &&
                       local["options"].toObject()["device"] == "cpu" &&
                       local["lyrics"].toObject()["offsetMs"] == 50,
                   "local analysis receives audio and lyrics with no desktop service")) {
            return 1;
        }
        const auto base = temp.filePath(".rhine-rehearsal/sessions/test");
        QFile part(base + "/parts/piano_high.mid");
        if (!QDir().mkpath(base + "/audio") || !QDir().mkpath(base + "/parts") ||
            !QFile::copy(wave, base + "/original.wav") || !QFile::copy(wave, base + "/audio/voice_1.wav") ||
            !part.open(QIODevice::WriteOnly)) {
            return 1;
        }
        part.write(QByteArray::fromHex("4d546864000000060000000101e04d54726b0000000400ff2f00"));
        part.close();
        QFile manifest(base + "/manifest.json");
        if (!manifest.open(QIODevice::WriteOnly)) {
            return 1;
        }
        manifest.write(R"({"version":1,"startMs":250,"durationMs":2250,"bpm":120,"cache":true,
            "chords":[{"startMs":0,"endMs":120,"bar":0,"label":"N.C.","confidence":0},
                      {"startMs":120,"endMs":2120,"bar":1,"label":"Dm7","confidence":0.73},
                      {"startMs":400,"endMs":2200,"bar":1,"label":"overlap"},
                      {"startMs":2120,"endMs":4000,"bar":2,"label":"past-end"}],
            "original":"original.wav","leadId":"voice_1","vocalState":"vocals","tracks":[
                {"id":"voice_1","audio":"audio/voice_1.wav","label":"V1"},
                {"id":"voice_2","audio":"original.wav","label":"V2"},
                {"id":"piano","group":true,"audio":"original.wav","label":"P"},
                {"id":"piano_high","parentId":"piano","midi":"original.wav","notes":[[65,0,1,88]]}]})");
        manifest.close();
        reply({{"type", "analysis.ready"}, {"job", "stale"}, {"manifest", manifest.fileName()}});
        reply({{"type", "analysis.ready"}, {"job", local["job"]}, {"manifest", manifest.fileName()}});
    }
    if (!check(waitUntil([&] { return room.ready() || !room.property("busy").toBool(); }, 90000) &&
                   room.ready() && player.mode == "all" && !room.audio()->playing(),
               "loading a finished mix restores the previous playback mode and pause")) {
        return 1;
    }
    const auto lines = room.property("lines").toList();
    if (!check(lines.size() == 2 && lines.first().toMap()["startMs"].toDouble() == 350 &&
                   lines.first().toMap()["words"].toList().first().toMap()["startMs"].toDouble() == 400,
               "lyrics offset applied once")) {
        return 1;
    }
    if (!live) {
        const auto chords = room.property("chords").toList();
        if (!check(chords.size() == 2 && chords[1].toMap()["label"] == "Dm7" &&
                       chords[1].toMap()["startMs"] == 120 && chords[0].toMap()["bar"] == 0,
                   "valid chord spans stay on the excerpt clock")) {
            return 1;
        }
        if (!check(!AppStorage::settings().value("rehearsal/band", true).toBool() && server.listen(endpoint),
                   "portable band preference")) {
            return 1;
        }
        const auto oldVolume = room.audio()->volume();
        room.audio()->setVolume(0.);
        room.setBand(true);
        if (!check(handshake(false), "manual opt-in connects to a running notification service")) {
            return 1;
        }
        const auto manual = request("mix.changed");
        const auto pausedSync = request("playback.sync");
        if (!check(manual["enabled"].toBool() && !manual["tracks"].toArray().isEmpty() &&
                       pausedSync["bpm"] == 120 && pausedSync["beat0Ms"] == 250 &&
                       !pausedSync["playing"].toBool(true) && pausedSync["muted"].toBool() &&
                       pausedSync["active"].isArray() && pausedSync["active"].toArray().isEmpty(),
                   "manual pause sends empty real-time activity")) {
            return 1;
        }
        room.audio()->setVolume(oldVolume);
        writeBand({{"type", "mix.request"}, {"action", "solo"}, {"job", manual["job"]}, {"id", "piano"}});
        if (!check(!waitUntil([&] { return room.tracks()[2].toMap()["solo"].toBool(); }, 100),
                   "a legacy shortcut cannot change the mix")) {
            return 1;
        }
        room.track("piano_high", "solo");
        room.track("piano", "source");
        if (!check(!room.tracks()[3].toMap()["solo"].toBool(), "return to group recording")) {
            return 1;
        }
        room.track("piano_high", "solo");
        room.source("stems");
        if (!check(!room.tracks()[3].toMap()["solo"].toBool(), "return to stems")) {
            return 1;
        }
        room.track("voice_2", "sing");
        if (!check(room.karaoke() && !room.guide() && room.harmony() &&
                       room.property("leadId").toString() == "voice_2",
                   "sing harmony")) {
            return 1;
        }
    }
    room.selection(2100, 500, true);
    room.audio()->seek(1700);
    room.resize(true);
    room.resize(false);
    if (!check(room.property("looping").toBool() && room.property("aMs").toDouble() == 500 &&
                   mv.position() == 1700 && room.property("lineIndex").toInt() == 1,
               "loop, resize, MV clock")) {
        return 1;
    }
    room.close();
    room.open();
    if (!check(room.ready() && room.tracks().size() >= 2, "offline session restore")) {
        return 1;
    }
    fprintf(stderr, "Rehearsal ready, tracks %d\n", int(room.tracks().size()));
    if (!live) {
        QTemporaryDir destination;
        const auto folder = QUrl::fromLocalFile(destination.path());
        const QDir output(destination.path());
        const auto files = [&] {
            return output.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        };
        const auto save = [&](const QString &id, bool midi) {
            room.exportTrack(folder, id, midi);
            return RehearsalTestSource::exporting(room) && !room.canExport() &&
                   waitUntil([&] { return room.canExport(); });
        };
        if (!check(destination.isValid() && room.canExport(), "local sessions allow track export")) {
            return 1;
        }
        QWindow window;
        room.setPlayerWindow(&window);
        if (!check(!RehearsalTestSource::drag(room, "../original") &&
                       !RehearsalTestSource::drag(room, "piano_high") &&
                       !RehearsalTestSource::drag(room, "voice_2"),
                   "reject traversal, MIDI-only lanes and missing WAV files before dragging")) {
            return 1;
        }
        const auto dragPath = [&](Qt::DropAction action) {
            QString path;
            RehearsalTestSource::drag(room, "voice_1", [&](QDrag *drag) {
                const auto urls = drag->mimeData()->urls();
                if (drag->source() == &window && urls.size() == 1 && urls.first().isLocalFile() &&
                    !RehearsalTestSource::drag(room, "voice_1")) {
                    path = urls.first().toLocalFile();
                }
                return action;
            });
            return path;
        };
        const auto cancelled = dragPath(Qt::IgnoreAction);
        if (!check(!cancelled.isEmpty() && waitUntil([&] { return !QFileInfo::exists(cancelled); }),
                   "cancelled drags remove their private copy")) {
            return 1;
        }
        QFile dropped(dragPath(Qt::CopyAction));
        QFile cached(temp.filePath(".rhine-rehearsal/sessions/test/audio/voice_1.wav"));
        if (!check(QFileInfo(dropped).fileName() == "Rehearsal-voice_1.wav" &&
                       QFileInfo(dropped).canonicalFilePath() != QFileInfo(cached).canonicalFilePath() &&
                       dropped.open(QIODevice::ReadOnly) && cached.open(QIODevice::ReadOnly) &&
                       dropped.readAll() == cached.readAll(),
                   "a drop exposes one complete, independently named local WAV after the drag returns")) {
            return 1;
        }
        dropped.close();
        cached.close();
        if (!check(dropped.open(QIODevice::WriteOnly) && dropped.write("edit") == 4 &&
                       cached.size() == QFileInfo(wave).size(),
                   "editing the dropped file cannot modify cached audio")) {
            return 1;
        }
        dropped.close();
        room.setPlayerWindow(nullptr);
        room.exportTrack(folder, "../original", false);
        room.exportTrack(folder, "piano", true);
        room.exportTrack(folder, "piano_high", false);
        if (!check(!RehearsalTestSource::exporting(room) && files().isEmpty(),
                   "reject traversal, group MIDI and absent audio")) {
            return 1;
        }
        if (!check(save("piano_high", true) && files().size() == 1 && files().first().endsWith(".mid"),
                   "one MIDI file is exported without a project folder")) {
            return 1;
        }
        QFile exported(output.filePath(files().first()));
        if (!check(exported.open(QIODevice::ReadOnly) && exported.read(4) == "MThd",
                   "export uses the MIDI part, never the rendered WAV preview")) {
            return 1;
        }
        exported.close();
        if (!check(exported.open(QIODevice::WriteOnly) && exported.write("keep") == 4,
                   "set up a previous export")) {
            return 1;
        }
        exported.close();
        if (!check(save("piano_high", true) && files().size() == 2 && exported.size() == 4,
                   "repeated exports preserve earlier files") ||
            !check(save("voice_1", false) && files().size() == 3 &&
                       QFileInfo(output.filePath("Rehearsal-voice_1.wav")).size() == QFileInfo(wave).size(),
                   "one WAV file is exported for a recording")) {
            return 1;
        }
    }
    if (live) {
        QTemporaryDir output;
        bool saved = false;
        for (const auto &lane : room.tracks()) {
            const auto row = lane.toMap();
            if (!row["audio"].toBool()) {
                continue;
            }
            room.exportTrack(QUrl::fromLocalFile(output.path()), row["id"].toString(), false);
            saved = waitUntil([&] { return room.canExport(); }) &&
                    QDir(output.path()).entryList({"*.wav"}, QDir::Files).size() == 1;
            break;
        }
        if (!check(saved, "export one actual separated recording")) {
            return 1;
        }
    }
    const auto exportSession = [&](bool midiOnly) {
        QDir output(temp.filePath(midiOnly ? "midi-export" : "full-export"));
        if (!QDir().mkpath(output.path())) {
            return false;
        }
        room.exportTo(QUrl::fromLocalFile(output.path()), midiOnly);
        if (!RehearsalTestSource::exporting(room) ||
            !waitUntil([&] { return !RehearsalTestSource::exporting(room); }, 60000)) {
            return false;
        }
        const auto exported = output.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        if (!live) {
            // The simulated session lacks arrangement.mid. No partial files or
            // staging directory may survive the failed copy.
            return exported.isEmpty() &&
                   room.property("status").toString().contains(QStringLiteral("导出失败"));
        }
        if (exported.size() != 1 || !output.cd(exported.first()) ||
            QFileInfo(output.filePath("arrangement.mid")).size() <= 0) {
            return false;
        }
        const QFileInfo preview(RehearsalTestSource::preview(room));
        if (midiOnly) {
            return !preview.exists() && !output.exists("listen.html") && !output.exists("audio");
        }
        return preview.size() > 0 && QFileInfo(output.filePath("listen.html")).size() == preview.size() &&
               output.exists("notes.csv") && output.exists("summary.json") && output.exists("audio");
    };
    if (!check(exportSession(true), "MIDI export skips the preview and failed copies leave no output") ||
        (live && !check(exportSession(false), "full export generates and copies the preview on demand"))) {
        return 1;
    }
    if (!live) {
        const auto clip = room.analysisOptions();
        room.selectModel("bogus");
        if (!check(room.modelId() == "demucs" && room.ready() && room.backendLabel().isEmpty(),
                   "legacy mix and invalid selection")) {
            return 1;
        }
        room.selectModel("roformer");
        if (!check(!room.ready() && room.modelId() == "roformer" && room.analysisOptions() == clip &&
                       room.property("chords").toList().isEmpty(),
                   "uncached model preserves analysis settings")) {
            return 1;
        }
        room.selectModel("demucs", {{"mode", "mix"}, {"device", "cpu"}});
        if (!check(!room.ready(), "a cached excerpt cannot satisfy a full-song comparison")) {
            return 1;
        }
        room.selectModel("roformer");
        room.selectModel("demucs", clip);
        if (!check(room.ready() && !room.audio()->playing() && room.audio()->startMs() == 250,
                   "matching excerpt restored without starting playback")) {
            return 1;
        }
        player.lyrics.applyPlaybackSnapshot({});
        emit player.lyrics.changed();
        room.setKaraoke(true);
        if (!check(room.karaoke() && room.property("lines").toList().isEmpty() &&
                       room.property("vocalState") == "vocals",
                   "no lyrics is not instrumental")) {
            return 1;
        }
        first["text"] = QStringLiteral("纯音乐，请欣赏");
        player.lyrics.applyPlaybackSnapshot({{"document", QJsonObject{{"lines", QJsonArray{first}}}}});
        emit player.lyrics.changed();
        if (!check(room.property("lines").toList().isEmpty(), "ignore placeholder lyric")) {
            return 1;
        }
        emit host.preferenceChanged("lyrics-script", "traditional");
        if (!check(room.property("lines").toList().isEmpty(), "ignore placeholder after script switch")) {
            return 1;
        }
        second["text"] = QStringLiteral("头发");
        player.lyrics.applyPlaybackSnapshot({{"document", QJsonObject{{"lines", QJsonArray{first, second}}}}});
        emit player.lyrics.changed();
        const auto lyrics = room.property("lines").toList();
        if (!check(lyrics.size() == 1 && lyrics.first().toMap()["text"] == QStringLiteral("頭髮"),
                   "filter raw placeholder and display converted lyrics")) {
            return 1;
        }
        room.analyze({{"mode", "mix"}});
        room.close();
        const auto local = request("analysis.start");
        const auto submitted = local["lyrics"].toObject()["document"].toObject();
        if (!check(submitted["lines"].toArray() == QJsonArray{first, second},
                   "analysis receives original lyrics regardless of display script")) {
            return 1;
        }
        emit host.preferenceChanged("lyrics-script", "original");
        if (!check(player.mode == "one", "closing the panel keeps a pending manual job in repeat-one")) {
            return 1;
        }
        writeBand({{"type", "analysis.error"}, {"job", local["job"]}, {"message", "legacy error"}});
        if (!check(!local.isEmpty() && !waitUntil([&] { return !room.property("busy").toBool(); }, 100),
                   "a desktop message cannot finish local analysis")) {
            return 1;
        }
        auto base = temp.filePath(".rhine-rehearsal/sessions/instrumental");
        if (!QDir().mkpath(base) || !QFile::copy(wave, base + "/original.wav")) {
            return 1;
        }
        QFile manifest(base + "/manifest.json");
        if (!manifest.open(QIODevice::WriteOnly)) {
            return 1;
        }
        manifest.write(
            R"({"version":1,"durationMs":3000,"original":"original.wav","vocalState":"instrumental",
            "tracks":[{"id":"piano","audio":"original.wav"},{"id":"vocals","audio":"original.wav"}]})");
        manifest.close();
        reply({{"type", "analysis.ready"}, {"job", local["job"]}, {"manifest", manifest.fileName()}});
        if (!waitUntil([&] { return !room.property("busy").toBool(); })) {
            return 1;
        }
        room.open();
        room.exportTrack(QUrl::fromLocalFile(temp.path()), "piano", false);
        if (!check(!room.canExport() && !RehearsalTestSource::exporting(room),
                   "uncached sessions cannot export") ||
            !check(room.ready() && room.property("leadId").toString().isEmpty() &&
                       room.property("vocalState") == "instrumental",
                   "instrumental background result")) {
            return 1;
        }
        room.track("vocals", "sing");
        if (!check(room.karaoke() && room.property("vocalState") == "vocals", "manual vocal override")) {
            return 1;
        }
        player.playbackFromService = true;
        player.loading = true;
        player.preparingPlayback = false;
        emit player.changed();
        if (!check(room.ready(), "stay in rehearsal while loading is paused")) {
            return 1;
        }
        player.loading = false;
        player.state["requested"] = true;
        emit player.changed();
        if (!check(!room.ready() && !room.property("opened").toBool(),
                   "release rehearsal when the normal player resumes buffering")) {
            return 1;
        }
    }
    room.close();

    // Drive the same local engine with two distinct three-second files.
    player.playbackFromService = false;
    player.loading = false;
    host.setProvider("local");
    api.provider = "local";
    auto song = [&](const QString &id) {
        const auto path = temp.filePath(id + ".wav");
        QFile::copy(wave, path);
        return QJsonObject{{"provider", "local"}, {"id", id},
                           {"title", id},         {"kind", "song"},
                           {"duration", 3000},    {"url", QUrl::fromLocalFile(path).toString()}};
    };
    const auto a = song("alpha"), b = song("beta"), c = song("gamma");
    const auto complete = [&](const QJsonObject &job, bool denseActivity = false) -> QString {
        const auto base =
            temp.filePath(".rhine-rehearsal/sessions/session-" + QUuid::createUuid().toString(QUuid::Id128));
        QFile marker(base + "/.rhine-temporary"), manifest(base + "/manifest.json");
        if (!QDir().mkpath(base) || !marker.open(QIODevice::WriteOnly) ||
            !QFile::copy(wave, base + "/vocals.wav") || !QFile::copy(wave, base + "/noDrums.wav") ||
            !manifest.open(QIODevice::WriteOnly)) {
            return {};
        }
        marker.close();
        auto data = QJsonDocument::fromJson(
                        R"({"version":1,"model":"roformer","startMs":0,"durationMs":3000,
            "activity":{"drums":[[200,1200]],"vocals":[[0,500],[1000,1300]],"piano":[[0,2500]]},
            "leadInMs":0,"cache":false,"vocalState":"vocals","vocals":"vocals.wav","noDrums":"noDrums.wav"})")
                        .object();
        data["purpose"] = job["options"].toObject()["purpose"];
        if (denseActivity) {
            // Whole-song activity regularly takes a continuous manifest past 4 KiB.
            auto parts = data["activity"].toObject();
            QJsonArray spans;
            for (int start = 1000; start < 3000; start += 20) {
                spans.append(QJsonArray{start, start + 10});
            }
            parts["bass"] = spans;
            data["activity"] = parts;
        }
        manifest.write(QJsonDocument(data).toJson());
        manifest.close();
        reply({{"type", "analysis.ready"}, {"job", job["job"]}, {"manifest", manifest.fileName()}});
        return base;
    };
    player.setMode("off");
    QString firstModel, secondModel;
    if (!live) {
        // Exercise temporary results without downloading any provider content.
        player.state["requested"] = false;
        room.open();
        const auto compare = [&](const QString &model) -> QString {
            room.selectModel(model);
            const QString device = model == "demucs" ? "auto" : "dml";
            room.analyze({{"mode", "mix"}, {"device", device}, {"strings", true}});
            const auto job = request("analysis.start");
            room.selectModel(model == "demucs" ? "roformer" : "demucs");
            if (job["options"].toObject()["model"] != model ||
                !job["options"].toObject()["strings"].toBool() ||
                job["options"].toObject()["device"] != device || room.modelId() != model) {
                return {};
            }
            const auto folder = temp.filePath(".rhine-rehearsal/sessions/session-" +
                                              QUuid::createUuid().toString(QUuid::Id128));
            QFile marker(folder + "/.rhine-temporary"), manifest(folder + "/manifest.json");
            if (!QDir().mkpath(folder) || !marker.open(QIODevice::WriteOnly) ||
                !QFile::copy(wave, folder + "/original.wav") || !manifest.open(QIODevice::WriteOnly)) {
                return {};
            }
            marker.close();
            QJsonArray tracks;
            for (const auto *id : {"piano", "voice_1", "voice_2", "voice_3"}) {
                if (model != "demucs" || QString(id) != "voice_3") {
                    tracks.append(QJsonObject{{"id", id}, {"audio", "original.wav"}});
                }
            }
            const QJsonObject data{
                {"version", 1},
                {"model", model},
                {"strings", true},
                {"leadId", model == "demucs" ? "voice_2" : "voice_3"},
                {"backendLabel", "DirectML"},
                {"cache", false},
                {"durationMs", 3000},
                {"activity", QJsonObject{{"strings", QJsonArray{QJsonValue(QJsonArray{0, 2000})}},
                                         {"voice_1", QJsonArray{QJsonValue(QJsonArray{0, 1000})}},
                                         {"voice_3", QJsonArray{QJsonValue(QJsonArray{0, 1000})}}}},
                {"original", "original.wav"},
                {"bpm", model == "demucs" ? 120 : 121},
                {"tracks", tracks}};
            manifest.write(QJsonDocument(data).toJson());
            manifest.close();
            reply({{"type", "analysis.ready"}, {"job", job["job"]}, {"manifest", manifest.fileName()}});
            return waitUntil([&] { return !room.property("busy").toBool(); }) && room.ready() &&
                           room.backendLabel() == "DirectML"
                       ? folder
                       : QString();
        };
        firstModel = compare("demucs");
        secondModel = compare("roformer");
        if (!check(!firstModel.isEmpty() && !secondModel.isEmpty(), "two independent DirectML results")) {
            return 1;
        }
        room.selection(600, 2250, true);
        room.track("piano", "solo");
        room.track("voice_3", "solo");
        room.track("voice_3", "gain", .625);
        room.audio()->setRate(.75);
        room.audio()->seek(1050);
        room.selectModel("demucs");
        if (!check(room.ready() && !room.audio()->playing() && room.audio()->positionMs() == 1050 &&
                       room.property("bpm").toInt() == 120 && room.audio()->rate() == .75 &&
                       room.property("looping").toBool() && room.tracks()[0].toMap()["solo"].toBool(),
                   "cached A/B preserves paused playhead, rate, loop and solo")) {
            return 1;
        }
        if (!check(room.property("leadId") == "voice_2" && room.tracks()[2].toMap()["solo"].toBool() &&
                       room.tracks()[2].toMap()["gain"].toDouble() == .625,
                   "solo follows the melody when a harmony disappears")) {
            return 1;
        }
        room.setKaraoke(true);
        room.setGuide(true);
        room.setHarmony(false);
        room.selectModel("roformer");
        if (!check(room.ready() && room.karaoke() && room.guide() && !room.harmony() &&
                       room.analysisOptions()["strings"].toBool() && room.property("leadId") == "voice_3" &&
                       !room.tracks()[2].toMap()["solo"].toBool() &&
                       room.tracks()[3].toMap()["solo"].toBool() &&
                       room.tracks()[3].toMap()["gain"].toDouble() == .625,
                   "restoring a third voice does not double the lead or reset karaoke")) {
            return 1;
        }
        room.selectModel("demucs");
        room.close();
        room.open();
        room.selectModel("roformer");
        if (!check(room.ready() && room.property("bpm").toInt() == 121 && QDir(firstModel).exists() &&
                       QDir(secondModel).exists(),
                   "both temporary results survive closing the panel")) {
            return 1;
        }
        room.setBand(false);
        room.close();
        player.state = {{"position", 850.}, {"duration", 3000.}, {"playing", true}};
        emit player.changed();
        reply({{"type", "band.settings"}, {"autoBand", true}});
        const auto cached = request("mix.changed", true);
        const auto cachedSync = waitForBandSync(cached);
        const auto parts = cachedSync["active"].toArray();
        if (!check(cached["enabled"].toBool() && cached["tracks"].toArray().size() == 7 &&
                       cachedSync["job"] == cached["job"] && parts.size() == 2 && parts.contains("strings") &&
                       parts.contains("vocals") && !room.ready() && !room.band() && player.playIntent() &&
                       analyses.isEmpty(),
                   "closed panel follows cached full mix, folding voices independently of manual switch")) {
            return 1;
        }
        player.state["playing"] = false;
        emit player.changed();
        room.open();
        if (!check(!request("mix.changed", true)["enabled"].toBool(true) && room.ready() && !room.band(),
                   "manual session suppresses automatic band even when its own switch is off")) {
            return 1;
        }
        room.close();
        socket->disconnectFromServer();
        server.close();
        if (!check(waitUntil([&] { return !room.connected(); }),
                   "desktop disconnect leaves the player running")) {
            return 1;
        }
    }
    player.play(a, QJsonArray{a, b}, 0, false, std::nullopt, std::nullopt, true);
    if (!live && !check(!QDir(firstModel).exists() && !QDir(secondModel).exists(),
                        "changing songs releases both temporary results")) {
        return 1;
    }
    room.resize(true);
    room.setQueueMix("vocals");
    if (!check(!room.property("opened").toBool() && room.queueMix() == "vocals" && player.mixTicket,
               "queue settings work independently of the rehearsal window and its layout")) {
        return 1;
    }
    room.resize(false);
    room.open();
    if (!live) {
        room.selectModel("demucs");
    }
    player.setPaused(true);
    if (!live) {
        // If the provider omitted the duration, seek must wait for the analysis manifest.
        player.state["duration"] = 0.;
    }
    player.seek(.25);
    room.close();
    if (!check(player.mixTicket && player.waitsForPause() && room.queueMix() == "vocals",
               "closing the panel preserves the paused mix request")) {
        return 1;
    }
    QString firstDir;
    if (!live) {
        const auto job = request("analysis.start");
        const auto options = job["options"].toObject();
        if (!check(!room.connected() && !room.band() && player.mode == "off" && job["title"] == "alpha" &&
                       options["purpose"] == "continuous" && room.modelId() == "roformer" &&
                       options["model"] == "roformer" && !options["cache"].toBool(true),
                   "local continuous mix works with the desktop band disabled and absent")) {
            return 1;
        }
        firstDir = complete(job, true);
        if (!check(QFileInfo(firstDir + "/manifest.json").size() > 4096, "large activity manifest")) {
            return 1;
        }
    }
    if (!check(waitUntil([&] { return (!player.mixTicket && room.queueBusy()) || room.queueFailed(); },
                         live ? 90000 : 5000) &&
                   !player.mixTicket && !room.queueFailed() && !player.playIntent() &&
                   player.current["id"] == "alpha",
               "preload starts without interrupting paused current song")) {
        qCritical() << room.queueStatus() << player.status;
        return 1;
    }
    room.open();
    room.setQueueMix("noDrums");
    if (!check(waitUntil([&] { return !player.mixTicket; }) && room.queueMix() == "noDrums",
               "switching presets reuses the current recording")) {
        return 1;
    }
    if (live) {
        room.nextQueueTrack();
        if (!check(waitUntil([&] { return !player.mixTicket || room.queueFailed(); }, 90000) &&
                       !room.queueFailed() && player.current["id"] == "beta" && !player.playIntent(),
                   "local engine completes both queued songs")) {
            qCritical() << room.queueStatus() << player.status;
            return 1;
        }
        room.setQueueMix("off");
        player.stop();
        return 0;
    }
    const auto ahead = request("analysis.start");
    if (!check(!room.connected() && ahead["title"] == "beta" &&
                   ahead["options"].toObject()["background"].toBool() && player.current["id"] == "alpha",
               "preload must not change selection")) {
        return 1;
    }
    room.setBand(true);
    QFile readyMarker(temp.filePath(".rhine-rehearsal/band-ready"));
    if (!server.listen(endpoint) || !readyMarker.open(QIODevice::WriteOnly)) {
        return 1;
    }
    readyMarker.write("1\n");
    readyMarker.close();
    if (!check(handshake(false) && room.queueBusy() && analyses.isEmpty(),
               "a restarted desktop band reconnects without restarting the preload")) {
        return 1;
    }
    const auto checkContinuousBand = [&](const QJsonArray &expected) {
        const auto saved = player.state;
        player.state = {{"position", 300.}, {"duration", 3000.}, {"playing", true}};
        emit player.changed();
        reply({{"type", "band.settings"}, {"autoBand", true}});
        const auto roster = request("mix.changed", true);
        const auto activity = waitForBandSync(roster);
        reply({{"type", "band.settings"}, {"autoBand", false}});
        const auto stopped = request("mix.changed", true);
        player.state = saved;
        emit player.changed();
        return analyses.isEmpty() && roster["enabled"].toBool() && activity["job"] == roster["job"] &&
               activity["active"].toArray() == expected && !stopped["enabled"].toBool(true);
    };
    if (!check(checkContinuousBand({"piano", "vocals"}), "continuous no-drums follows the current mix")) {
        return 1;
    }
    reply({{"type", "analysis.progress"}, {"job", ahead["job"]}, {"stage", "separating"}, {"progress", .5}});
    if (!check(waitUntil([&] { return room.queueProgress() == .5; }), "progress for upcoming song")) {
        return 1;
    }
    player.next(1, true);
    room.toggleQueuePlayback();
    if (!check(waitUntil([&] {
                   return room.queueStatus().contains(QStringLiteral("当前曲")) && room.queueProgress() == .5;
               }) &&
                   player.mixTicket && player.waitsForPause(),
               "a late preload is promoted without restarting")) {
        return 1;
    }
    const auto secondDir = complete(ahead);
    if (!check(waitUntil([&] { return !player.mixTicket && !room.queueBusy(); }) && !player.playIntent() &&
                   player.current["id"] == "beta" && !QDir(firstDir).exists() && QDir(secondDir).exists(),
               "manual pause wins, sequential end releases previous song")) {
        return 1;
    }
    player.setMode("one");
    player.next(1, true, true);
    if (!check(waitUntil([&] { return !player.mixTicket; }) && !room.queueBusy(),
               "repeat-one reuses the same mix")) {
        return 1;
    }
    {
        RehearsalQueue replacementQueue(&host, &player);
        replacementQueue.setModelId(room.modelId());
        if (!check(waitUntil([&] { return replacementQueue.currentActivity().contains("vocals"); }),
                   "a replacement interface reuses the active session and its activity data")) {
            return 1;
        }
    }
    room.setQueueMix("vocals");
    if (!check(waitUntil([&] { return !player.mixTicket; }) && checkContinuousBand({"vocals"}),
               "continuous a cappella suppresses all instruments")) {
        return 1;
    }
    player.setMode("all");
    const auto oldNext = request("analysis.start");
    player.enqueue(c, true);
    if (!check(oldNext["title"] == "alpha" && request("analysis.cancel")["job"] == oldNext["job"],
               "queue edit replaces wraparound preload")) {
        return 1;
    }
    const auto replacement = request("analysis.start");
    const auto lateNext = complete(oldNext);
    reply({{"type", "analysis.ready"}, {"job", ahead["job"]}, {"manifest", secondDir + "/manifest.json"}});
    if (!check(!lateNext.isEmpty() && waitUntil([&] { return !QDir(lateNext).exists(); }) &&
                   QDir(secondDir).exists() && room.queueBusy(),
               "late preloads are removed without deleting a duplicate notification's active mix")) {
        return 1;
    }
    reply({{"type", "analysis.error"}, {"job", replacement["job"]}, {"message", "test-error"}});
    if (!check(replacement["title"] == "gamma" && waitUntil([&] {
                   return room.queueFailed() && room.queueStatus().contains("test-error");
               }) &&
                   player.current["id"] == "beta",
               "failure of the next song does not stop the current one")) {
        return 1;
    }
    room.retryQueue();
    const auto again = request("analysis.start");
    const auto thirdDir = complete(again);
    if (!check(again["job"] != replacement["job"] && again["title"] == "gamma" &&
                   waitUntil([&] { return !room.queueBusy() && room.queueProgress() == 1; }) &&
                   player.current["id"] == "beta",
               "an early result waits for the actual song boundary")) {
        return 1;
    }
    player.next(1, true, true);
    const auto following = request("analysis.start");
    if (!check(!player.mixTicket && player.current["id"] == "gamma" && following["title"] == "alpha",
               "next song plays from preload, then prepares its own successor")) {
        return 1;
    }
    room.setQueueMix("off");
    // No event processing between disabling the queue and starting the foreground job.
    room.analyze({{"mode", "mix"}});
    if (!check(!room.queueBusy() && !QDir(thirdDir).exists() &&
                   request("analysis.cancel")["job"] == following["job"],
               "turning off the queue cancels its preload before manual submission")) {
        return 1;
    }
    const auto manualJob = request("analysis.start");
    room.cancel();
    if (!check(!manualJob.isEmpty() && !manualJob["options"].toObject().contains("purpose") &&
                   request("analysis.cancel")["job"] == manualJob["job"],
               "manual analysis can start in the same event turn")) {
        return 1;
    }
    const auto lateManual = complete(manualJob);
    if (!check(!lateManual.isEmpty() && waitUntil([&] { return !QDir(lateManual).exists(); }) &&
                   !room.ready(),
               "late manual results after cancellation release their whole session")) {
        return 1;
    }
    room.setQueueMix("vocals");
    const auto beforeShuffle = request("analysis.start");
    player.setMode("shuffle");
    room.setQueueMix("vocals");
    if (!check(request("analysis.cancel")["job"] == beforeShuffle["job"] && room.shuffle() &&
                   room.queueMix() == "off" && !player.mixTicket && !room.queueBusy(),
               "shuffle cancels, disables and releases results")) {
        return 1;
    }
    player.stop();
    room.close();

    // A simulated service snapshot tests normal playback without starting an
    // audio device or allowing the automatic band to drive the transport.
    player.current = a;
    player.state = {{"position", 300.}, {"duration", 3000.}, {"playing", false}, {"requested", true}};
    emit player.changed();
    reply({{"type", "band.settings"}, {"autoBand", true}});
    if (!check(!waitUntil([&] { return !notifications.isEmpty() || !analyses.isEmpty(); }, 100),
               "requested playback alone does not analyse a song")) {
        return 1;
    }
    QWindow playerWindow;
    if (QGuiApplication::platformName() == "offscreen") {
        playerWindow.setGeometry(30, 40, 700, 500);
        playerWindow.show();
        room.setPlayerWindow(&playerWindow);
    }
    player.state["playing"] = true;
    emit player.changed();
    const auto roster = request("mix.changed", true);
    const auto band = request("analysis.start");
    const auto idle = waitForBandSync(roster);
    const auto opts = band["options"].toObject();
    if (!check(roster["enabled"].toBool() && roster["tracks"].toArray().size() == 6 &&
                   roster["leadId"] == "vocals" && idle["active"].isArray() &&
                   idle["active"].toArray().isEmpty() && idle["job"] == roster["job"] &&
                   idle["playing"].toBool() && idle.contains("stageScreen") && band["title"] == "alpha" &&
                   opts["model"] == "roformer" && opts["purpose"] == "band" && opts["mode"] == "mix" &&
                   !opts["cache"].toBool(true) && opts["background"].toBool() && room.shuffle() &&
                   !room.property("opened").toBool() && !room.property("busy").toBool(),
               "shuffle stages only the actual song and remains idle during analysis")) {
        return 1;
    }
    if (playerWindow.isVisible()) {
        const auto bounds = idle["playerRect"].toObject();
        const auto rect = playerWindow.frameGeometry();
        if (!check(roster["playerRect"] == bounds && !band.contains("playerRect") &&
                       bounds["x"] == rect.x() && bounds["y"] == rect.y() &&
                       bounds["width"] == rect.width() && bounds["height"] == rect.height(),
                   "band can avoid the main window in global logical coordinates")) {
            return 1;
        }
        playerWindow.hide();
    }
    const auto bandDir = complete(band);
    const auto readyRoster = request("mix.changed", true);
    const auto active = waitForBandSync(readyRoster);
    if (!check(!QDir(bandDir).exists() && readyRoster["job"] == roster["job"] &&
                   active["active"].toArray() == QJsonArray{"drums", "piano", "vocals"} &&
                   !active.contains("playerRect") && player.playIntent(),
               "automatic activity is available immediately after temporary files are cleaned")) {
        return 1;
    }
    player.state["volume"] = 0.;
    emit player.changed();
    const auto muted = waitForBandSync(roster);
    if (!check(muted["playing"].toBool() && muted["muted"].toBool() && muted["active"].toArray().isEmpty(),
               "a muted player still advances with no active band members")) {
        return 1;
    }
    player.state["volume"] = .5;
    player.state["position"] = 1200.;
    emit player.changed();
    const auto seek = waitForBandSync(roster);
    if (!check(!seek["muted"].toBool(true) && seek["positionMs"] == 1200 &&
                   seek["active"].toArray() == QJsonArray{"piano", "vocals"},
               "seek uses half-open activity spans without analysing the next shuffled song")) {
        return 1;
    }
    // Reproduce a periodic update queued just before pause, even on fast runners.
    notifications.append(seek);
    player.state["playing"] = false;
    emit player.changed();
    const auto paused = waitForBandSync(roster);
    if (!check(!paused["playing"].toBool(true) && paused["active"].toArray().isEmpty() &&
                   !waitUntil([&] { return !notifications.isEmpty() || !analyses.isEmpty(); }, 200),
               "pause stops the automatic clock despite playback intent")) {
        return 1;
    }
    if (QGuiApplication::platformName() == "offscreen") {
        playerWindow.setGeometry(45, 60, 800, 600);
        playerWindow.show();
        const auto moved = waitForBandSync(roster);
        if (!check(!moved["playing"].toBool(true) &&
                       moved["playerRect"].toObject()["width"] == playerWindow.frameGeometry().width(),
                   "paused automatic session still updates player bounds")) {
            return 1;
        }
        playerWindow.hide();
        const auto hidden = waitForBandSync(roster);
        if (!check(!hidden.isEmpty() && !hidden.contains("playerRect"),
                   "hidden player releases its bounds")) {
            return 1;
        }
    }
    player.current = b;
    player.state["playing"] = true;
    emit player.changed();
    const auto interrupted = request("analysis.start");
    const auto beforeProgress = waitForBandSync(interrupted);
    if (!check(!beforeProgress.isEmpty() && beforeProgress["active"].toArray().isEmpty(),
               "a new song starts without the previous activity")) {
        return 1;
    }
    notifications.append(beforeProgress);
    reply({{"type", "analysis.progress"},
           {"job", interrupted["job"]},
           {"activity", QJsonObject{{"bass", QJsonArray{QJsonValue(QJsonArray{0, 1500})}}}}});
    const auto progressSync = waitForBandSync(interrupted, true);
    if (!check(progressSync["active"].toArray() == QJsonArray{"bass"},
               "automatic progress snapshots animate the decoded portion immediately")) {
        return 1;
    }
    room.open();
    room.analyze({{"mode", "mix"}});
    const auto cancel = request("analysis.cancel");
    const auto foreground = request("analysis.start");
    const auto stale = complete(interrupted);
    if (!check(interrupted["title"] == "beta" && cancel["job"] == interrupted["job"] &&
                   foreground["title"] == "beta" && !foreground["options"].toObject().contains("purpose") &&
                   waitUntil([&] { return !QDir(stale).exists(); }) && room.property("busy").toBool() &&
                   !room.ready() && player.state["playing"].toBool(),
               "manual analysis preempts the band and late automatic results cannot take over")) {
        return 1;
    }
    room.cancel();
    room.close();
    const auto restarted = request("analysis.start");
    // Same song and position, but the last progress from the cancelled job is stale.
    notifications.prepend(progressSync);
    const auto restartedSync = waitForBandSync(restarted);
    if (!check(restarted["title"] == "beta" && restarted["job"] != interrupted["job"] &&
                   restarted["options"].toObject()["purpose"] == "band" &&
                   !restartedSync.isEmpty() && restartedSync["active"].toArray().isEmpty(),
               "cancelled progress never replaces a complete song result")) {
        return 1;
    }
    reply({{"type", "band.settings"}, {"autoBand", false}});
    if (!check(request("analysis.cancel")["job"] == restarted["job"] && player.state["playing"].toBool() &&
                   !request("mix.changed", true)["enabled"].toBool(true),
               "turning off automatic mode cancels only its own analysis")) {
        return 1;
    }
    player.state["playing"] = false;
    player.stop();
    room.setBand(false);
    player.setMode("off");
    player.play(a, QJsonArray{a, b, c}, 0, false, std::nullopt, std::nullopt, true);
    player.tick(0, true);
    room.open();
    room.setQueueMix("vocals");
    player.state["duration"] = 0.;
    player.seek(.5);
    room.setQueueMix("off");
    // Do not poll MusicPlayer. Source readiness alone must apply the fractional seek.
    if (!QMediaDevices::defaultAudioOutput().isNull() &&
        !check(waitUntil([&] {
                   const auto state = host.mediaState();
                   return !state["requested"].toBool() &&
                          std::abs(state["position"].toDouble() - 1500.) < 50.;
               }),
               "unknown-duration seek is applied on original source readiness before the next poll")) {
        qWarning() << "Original source after seek" << host.mediaState();
        return 1;
    }
    player.setMode("one");
    room.setQueueMix("vocals");
    player.state["duration"] = 0.;
    player.seek(.75);
    api.provider = "siren"; // force the local source validation path through MusicPlayer::fail
    room.setQueueMix("off");
    api.provider = "local";
    if (!check(player.failed && !player.mixTicket, "the failed fallback invalidates its mix ticket")) {
        return 1;
    }
    room.setQueueMix("vocals");
    player.setPaused(true);
    const auto afterFailure = request("analysis.start");
    if (!check(!afterFailure.isEmpty() && !complete(afterFailure).isEmpty() &&
                   waitUntil([&] { return !player.mixTicket; }) && !player.failed &&
                   host.mediaState()["position"].toDouble() < 100.,
               "retry after a failed load does not inherit the previous fractional seek")) {
        return 1;
    }
    room.setQueueMix("off");
    player.setMode("off");
    room.analyze({{"path", QUrl::fromLocalFile(temp.filePath("missing.wav")).toString()}});
    if (!check(player.mode == "off" && analyses.isEmpty() && !room.property("busy").toBool(),
               "an invalid input never changes repeat mode")) {
        return 1;
    }
    room.analyze({{"mode", "mix"}});
    const auto repeatJob = request("analysis.start");
    if (!check(player.next(1, true, true) && player.current["id"] == "alpha" && player.mode == "one" &&
                   room.property("busy").toBool() && room.property("opened").toBool(),
               "a natural song boundary keeps the manual analysis and original selection")) {
        return 1;
    }
    room.close();
    player.tick(1, true);
    reply({{"type", "analysis.error"}, {"job", repeatJob["job"]}, {"message", "test error"}});
    if (!check(waitUntil([&] { return !room.property("busy").toBool(); }) && player.mode == "off" &&
                   !player.playIntent(),
               "failed analysis restores sequential playback without resuming it")) {
        return 1;
    }
    player.setMode("shuffle");
    const auto shuffled = player.sessionState();
    room.open();
    const auto cancelAnalysis = [&](const QString &userMode = {}) {
        room.analyze({{"mode", "mix"}});
        const auto manual = request("analysis.start");
        if (manual.isEmpty() || player.mode != "one") {
            return false;
        }
        if (!userMode.isEmpty()) {
            player.setMode(userMode);
        }
        room.cancel();
        return request("analysis.cancel")["job"] == manual["job"];
    };
    if (!check(cancelAnalysis() && player.mode == "shuffle" && player.sessionState() == shuffled,
               "cancellation restores the exact shuffled order and its saved unshuffled order") ||
        !check(cancelAnalysis("all") && player.mode == "all", "explicit list repeat survives cancellation") ||
        !check(cancelAnalysis("one") && player.mode == "one", "explicit repeat-one survives cancellation") ||
        !check(cancelAnalysis() && player.mode == "one", "an existing repeat-one remains unchanged")) {
        return 1;
    }
    player.setMode("all");
    room.analyze({{"mode", "mix"}});
    const auto switched = request("analysis.start");
    if (!check(player.next(1, false, true) && player.current["id"] == "beta" && player.mode == "all" &&
                   !room.property("opened").toBool(),
               "manual next bypasses temporary repeat and releases it immediately")) {
        return 1;
    }
    player.setMode("off");
    room.cancel();
    if (!check(request("analysis.cancel")["job"] == switched["job"] && player.mode == "off" &&
                   player.current["id"] == "beta",
               "ending a previous job cannot undo a manual song switch")) {
        return 1;
    }
    player.stop();
    host.setProvider("siren");
    api.provider = "siren";
    player.current = {{"kind", "song"}, {"provider", "siren"}, {"id", "online-test"}, {"title", "Online"}};
    player.state = {{"position", 1200.}, {"duration", 3000.}, {"playing", false}};
    room.open();
    player.trial = true;
    room.analyze({{"mode", "mix"}});
    if (!check(!room.property("busy").toBool() && player.mode == "off" && analyses.isEmpty(),
               "synchronous source rejection never arms repeat")) {
        return 1;
    }
    player.trial = false;
    room.analyze({{"mode", "mix"}});
    if (!check(room.property("busy").toBool() && player.mode == "one" && !player.playIntent() &&
                   analyses.isEmpty(),
               "online preparation repeats before any engine work starts")) {
        return 1;
    }
    room.cancel();
    if (!check(player.mode == "off" && !room.property("busy").toBool() && !player.playIntent(),
               "cancelling a pending download releases repeat")) {
        return 1;
    }
    analyses.clear();
    room.analyze({{"mode", "mix"}});
    room.close();
    if (!check(player.mode == "one" && waitUntil([&] { return !room.property("busy").toBool(); }) &&
                   player.mode == "off" && analyses.isEmpty(),
               "an offline lookup failure restores the prior mode even after closing the room")) {
        return 1;
    }
    // Existing plugins only need their original playback operation.
    const QJsonObject netease{{"id", "netease"},
                              {"display", QJsonObject{{"name", "网易云音乐"}}},
                              {"capabilities", QJsonObject{{"playback", true}}},
                              {"operations", QJsonObject{{"playback", true}}},
                              {"quality", QJsonObject{{"default", "standard"}}},
                              {"media", QJsonObject{{"hosts", QJsonArray{"*.music.126.net"}}}}};
    auto other = netease;
    other["id"] = "fixture";
    other["media"] = QJsonObject{{"hosts", QJsonArray{"127.0.0.1"}}, {"allowHttp", true}};
    auto &registry = ProviderRegistry::instance();
    registry.load({}, QJsonArray{QJsonObject{{"manifest", netease}}, QJsonObject{{"manifest", other}}});
    const auto cache = host.audioCacheStore();
    if (!check(cache && cache->isEnabled(), "isolated playback cache available")) {
        return 1;
    }
    const auto put = [&](const QString &provider, const QString &id, const QString &quality,
                         int bitrate) -> QString {
        AudioCacheMeta meta;
        meta.provider = provider;
        meta.trackId = id;
        meta.quality = quality;
        meta.bitrate = bitrate;
        const auto path = cache->allocateStagingPath(QUuid::createUuid().toString(QUuid::Id128));
        if (!QFile::copy(wave, path)) {
            return {};
        }
        const auto entry = cache->commitStaging(path, "wav", meta);
        return entry ? entry->blobPath : QString();
    };
    int lookups = 0;
    QJsonObject playback;
    host.fixture = [&](QString route, QJsonObject) {
        if (route.endsWith("/playback")) {
            ++lookups;
        }
        return QJsonObject{{"body", QJsonObject{{"value", playback}}}};
    };
    host.setProvider("netease");
    api.provider = "netease";
    player.current = {{"kind", "song"}, {"provider", "netease"}, {"id", "123"}, {"title", "Online"}};
    player.quality = "standard";
    player.actualQuality = "high";
    const auto original = put("netease", "123", "high", 256000);
    const auto standard = put("netease", "123", "standard", 128000);
    const auto best = put("netease", "123", "lossless", 900000);
    if (!check(!original.isEmpty() && !standard.isEmpty() && !best.isEmpty(), "cache complete recordings")) {
        return 1;
    }
    room.open();
    QJsonObject audio{{"url", "https://m1.music.126.net/track.mp3"},
                      {"freeTrialInfo", QJsonObject{{"start", 0}, {"end", 30}}}};
    player.trial = PlaybackSourcePolicy::isTrialPlayback(audio);
    room.analyze({{"mode", "mix"}});
    if (!check(player.trial && !room.property("busy").toBool() && analyses.isEmpty() && !lookups,
               "NetEase preview cannot be analyzed even with a full cached recording")) {
        return 1;
    }
    audio["freeTrialInfo"] = QJsonValue::Null;
    player.trial = PlaybackSourcePolicy::isTrialPlayback(audio);
    const auto cachedAnalysis = [&](const QString &expected, bool clear = false) {
        room.analyze({{"mode", "mix"}});
        const auto start = request("analysis.start");
        if (start["path"] != expected || start["options"].toObject()["cache"].toBool(true) ||
            player.mode != "one" || room.canExport() || lookups) {
            return false;
        }
        if (clear && (cache->clearAll().deferredCount != 1 || !QFile::exists(expected))) {
            return false;
        }
        room.cancel();
        return request("analysis.cancel")["job"] == start["job"] && player.mode == "off" && !lookups &&
               QFile::exists(expected) != clear;
    };
    if (!check(!player.trial &&
                   PlaybackSourcePolicy::allowsMediaEndpoint(QUrl(audio["url"].toString()),
                                                             registry.mediaPolicy("netease")) &&
                   cachedAnalysis(original),
               "use actual NetEase quality without a lookup")) {
        return 1;
    }
    player.actualQuality.clear();
    if (!check(cachedAnalysis(standard), "use selected quality if actual quality is unknown")) {
        return 1;
    }
    // Even a manifest claiming persistent local output cannot make an online song exportable.
    room.setPlayerWindow(&playerWindow);
    const auto previousModel = room.modelId();
    room.selectModel("demucs");
    room.analyze({{"mode", "mix"}});
    const auto online = request("analysis.start");
    reply({{"type", "analysis.ready"},
           {"job", online["job"]},
           {"manifest", temp.filePath(".rhine-rehearsal/sessions/test/manifest.json")}});
    if (!check(online["path"] == standard && waitUntil([&] { return room.ready(); }) && !room.canExport() &&
                   !RehearsalTestSource::drag(room, "voice_1"),
               "NetEase playback cache cannot be dragged out as a WAV")) {
        return 1;
    }
    room.selectModel(previousModel);
    cache->removeKeys({AudioCacheStore::makeKey("netease", "123", "standard")});
    if (!check(cachedAnalysis(best, true),
               "pin best available recording until cancelled during cache clear")) {
        return 1;
    }
    room.close();
    // 不同平台的同 ID 曲目不能复用缓存。
    host.setProvider("fixture");
    api.provider = "fixture";
    player.current["provider"] = "fixture";
    room.open();
    const auto nextRecording = put("fixture", "456", "standard", 512000);
    if (!check(!nextRecording.isEmpty() && !put("netease", "123", "standard", 512000).isEmpty(),
               "seed nonmatching cache entries")) {
        return 1;
    }
    QTcpServer media;
    QFile audioFile(wave);
    if (!check(media.listen(QHostAddress::LocalHost) && audioFile.open(QIODevice::ReadOnly),
               "start loopback media fixture")) {
        return 1;
    }
    const auto bytes = audioFile.readAll();
    int downloads = 0;
    QObject::connect(&media, &QTcpServer::newConnection, &media, [&] {
        while (auto *peer = media.nextPendingConnection()) {
            QObject::connect(peer, &QTcpSocket::disconnected, peer, &QObject::deleteLater);
            QObject::connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
                peer->readAll();
                ++downloads;
                peer->write("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: " +
                            QByteArray::number(bytes.size()) + "\r\nConnection: close\r\n\r\n" + bytes);
                peer->disconnectFromHost();
            });
        }
    });
    playback = {{"url", QStringLiteral("http://127.0.0.1:%1/track.wav").arg(media.serverPort())}};
    const auto denied = [&](const QString &field, bool value) {
        playback[field] = value;
        room.analyze({{"mode", "mix"}});
        const bool failed = waitUntil([&] { return !room.property("busy").toBool(); });
        playback.remove(field);
        return failed && analyses.isEmpty() && !downloads && player.mode == "off";
    };
    if (!check(denied("preview", true) && denied("rehearsalAnalysis", false),
               "preview or track-level denial blocks download")) {
        return 1;
    }
    room.analyze({{"mode", "mix"}});
    if (!check(room.property("busy").toBool(), "cache miss starts playback resolution without opt-in")) {
        return 1;
    }
    player.setMode("all");
    const auto downloaded = request("analysis.start");
    const auto temporary = downloaded["path"].toString();
    if (!check(lookups == 3 && downloads == 1 && !temporary.isEmpty() && temporary != wave &&
                   QFileInfo(temporary).size() == bytes.size() &&
                   !downloaded["options"].toObject()["cache"].toBool(true) && player.mode == "all",
               "a cache miss downloads once and respects the mode chosen during preparation")) {
        return 1;
    }
    room.cancel();
    if (!check(player.mode == "all" && !player.playIntent() &&
                   waitUntil([&] { return !QFile::exists(temporary); }),
               "online job releases the temporary recording without undoing a user mode")) {
        return 1;
    }
    // Continuous mode must release the service's playback gate and prefetch the next cached song.
    const auto queueRecording = put("fixture", "123", "standard", 128000);
    auto nextTrack = player.current;
    nextTrack["id"] = "456";
    player.queue.replace({player.current, nextTrack}, player.current);
    room.setQueueMix("vocals");
    player.setPaused(true);
    const auto queueJob = request("analysis.start");
    if (!check(!queueRecording.isEmpty() && queueJob["path"] == queueRecording &&
                   queueJob["options"].toObject()["purpose"] == "continuous" && !complete(queueJob).isEmpty(),
               "continuous mix accepts cached audio from a plugin without an analysis capability")) {
        return 1;
    }
    const auto prefetch = request("analysis.start");
    if (!check(!player.mixTicket && prefetch["path"] == nextRecording &&
                   prefetch["options"].toObject()["background"].toBool() && lookups == 3 && downloads == 1,
               "continuous playback starts and prefetches from cache without new provider requests")) {
        return 1;
    }
    host.fixture = {};
    room.close();
    player.stop();
    room.setQueueMix("off");
    return check(!privateDataSent, "only playback and band notifications cross the socket") ? 0 : 1;
}
