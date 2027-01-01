#include "AppleImportSession.h"
#include "Host.h"
#include "MusicLibrary.h"
#include <QPointer>
#if defined(Q_OS_IOS) && defined(RHINE_MUSICKIT)
#include <QUuid>
#include <memory>

extern "C" void rhineMusicImportScope(const char *key, bool begin);
#endif

namespace AppleMusic {
namespace {
const auto Login = QStringLiteral("请先授权访问 Apple Music。");

#if defined(Q_OS_IOS) && defined(RHINE_MUSICKIT)
// 只由主线程上的进度回调持有。完成、取消、账号失效及析构都会释放原生歌单。
struct NativeImportScope {
    const QByteArray key = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
    NativeImportScope() {
        rhineMusicImportScope(key.constData(), true);
    }
    ~NativeImportScope() {
        rhineMusicImportScope(key.constData(), false);
    }
};
#endif
}

ImportSession::ImportSession(MusicLibrary &library, std::function<void()> reset) : m_library(library) {
    connect(&library, &MusicLibrary::invalidated, this, [this, reset = std::move(reset)] {
        if (m_current && !m_current()) {
            m_current = {};
            m_dirty = false;
            m_task.cancel();
            reset();
        }
    });
}

bool ImportSession::bind() {
    if (!m_library.isAppleMusic() || m_library.uid.isEmpty() || m_library.accountExpired ||
        !m_library.host->authenticated()) {
        return false;
    }
    m_current = [this, valid = m_library.validAccountSource(m_library.accountGeneration()),
                 uid = m_library.uid] {
        return valid() && m_library.isAppleMusic() && !m_library.accountExpired && m_library.uid == uid;
    };
    return true;
}

void ImportSession::refresh() {
    if (!m_current || !m_current()) {
        return;
    }
    m_dirty = false;
    m_library.refreshAfterAppleImport();
}

void ImportSession::request(const QString &operation, const QJsonArray &args, Reply reply) {
    if (!m_current || !m_current()) {
        reply({{"code", 401}, {"authExpired", true}, {"message", Login}});
        return;
    }
    const auto action = args.at(0).toString();
    const bool write =
        operation == "importTracks" && action != "cloud" && action != "isrc" && action != "search";
    m_dirty |= write;
    const QJsonObject values{{"args", args}, {"_bypassCache", true}, {"_appleProfile", m_library.uid}};
    m_library.host->requestJson(
        "/native/" + m_library.provider + "/" + operation, values,
        [owner = QPointer(this), valid = m_current, write,
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
         playlist = action == "append" ? args.at(1).toObject()["playlistID"].toString() : QString(),
#endif
         reply = std::move(reply)](QJsonObject result, QString error) {
            if (!owner || !valid()) {
                return;
            }
            auto body = result["body"].toObject();
            if (result["failureReason"] == "auth.required") {
                // 宿主在解析期间退出时只需重新核验原档案，不能把所有歌曲标为未匹配。
                body = {{"code", 401}, {"message", "请重新连接 Apple Music 后重试。"}};
            } else if (body.isEmpty() || !error.isEmpty()) {
                body = {{"code", 503},
                        {"message", error.isEmpty() ? QStringLiteral("Apple Music 请求失败。") : error}};
            }
            // 取消不能撤回已提交的 POST。收据迟到时只刷新原账号，绝不继续执行下一首。
            if (write) {
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
                if (!playlist.isEmpty() && body["code"] == 200 && body["value"] == true) {
                    owner->m_library.queueWebImportPlaylist(playlist);
                }
#endif
                owner->m_dirty = true;
                if (!owner->running()) {
                    owner->refresh();
                }
            }
            reply(body);
        });
}

void ImportSession::search(const QString &term, Reply reply) {
    if (!bind()) {
        reply({{"code", 401}, {"message", Login}});
        return;
    }
    request("search", {term, "song", 0}, std::move(reply));
}

void ImportSession::start(QJsonObject options, Reply update, PlaylistImport::Load load) {
    if (running()) {
        return;
    }
    if (!bind()) {
        update({{"phase", "failed"}, {"message", Login}});
        return;
    }
    options["profile"] = m_library.uid;
    options["addFavoriteToLibrary"] = m_library.host->preference("apple-add-favorite-songs") == "on";
    options["addPlaylistToLibrary"] = m_library.host->preference("apple-add-playlist-songs") == "on";
    PlaylistImport::Dispatch dispatch = [this](QString operation, QJsonArray args, Reply done) {
        request(operation, args, std::move(done));
    };
#if defined(Q_OS_IOS) && defined(RHINE_MUSICKIT)
    const auto scope = std::make_shared<NativeImportScope>();
    dispatch = [send = std::move(dispatch),
                key = QString::fromLatin1(scope->key)](QString operation, QJsonArray args, Reply done) {
        if (operation == "importTracks" && (args.at(0) == "create" || args.at(0) == "appendNative")) {
            auto payload = args.at(1).toObject();
            payload["importID"] = key;
            args[1] = payload;
        }
        send(std::move(operation), std::move(args), std::move(done));
    };
    update = [scope, notify = std::move(update)](QJsonObject event) { notify(std::move(event)); };
#endif
    m_task.start(
        std::move(options), std::move(dispatch),
        [this, update = std::move(update)](QJsonObject event) {
            if (!m_current || !m_current()) {
                return;
            }
            if (event["phase"] != "running" && m_dirty) {
                refresh();
            }
            update(event);
        },
        std::move(load));
}
}
