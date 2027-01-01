#include "../WindowsFrames.h"
#include "../WindowsProfile.h"
#include <QTemporaryDir>

namespace {
bool checkProfiles() {
    using WindowsMusic::Profile;
    QTemporaryDir root;
    Profile account, other, guest, invalid;
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!root.isValid() || invalid.open(root.path(), "../") || !account.open(root.path(), id) ||
        !guest.open(root.path(), {}) || guest.persistent() || !account.persistent()) {
        return false;
    }
    const auto unrelated = root.filePath("anonymous/" + id);
    if (!QDir().mkpath(unrelated)) {
        return false;
    }
    QString stale;
    {
        Profile interrupted;
        if (!interrupted.open(root.path(), {})) {
            return false;
        }
        stale = interrupted.folder;
    }
    return other.open(root.path(), QUuid::createUuid().toString(QUuid::WithoutBraces)) &&
           QFileInfo::exists(unrelated) && other.folder != account.folder &&
           account.folder == root.filePath(id) && QFileInfo::exists(account.folder) &&
           QFileInfo::exists(guest.folder) && !QFileInfo::exists(stale);
}
}

bool checkWebMusicFrames() {
    using namespace WindowsMusic;
    const QJsonObject account{{"authorized", true}, {"token", "private"}};
    if (exitError(playbackExit("DRM")) != "DRM" || exitError(playbackExit("private")) != "PLAYBACK" ||
        exitError(3) != "HOST" || exitError(-1) != "HOST" || !checkProfiles() ||
        response(1, "account", {{"value", account}})["value"].toObject() !=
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
