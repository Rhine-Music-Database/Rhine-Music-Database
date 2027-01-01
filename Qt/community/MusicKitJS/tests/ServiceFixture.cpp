// 仅离线组件测试使用。沿用产品进程的相对目录和 stdin/stdout 协议，不装进应用包。
#include <QFile>
#ifdef Q_OS_WIN
#include "../WindowsFrames.h"
#endif
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace {
// 模拟宿主只输出 SDK 字段，来源、键、曲目编号和归属必须由真实目录层提供。
QJsonObject item(const QString &kind, const QString &id) {
    return {{"kind", kind},       {"id", id},           {"title", "Fixture " + id},
            {"artist", "Artist"}, {"duration", 120000}, {"catalogId", id}};
}

void send(QJsonObject frame) {
    frame["v"] = 1;
    const auto line = QJsonDocument(frame).toJson(QJsonDocument::Compact) + '\n';
    fwrite(line.constData(), 1, line.size(), stdout);
    fflush(stdout);
}
}

int main() {
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly)) {
        return 1;
    }
    const auto init = QJsonDocument::fromJson(input.readLine()).object();
    if (init["op"] != "init" || init["v"] != 1) {
        return 2;
    }
    const bool profile = !QUuid(init["profile"].toString()).isNull();
    bool expired = false;
    QSet<QString> favorites;
    const bool restoreOnly = qEnvironmentVariableIsSet("RHINE_TEST_WEB_OFFLINE");
    const bool firstOffline = qEnvironmentVariableIsSet("RHINE_TEST_WEB_FIRST_OFFLINE");
    bool offline = restoreOnly || firstOffline;
    bool loginSeen = false;
    QJsonObject pendingCreate;
    bool denied = qEnvironmentVariableIsSet("RHINE_TEST_WEB_DENIED");
    int sequence = 0;
    bool playing = false;
    bool renewing = false;
    bool heldControls = false;
    const bool importIndex = qEnvironmentVariableIsSet("RHINE_TEST_WEB_IMPORT_INDEX");
    QJsonArray imported;
    int originalReads = 0;
    double position = 0;
    double volume = 1;
    while (true) {
        const auto line = input.readLine();
        if (line.isEmpty()) {
            return 0;
        }
        const auto request = QJsonDocument::fromJson(line).object();
        const auto operation = request["op"].toString();
        const auto args = request["args"].toArray();
        const auto generation = request["generation"].toInteger();
        QJsonObject reply{{"id", request["id"]}};
        const auto page = [](const QJsonArray &rows, bool more = false) {
            return QJsonObject{{"items", rows},
                               {"rawCount", rows.size()},
                               {"total", rows.size() + int(more)},
                               {"more", more}};
        };
        if (operation == "loginBegin" || operation == "account") {
            if (!profile || ((restoreOnly || (firstOffline && loginSeen)) && operation == "loginBegin")) {
                return 3;
            }
            if (operation == "loginBegin") {
                loginSeen = true;
                expired = false;
            }
            if (denied && operation == "account") {
                denied = false;
                reply["error"] = "DENIED";
            } else if (offline && operation == "account") {
                offline = false;
                reply["error"] = "NETWORK";
            } else if (expired) {
                reply["error"] = "AUTH";
            } else {
                reply["value"] = QJsonObject{{"authorized", true}, {"uid", "not-a-real-user"}};
            }
        } else if (operation == "search") {
            const auto term = args.at(0).toString();
            if (term == "hold-controls" || term == "renew-with-controls") {
                heldControls = term == "hold-controls";
                if (!heldControls) {
                    send({{"event", "renewPaused"}, {"generation", generation}});
                }
                reply["value"] = page({});
            } else if (term == "renew-paused" || term == "stale-renew") {
                renewing = term == "renew-paused";
                send({{"event", "renewPaused"}, {"generation", generation - (renewing ? 0 : 1)}});
                reply["value"] = page({});
            } else if (term == "pending-create" || term == "finish-create") {
                if (pendingCreate.isEmpty()) {
                    reply["error"] = "CANCELLED";
                } else {
                    if (term == "finish-create") {
                        send(pendingCreate);
                        pendingCreate = {};
                    }
                    reply["value"] = page({});
                }
                send(reply);
                continue;
            }
            if (term == "exit") {
                return 4;
            }
            if (term == "invalid" || term == "expired") {
                expired = term == "expired";
                send({{"event", "revoked"}});
            }
            if (term == "bad-frame") {
                fputs("bad-frame\n", stdout);
                fflush(stdout);
                continue;
            }
            if (term == "unverified") {
                reply["error"] = "SESSION";
            } else if (term == "token") {
                reply["error"] = "DEVELOPER";
            } else {
                reply["value"] = page({item("song", "101"), item("song", "102")});
            }
        } else if (operation == "songs" && args.at(0).toArray() == QJsonArray{"101"}) {
            auto song = item("song", "101");
            song["audioVariants"] = QJsonArray{"lossy-stereo", "dolby-atmos", "lossless"};
            reply["value"] = QJsonArray{song};
        } else if (importIndex && operation == "detail") {
            const auto key = args.at(0).toObject()["id"].toString();
            if (key == "library-p.original" && ++originalReads == 1) {
                reply["value"] = QJsonArray{item("playlist", key), QJsonArray{item("song", "8680")}};
            } else if (key == "library-p.manual" && !imported.isEmpty()) {
                reply["value"] = QJsonArray{item("playlist", key), imported};
            } else {
                return 19;
            }
        } else if (operation == "detail" && args.at(0).toObject()["id"] == "library-p.denied") {
            reply["error"] = "SUBSCRIPTION";
            reply["status"] = 403;
        } else if (operation == "detail" && args.at(0).toObject()["id"] == "9001") {
            auto song = item("song", "9001");
            song["album"] = "Fixture album";
            song["albumID"] = "9002";
            song["audioVariants"] = QJsonArray{"lossless", "hi-res-lossless"};
            reply["value"] = QJsonArray{song, QJsonArray{}};
        } else if (operation == "detail" && args.at(0).toObject()["id"] == "9002") {
            auto album = item("album", "9002");
            album["description"] = "Album notes";
            reply["value"] = QJsonArray{album, QJsonArray{item("song", "9001"), item("song", "9003")}};
        } else if (operation == "detail" &&
                   args.at(0).toObject()["id"].toString().startsWith("library-large")) {
            const auto key = args.at(0).toObject()["id"].toString();
            auto playlist = item("playlist", key);
            QJsonArray rows;
            for (int i = 1; i <= 1800; ++i) {
                auto track = item("song", QString::number(i));
                track["title"] = QString(240, QChar(0x6D4B));
                rows.append(track);
            }
            reply["value"] = QJsonArray{playlist, rows};
            reply["v"] = 1;
            const auto bytes = QJsonDocument(reply).toJson(QJsonDocument::Compact);
            constexpr int width = 512 * 1024;
            if (bytes.size() <= 2 * width) {
                return 8;
            }
            for (qsizetype offset = 0; offset < bytes.size(); offset += width) {
                const bool corrupt = offset == width && key.endsWith("-bad");
                send({{"id", request["id"]},
                      {"offset", offset + int(corrupt)},
                      {"part", QString::fromLatin1(bytes.mid(offset, width).toBase64())},
                      {"last", offset + width >= bytes.size()}});
            }
            continue;
        } else if (operation == "userPlaylists") {
            if (args.size() != 1 || !args.at(0).isDouble()) {
                return 5;
            }
            auto own = item("playlist", "library-p.1");
            own["canAddTracks"] = true;
            if (importIndex) {
                auto original = item("playlist", "library-p.original");
                original["canAddTracks"] = true;
                QJsonArray rows{original};
                if (!imported.isEmpty()) {
                    auto manual = item("playlist", "library-p.manual");
                    manual["canAddTracks"] = true;
                    rows.append(manual);
                }
                reply["value"] = page(rows);
            } else if (qEnvironmentVariableIsSet("RHINE_TEST_WEB_INDEX")) {
                const int start = args.first().toInt();
                if (start != 0 && start != 50 && start != 100) {
                    return 12;
                }
                QJsonArray rows;
                for (int i = start; i < qMin(start + 50, 101); ++i) {
                    rows.append(item("playlist", "library-index." + QString::number(i)));
                }
                auto result = page(rows);
                // 服务端仅在第一个响应附带总数，后续附上按 offset 计算的下界。
                result["total"] = start == 0 ? 101 : start + rows.size();
                reply["value"] = result;
            } else if (args.first().toInt() == 0) {
                reply["value"] = page({own}, true);
            } else if (args.first().toInt() == 1) {
                reply["value"] = page({item("playlist", "library-p.2")});
            } else {
                return 6;
            }
        } else if (importIndex && (operation == "likedSongs" || operation == "likedAlbums")) {
            reply["value"] = page({});
        } else if (operation == "likedSongs" || operation == "likedAlbums") {
            const bool index = qEnvironmentVariableIsSet("RHINE_TEST_WEB_INDEX");
            const int start = args.at(0).toInt();
            const auto kind = operation == "likedSongs" ? "song" : "album";
            auto result = page({item(kind, QString::number(101 + start))});
            if (index) {
                if (start < 0 || start >= 3) {
                    return 13;
                }
                result["total"] = start == 0 ? 3 : start + 1;
            }
            reply["value"] = result;
        } else if (operation == "likedState") {
            if (args.at(0).toArray() == QJsonArray{"429"}) {
                reply["error"] = "RATE";
                reply["status"] = 429;
            } else {
                reply["value"] = QJsonObject{{"101", "not-subscribed"}};
            }
        } else if (operation == "subscriptionStatus") {
            const auto key = args.at(0).toString() + "/" + args.at(1).toString();
            reply["value"] = favorites.contains(key) ? "subscribed" : "not-subscribed";
        } else if (operation == "importTracks") {
            const auto command = args.at(0).toString();
            const auto payload = args.at(1).toObject();
            if (command == "cloud" || (command == "favorite" && payload["id"] == "101")) {
                reply["value"] = true;
            } else if (command == "favorite" && payload["id"] == "403") {
                reply["error"] = "DENIED";
            } else if (command == "library" && payload["ids"].toArray() == QJsonArray{"101"}) {
                reply["error"] = "SUBSCRIPTION";
                reply["status"] = 403;
            } else if (command == "favorite" && payload["id"] == "401") {
                reply["error"] = "DEVELOPER";
                reply["status"] = 401;
            } else if (command == "create" && payload["name"] == "Delayed") {
                pendingCreate = reply;
                pendingCreate["value"] = "library-p.delayed";
                continue;
            } else if (command == "create" && payload["name"] == "Manual") {
                reply["value"] = "library-p.manual";
            } else if (importIndex && command == "append" && payload["playlistID"] == "library-p.manual") {
                for (const auto &id : payload["ids"].toArray()) {
                    imported.append(item("song", id.toString()));
                }
                reply["value"] = true;
            } else if (command == "append" && payload["playlistID"] == "library-p.manual" &&
                       payload["ids"].toArray() == QJsonArray{"101"}) {
                reply["value"] = true;
            } else {
                reply["error"] = "INVALID_RESPONSE";
                reply["status"] = 422;
            }
        } else if (operation == "mutate") {
            const auto values = args.at(1).toObject();
            const auto key = values["kind"].toString() + "/" + values["id"].toString();
            if (args.first() == "setFavorite" &&
                (key == "album/32" || key == "playlist/pl.123" || key == "song/101")) {
                favorites.insert(key);
                reply["value"] = true;
            } else if (args.first() == "removeRating" && key == "song/101") {
                favorites.remove(key);
                reply["value"] = true;
            } else if (args.first() == "append" && values["pid"] == "library-p.1" &&
                       values["tracks"] == "101") {
                reply["value"] = true;
            } else if (args.first() == "setFavorite" && key == "song/999") {
                reply["value"] = true; // Apple 已受理，但始终未能确认。
            } else {
                reply["error"] = "UNSUPPORTED";
            }
        } else if (operation == "playback" || operation == "control") {
            const auto name = args.at(0).toString();
            if (operation == "control" && heldControls) {
                continue;
            }
            if (operation == "playback") {
                if (renewing && args != QJsonArray{"4711", 3210, true, .4}) {
                    return 14;
                }
                if (name == "999") {
                    continue;
                }
#ifdef Q_OS_WIN
                if (name == "998") {
                    return WindowsMusic::playbackExit("DRM");
                }
#endif
                sequence = 0;
                position = args.at(1).toDouble();
                playing = !args.at(2).toBool();
                volume = args.at(3).toDouble();
            } else if (name == "seek") {
                position = args.at(1).toDouble();
            } else if (name == "volume") {
                volume = args.at(1).toDouble();
            } else {
                playing = name == "resume";
            }
            if (position >= 120000) {
                playing = false;
            }
            QJsonObject state{{"playing", playing},         {"requested", playing},
                              {"seekable", true},           {"duration", renewing ? 120001 : 120000},
                              {"volume", volume},           {"position", position},
                              {"ended", position >= 120000}};
            renewing = false;
            QJsonObject update{
                {"event", "state"}, {"generation", generation}, {"seq", ++sequence}, {"state", state}};
            send(update);
            // 模拟迟到的重复状态及前一首结束。都不应覆盖最新进度或多次推进。
            state["ended"] = true;
            state["position"] = 987654;
            update["state"] = state;
            send(update);
            update["generation"] = generation - 1;
            update["seq"] = sequence + 1000;
            send(update);
            reply["value"] = true;
        } else if (operation == "logout") {
            reply["value"] = true;
        } else {
            reply["error"] = "UNSUPPORTED";
        }
        send(reply);
    }
}
