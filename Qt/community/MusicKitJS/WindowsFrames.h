#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

namespace WindowsMusic {
inline constexpr int FrameLimit = 1024 * 1024;
inline constexpr auto Page = "http://127.0.0.1:18769/";

inline bool loginUrl(const QString &text) {
    if (text == "about:blank") {
        return true;
    }
    const QUrl url(text, QUrl::StrictMode);
    const auto host = url.host();
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty() && url.port(443) == 443 &&
           (host == "apple.com" || host.endsWith(".apple.com") || host == "apple.com.cn" ||
            host.endsWith(".apple.com.cn"));
}

inline QString safeError(const QJsonValue &input) {
    static const QStringList codes{
        "AUTH",      "CANCELLED",        "DENIED", "SUBSCRIPTION", "DRM",  "NO_CATALOG",  "UNAVAILABLE",
        "NETWORK",   "TIMEOUT",          "RATE",   "SIZE",         "HOST", "UNSUPPORTED", "PLAYBACK",
        "DEVELOPER", "INVALID_RESPONSE", "SESSION"};
    return codes.contains(input.toString()) ? input.toString() : QStringLiteral("HOST");
}

// SDK 无法停止时必须立即结束宿主。退出码独立于管道回包，避免覆盖首次播放错误。
inline constexpr int PlaybackExit = 40;
inline const QStringList PlaybackErrors{"PLAYBACK", "DRM",         "SUBSCRIPTION", "UNAVAILABLE",
                                        "NETWORK",  "TIMEOUT",     "DENIED",       "DEVELOPER",
                                        "RATE",     "STOP_FAILED", "STOP_TIMEOUT"};

inline int playbackExit(const QJsonValue &reason) {
    const int index = PlaybackErrors.indexOf(reason.toString());
    return PlaybackExit + (index < 0 ? 0 : index);
}

inline QString exitError(int code) {
    if (code >= PlaybackExit && code < PlaybackExit + PlaybackErrors.size()) {
        return PlaybackErrors.at(code - PlaybackExit);
    }
    return QStringLiteral("HOST");
}

// 与原生 WebKit 宿主保持同一管道协议。账号和播放回复绝不透传 SDK 对象。
inline QJsonObject response(qint64 id, const QString &operation, const QJsonObject &result) {
    QJsonObject reply{{"v", 1}, {"id", id}};
    const auto value = result["value"];
    if (result.contains("error") || value.isUndefined()) {
        reply["error"] = safeError(result["error"]);
        const int status = result["status"].toInt();
        const bool write = operation == "importTracks";
        const bool rating = operation == "likedState";
        const bool read = operation == "userPlaylists" || operation == "detail";
        if (((write || rating || read) && (status == 401 || status == 403)) ||
            ((write || rating) && (status == 429 || status == 500 || status == 502 || status == 503)) ||
            (write && (status == 400 || status == 404 || status == 422))) {
            reply["status"] = status;
        }
    } else if (operation == "account" || operation == "loginBegin") {
        reply["value"] = QJsonObject{{"authorized", value.toObject()["authorized"].toBool()}};
    } else if (operation == "playback" || operation == "control" || operation == "logout") {
        reply["value"] = value.toBool();
    } else {
        reply["value"] = value;
    }
    return reply;
}

inline QJsonObject playbackState(const QJsonObject &input) {
    QJsonObject state;
    for (const auto *key :
         {"playing", "requested", "buffering", "seekable", "position", "duration", "volume", "ended"}) {
        if (input[key].isBool() || input[key].isDouble()) {
            state[key] = input[key];
        }
    }
    if (!input["error"].toString().isEmpty()) {
        state["error"] = safeError(input["error"]);
    }
    return state;
}

// 大目录先编码再分片，允许在 UTF-8 字符中间切分。
template <class Write> void writeFrame(const QJsonObject &message, bool allowParts, Write write) {
    const auto bytes = QJsonDocument(message).toJson(QJsonDocument::Compact);
    if (bytes.size() <= FrameLimit) {
        write(bytes);
        return;
    }
    if (!allowParts || bytes.size() > 32 * FrameLimit) {
        const QJsonObject error{{"v", 1}, {"id", message["id"]}, {"error", "SIZE"}};
        write(QJsonDocument(error).toJson(QJsonDocument::Compact));
        return;
    }
    for (int offset = 0; offset < bytes.size(); offset += FrameLimit / 2) {
        const auto part = bytes.mid(offset, FrameLimit / 2);
        const QJsonObject frame{{"v", 1},
                                {"id", message["id"]},
                                {"offset", offset},
                                {"part", QString::fromLatin1(part.toBase64())},
                                {"last", offset + part.size() == bytes.size()}};
        write(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
}
}
