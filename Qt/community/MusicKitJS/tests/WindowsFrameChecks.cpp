#include "../WindowsFrames.h"

bool checkWebMusicFrames() {
    using namespace WindowsMusic;
    const QJsonObject account{{"authorized", true}, {"token", "private"}};
    if (response(1, "account", {{"value", account}})["value"].toObject() !=
            QJsonObject{{"authorized", true}} ||
        !playbackState(account).isEmpty() || !loginUrl("https://idmsa.apple.com/appleauth/auth") ||
        !loginUrl("https://music.apple.com.cn/") || loginUrl("https://apple.com.example.org/") ||
        loginUrl("https://user@apple.com/") || loginUrl("https://apple.com:8080/") || loginUrl(Page)) {
        return false;
    }
    for (const auto code : {400, 401, 403, 404, 422, 429, 500, 502, 503}) {
        const QJsonObject error{{"error", "private"}, {"status", code}};
        const auto write = response(1, "importTracks", error);
        if (write["error"] != "HOST" || write["status"] != code ||
            response(2, "account", error).contains("status") ||
            response(3, "detail", error).contains("status") != (code == 401 || code == 403)) {
            return false;
        }
    }
    const QJsonObject large{{"v", 1}, {"id", 7}, {"value", QString(FrameLimit, QChar(0x6D4B))}};
    QByteArray joined;
    bool valid = true;
    bool last = false;
    writeFrame(large, true, [&](const QByteArray &bytes) {
        const auto part = QJsonDocument::fromJson(bytes).object();
        valid &= !last && bytes.size() <= FrameLimit && part["offset"].toInteger() == joined.size();
        joined += QByteArray::fromBase64(part["part"].toString().toLatin1());
        last = part["last"].toBool();
    });
    return valid && last && QJsonDocument::fromJson(joined).object() == large;
}
