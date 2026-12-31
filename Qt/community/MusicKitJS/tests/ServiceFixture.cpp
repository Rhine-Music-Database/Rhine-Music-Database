// 仅离线组件测试使用。沿用产品进程的相对目录和 stdin/stdout 协议，不装进应用包。
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace {
QJsonObject item(const QString &kind, const QString &id) {
    return {{"kind", kind},
            {"provider", "apple.web"},
            {"id", id},
            {"key", "apple.web:" + kind + ":" + id},
            {"title", "Fixture " + id},
            {"artist", "Artist"},
            {"duration", 120000},
            {"catalogId", id}};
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
    bool offline = qEnvironmentVariableIsSet("RHINE_TEST_WEB_OFFLINE");
    int sequence = 0;
    bool playing = false;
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
            if (!profile) {
                return 3;
            }
            if (operation == "loginBegin") {
                expired = false;
            }
            if (offline && operation == "account") {
                offline = false;
                reply["error"] = "NETWORK";
            } else if (expired) {
                reply["error"] = "AUTH";
            } else {
                reply["value"] = QJsonObject{{"authorized", true}, {"uid", "not-a-real-user"}};
            }
        } else if (operation == "search") {
            const auto term = args.at(0).toString();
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
            if (term == "token") {
                reply["error"] = "DEVELOPER";
            } else {
                reply["value"] = page({item("song", "101"), item("song", "102")});
            }
        } else if (operation == "detail" &&
                   args.at(0).toObject()["id"].toString().startsWith("library-large")) {
            const auto key = args.at(0).toObject()["id"].toString();
            auto playlist = item("playlist", key);
            playlist["appleFavorites"] = args.at(0).toObject()["appleFavorites"];
            QJsonArray rows, ids;
            for (int i = 1; i <= 1800; ++i) {
                auto track = item("song", QString::number(i));
                track["title"] = QString(240, QChar(0x6D4B));
                rows.append(track);
                ids.append(QString::number(i));
            }
            reply["value"] = QJsonArray{playlist, rows, ids};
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
            own["owned"] = true;
            own["canAddTracks"] = true;
            if (qEnvironmentVariableIsSet("RHINE_TEST_WEB_INDEX")) {
                const int start = args.first().toInt();
                if (start != 0 && start != 50) {
                    return 12;
                }
                QJsonArray rows;
                for (int i = start; i < qMin(start + 50, 51); ++i) {
                    rows.append(item("playlist", "library-index." + QString::number(i)));
                }
                reply["value"] = page(rows, start == 0);
            } else if (args.first().toInt() == 0) {
                reply["value"] = page({own}, true);
            } else if (args.first().toInt() == 1) {
                reply["value"] = page({item("playlist", "library-p.2")});
            } else {
                return 6;
            }
        } else if (operation == "likedSongs" || operation == "likedAlbums") {
            reply["value"] = page({item(operation == "likedSongs" ? "song" : "album", "101")});
        } else if (operation == "likedState") {
            reply["value"] = QJsonObject{{"101", "not-subscribed"}};
        } else if (operation == "subscriptionStatus") {
            reply["value"] = "not-subscribed";
        } else if (operation == "mutate") {
            const auto values = args.at(1).toObject();
            if ((args.first() == "/album/sub" && values["id"] == "32" && values["t"] == 1) ||
                (args.first() == "/playlist/subscribe" && values["id"] == "pl.123" && values["t"] == 1)) {
                reply["value"] = QJsonObject{{"state", "subscribed"}};
            } else if (args.first() == "/like" && values["id"] == "101" && values["like"] == true) {
                reply["value"] = QJsonObject{{"state", "subscribed"}};
            } else if (args.first() == "/like" && values["id"] == "101" && values["like"] == false) {
                reply["value"] = QJsonObject{{"state", "not-subscribed"}};
            } else if (args.first() == "/playlist/tracks" && values["pid"] == "library-p.1" &&
                       values["op"] == "add" && values["tracks"] == "101") {
                reply["value"] = QJsonObject{{"applied", true}};
            } else {
                reply["error"] = "UNCONFIRMED";
            }
        } else if (operation == "playback" || operation == "control") {
            const auto name = args.at(0).toString();
            if (operation == "playback") {
                if (name == "999") {
                    continue;
                }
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
            QJsonObject state{{"playing", playing},         {"requested", playing}, {"seekable", true},
                              {"duration", 120000},         {"volume", volume},     {"position", position},
                              {"ended", position >= 120000}};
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
