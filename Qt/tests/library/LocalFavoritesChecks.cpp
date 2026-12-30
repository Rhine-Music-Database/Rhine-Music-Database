#include "../support/QtTestDiscovery.h"
#include "AppStorage.h"
#include "Glyphs.h"
#include "Host.h"
#include "LocalMusicLibrary.h"
#include "MusicData.h"
#include "MusicLibrary.h"
#include "NativeHud.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <memory>

namespace {

bool expect(bool condition, bool &ok, const QString &message) {
    if (!condition) {
        qCritical().noquote() << message;
        ok = false;
    }
    return condition;
}

bool waitFor(const std::function<bool()> &ready, int timeout = 15000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
        QThread::msleep(4);
    }
    QCoreApplication::processEvents();
    return ready();
}

QByteArray chunk(const char *name, const QByteArray &payload) {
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

QByteArray wave(const QByteArray &title) {
    QByteArray format;
    QDataStream stream(&format, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(1) << quint16(1) << quint32(8000) << quint32(16000) << quint16(2) << quint16(16);
    QByteArray samples;
    QDataStream pcm(&samples, QIODevice::WriteOnly);
    pcm.setByteOrder(QDataStream::LittleEndian);
    for (int i = 0; i < 8000; ++i) {
        pcm << qint16(120 * std::sin(i * 440.0 * 2 * 3.141592653589793 / 8000));
    }
    const auto info = QByteArray("INFO") + chunk("INAM", title + '\0') +
                      chunk("IART", QByteArray("Fixture Artist\0", 15)) +
                      chunk("IPRD", QByteArray("Fixture Album\0", 14));
    return chunk("RIFF", QByteArray("WAVE") + chunk("fmt ", format) + chunk("LIST", info) +
                             chunk("data", samples));
}

bool writeFile(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QJsonObject readObject(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

QStringList stringList(const QJsonValue &value) {
    QStringList result;
    for (const auto &entry : value.toArray()) {
        result.append(entry.toString());
    }
    return result;
}

QStringList ids(const QJsonArray &items) {
    QStringList result;
    for (const auto &value : items) {
        result.append(value.toObject().value("id").toString());
    }
    return result;
}

QStringList titles(const QJsonArray &items) {
    QStringList result;
    for (const auto &value : items) {
        result.append(value.toObject().value("title").toString());
    }
    return result;
}

QJsonObject findByTitle(const QJsonArray &items, const QString &title) {
    for (const auto &value : items) {
        if (value.toObject().value("title").toString() == title) {
            return value.toObject();
        }
    }
    return {};
}

QJsonObject getHit(const QJsonArray &hits, const QString &action) {
    for (const auto &entry : hits) {
        const auto hit = entry.toObject();
        if (hit.value("action").toString() == action) {
            return hit;
        }
    }
    return {};
}

bool hasFilledHeart(const NativeHud &hud) {
    const QString heart = QStringLiteral("M 12 24 L 0 12 L 0 5 L 5 0 L 10 0 L 12 3 L 14 0 L 19 0 L 24 5 L 24 12 Z");
    for (const auto &value : hud.commands) {
        const auto command = value.toArray();
        if (command.size() > 1 && command.at(0) == "fill-path" && command.at(1) == heart) {
            return true;
        }
    }
    return false;
}

QJsonObject likedPlaylist(const MusicLibrary &music) {
    for (const auto &value : music.lists[2]) {
        const auto item = value.toObject();
        if (item.value("kind").toString() == "playlist" && item.value("title").toString() == "喜欢的歌曲") {
            return item;
        }
    }
    return {};
}

QString collectionsPath() {
    return AppStorage::dataDirectory() + "/collections/local.json";
}

void resetCollections() {
    QDir(AppStorage::dataDirectory() + "/collections").removeRecursively();
}

struct Rig {
    Host host;
    MusicLibrary *music = nullptr;
    NativeHud *hud = nullptr;
    QStringList requests;
    QStringList ids;
    QJsonObject alpha;
    QJsonObject beta;
    QJsonObject gamma;
    QJsonObject delta;
    double time = 10;

    Rig(const QString &root, Glyphs *glyphs, const QJsonObject &content, const QString &indexDir,
        const QStringList &files)
        : host(root, false) {
        host.setPreference("provider", "local");
        host.fixture = [this](QString route, QJsonObject) {
            requests.append(route);
            return QJsonObject{{"body", QJsonObject{{"code", 200}, {"value", QJsonObject{}}}}};
        };
        music = new MusicLibrary(&host, content);
        hud = new NativeHud(&host, glyphs, music, {});
        music->provider = "local";
        music->providerVariant.clear();
        music->api.provider = "local";
        music->uid.clear();
        music->status.clear();
        music->hasMore.fill(false);
        hud->reduced = true;
        const auto previousTemporary = music->local->property("storage").toString();
        Q_UNUSED(previousTemporary);
        music->local = std::make_unique<LocalMusicLibrary>(indexDir, false);
        QObject::connect(music->local.get(), &LocalMusicLibrary::changed, music, [this] {
            if (music->isLocal()) {
                music->refreshLocal();
            }
        });
        music->importLocal(files);
        waitFor([this] { return !music->local->busy && music->local->songs().size() == 4; });
        music->refreshLocal();
        music->refreshArchive();
        const auto songs = music->local->songs();
        ids = ::ids(songs);
        alpha = findByTitle(songs, "Alpha");
        beta = findByTitle(songs, "Beta");
        gamma = findByTitle(songs, "Gamma");
        delta = findByTitle(songs, "Delta");
        requests.clear();
    }
    ~Rig() {
        delete hud;
        delete music;
    }
    // 原生档案按追加顺序保存（旧→新）；LocalCollections::likedIDs() 与界面反转为新→旧。
    QStringList likedOnDisk() const { return stringList(readObject(collectionsPath()).value("liked")); }
    void draw(double width = 1920.) {
        const QJsonObject frame{{"mode", "detail"}, {"detail", 1}, {"selected", 12}};
        hud->draw(frame, width, time++);
    }
};

bool sameIds(const QJsonArray &items, const QStringList &expected) {
    return ids(items) == expected && titles(items) == QStringList({"Alpha", "Beta", "Gamma", "Delta"}).mid(0, expected.size());
}

void checkLocalLikeCore(const QString &root, Glyphs *glyphs, const QJsonObject &content,
                        const QString &songDir, const QStringList &files, bool &ok) {
    resetCollections();
    {
        Rig rig(root, glyphs, content, songDir + "/index-core-a", files);
        auto &music = *rig.music;
        auto &hud = *rig.hud;
        const auto a = rig.alpha.value("id").toString();
        const auto b = rig.beta.value("id").toString();
        const auto c = rig.gamma.value("id").toString();
        expect(!a.isEmpty() && !b.isEmpty() && !c.isEmpty() && rig.ids.size() == 4, ok,
               "Local fixture did not index four distinct WAV songs");
        expect(music.lists[1].size() == 4 && !music.likedIDs.has_value(), ok,
               "Fresh local library must keep all songs in lists[1] without synthetic likedIDs");
        expect(music.canMutate("/like") && !music.canMutate("/playlist/create") &&
                   !music.canMutate("/playlist/name/update") && !music.canMutate("/playlist/delete") &&
                   !music.canMutate("/album/sub") && !music.canMutate("/playlist/tracks") &&
                   !music.canMutate("/unknown") && !music.editable(),
               ok, "Local mutation permissions must allow only /like and keep editable() false");
        const auto initialLiked = music.songLiked(rig.alpha);
        expect(initialLiked.has_value() && !initialLiked.value(), ok,
               "Local songLiked before liking was not an explicit false");

        rig.requests.clear();
        music.like(rig.alpha);
        expect(music.status == "已加入喜欢的歌曲", ok,
               QString("First local like did not set success status: ") + music.status);
        expect(rig.requests.isEmpty(), ok, "Local like issued an online request: " + rig.requests.join(", "));
        expect(rig.likedOnDisk() == QStringList{a}, ok,
               "First local like did not persist the song in collections/local.json");
        expect(!music.likedIDs.has_value() && sameIds(music.lists[1], rig.ids), ok,
               "Local like leaked into synthetic likedIDs or changed the all-songs lane");
        const auto liked = music.songLiked(rig.alpha);
        expect(liked.has_value() && liked.value() && music.songLiked(rig.beta).has_value() &&
                   !music.songLiked(rig.beta).value(), ok, "Local songLiked did not reflect the new favorite");
        auto favorite = likedPlaylist(music);
        expect(favorite.value("kind").toString() == "playlist" && favorite.value("trackCount").toInt() == 1 &&
                   music.lists[2].first().toObject().value("title").toString() == "喜欢的歌曲",
               ok, "Local like did not expose a leading 喜欢的歌曲 playlist with trackCount 1");
        expect(!music.hidePlaylist(favorite) && !likedPlaylist(music).isEmpty(), ok,
               "The synthetic local favorites playlist was treated as a hideable user playlist");

        rig.requests.clear();
        music.like(rig.beta);
        expect(music.status == "已加入喜欢的歌曲" && rig.requests.isEmpty(), ok,
               "Second local like failed or used the network");
        expect(rig.likedOnDisk() == QStringList{a, b}, ok,
               "Local favorites were not appended in storage order after liking Beta");
        favorite = likedPlaylist(music);
        expect(favorite.value("trackCount").toInt() == 2 && !music.likedIDs.has_value() &&
                   music.lists[1].size() == 4, ok, "Favorite count or all-songs lane drifted after the second like");

        music.player.current = rig.alpha;
        music.current = rig.alpha;
        hud.action("music:like-current");
        expect(music.status == "已从喜欢的歌曲移除" && rig.likedOnDisk() == QStringList{b}, ok,
               "HUD current-song action did not cancel the local favorite");
        const auto afterCancel = music.songLiked(rig.alpha);
        expect(afterCancel.has_value() && !afterCancel.value() && !music.likedIDs.has_value(), ok,
               "Cancelling a local favorite did not update songLiked or leaked likedIDs");
        expect(likedPlaylist(music).value("trackCount").toInt() == 1 && music.lists[1].size() == 4, ok,
               "Cancelling a favorite did not refresh the synthetic list and all-songs lane");

        rig.requests.clear();
        hud.action("music:like-current");
        expect(music.status == "已加入喜欢的歌曲" && rig.likedOnDisk() == QStringList{b, a}, ok,
               "Re-liking after cancellation did not move the favorite to the newest position");
        expect(likedPlaylist(music).value("trackCount").toInt() == 2 && !music.likedIDs.has_value(), ok,
               "Re-liking did not refresh the trackCount or leaked synthetic likedIDs");

        const auto persistedBeforeInvalid = QByteArray::number(rig.likedOnDisk().size());
        auto bad = rig.alpha;
        bad["id"] = "";
        music.like(bad);
        bad = rig.alpha;
        bad["kind"] = "album";
        music.like(bad);
        bad = rig.alpha;
        bad["provider"] = "siren";
        music.like(bad);
        bad = rig.alpha;
        bad["id"] = "missing-local-song";
        music.like(bad);
        expect(rig.likedOnDisk() == QStringList{b, a} && rig.likedOnDisk().size() == persistedBeforeInvalid.toInt(),
               ok, "An invalid local like request changed collections/local.json");
        expect(likedPlaylist(music).value("trackCount").toInt() == 2 && !music.likedIDs.has_value() &&
                   music.songLiked(rig.gamma).has_value() && !music.songLiked(rig.gamma).value(), ok,
               "An invalid local like request changed in-memory favorites or likedIDs");
        expect(rig.requests.isEmpty(), ok, "Invalid local like requests unexpectedly used the network");

        // PlayerBar state is observed through its real hit labels before and after liking Gamma.
        music.player.current = rig.gamma;
        music.current = rig.gamma;
        hud.draw(QJsonObject{{"mode", "detail"}, {"detail", 1}}, 1920., rig.time++);
        auto playerHit = getHit(hud.hits, "music:like-current");
        const auto playerActions = [&hud] {
            QStringList actions;
            for (const auto &entry : hud.hits) {
                const auto action = entry.toObject().value("action").toString();
                if (action.contains("like", Qt::CaseInsensitive) || action.startsWith("player:")) {
                    actions.append(action + "=" + entry.toObject().value("label").toString());
                }
            }
            return actions.join("|");
        };
        expect(!playerHit.isEmpty() && playerHit.value("label").toString() == "喜欢当前歌曲", ok,
               "Desktop PlayerBar did not enable the unliked local favorite action with the correct label");
        hud.draw(QJsonObject{{"mode", "detail"}, {"detail", 1}}, 393. * 1080 / 852, rig.time++);
        const auto responsiveLike = getHit(hud.hits, "music:like");
        expect(!responsiveLike.isEmpty() && responsiveLike.value("label").toString() == "♡ 喜欢" && !hasFilledHeart(hud), ok,
               "Responsive song page did not expose an enabled, unfilled local favorite action: " +
                   QString::fromUtf8(QJsonDocument(responsiveLike).toJson(QJsonDocument::Compact)) +
                   " filled=" + (hasFilledHeart(hud) ? "1" : "0") + " actions=" + playerActions());
        music.like(rig.gamma);
        expect(rig.likedOnDisk() == QStringList{b, a, c} && music.likedIDs.has_value() == false, ok,
               "Liking Gamma did not append it to the local favorites storage");
        music.like(rig.gamma);
        expect(rig.likedOnDisk() == QStringList{b, a}, ok, "Second cancellation of Gamma did not restore persistence");
        // The second like above toggled Gamma off; the next one leaves [Gamma, Alpha, Beta] for restart.
        music.like(rig.gamma);
        rig.draw();
        playerHit = getHit(hud.hits, "music:like-current");
        expect(!playerHit.isEmpty() && playerHit.value("label").toString() == "取消喜欢当前歌曲", ok,
               "Desktop PlayerBar did not expose cancellation for a liked local song");
        rig.draw(393. * 1080 / 852);
        const auto responsiveLiked = getHit(hud.hits, "music:like");
        expect(!responsiveLiked.isEmpty() && responsiveLiked.value("label").toString() == "♥ 已喜欢" && hasFilledHeart(hud), ok,
               "Responsive song page did not show the filled heart for a liked local song: " +
                   QString::fromUtf8(QJsonDocument(responsiveLiked).toJson(QJsonDocument::Compact)) +
                   " filled=" + (hasFilledHeart(hud) ? "1" : "0") + " actions=" + playerActions());
        expect(rig.likedOnDisk() == QStringList{b, a, c}, ok,
               "Local favorite append-only storage after the final relaunch preparation was incorrect");
    }
    {
        Rig reopened(root, glyphs, content, songDir + "/index-core-b", files);
        auto &music = *reopened.music;
        const auto a = reopened.alpha.value("id").toString();
        const auto b = reopened.beta.value("id").toString();
        const auto c = reopened.gamma.value("id").toString();
        expect(reopened.likedOnDisk() == QStringList{b, a, c}, ok,
               "Restart fixture did not keep the local favorites raw storage order");
        expect(music.lists[2].first().toObject().value("title").toString() == "喜欢的歌曲" &&
                   likedPlaylist(music).value("trackCount").toInt() == 3,
               ok, "A fresh MusicLibrary did not restore the local favorites playlist from local.json without session data");
        const auto cState = music.songLiked(reopened.gamma);
        const auto aState = music.songLiked(reopened.alpha);
        const auto bState = music.songLiked(reopened.beta);
        expect(cState.has_value() && cState.value() && aState.has_value() && aState.value() &&
                   bState.has_value() && bState.value(), ok,
               "Restored local favorites were not reflected by songLiked");
        expect(!music.likedIDs.has_value() && music.lists[1].size() == 4, ok,
               "Restoring local favorites filled likedIDs or replaced the local all-songs lane");
        const auto item = likedPlaylist(music);
        expect(music.openArchiveCollection(item, false) && music.directory && ids(music.directory->songs) == QStringList{c, a, b}, ok,
               "Opening the restored favorites did not expose songs in newest-first order");
        music.leaveDirectory(false);
        music.directory.reset();
    }
}

void checkLocalLikeWriteFailure(const QString &root, Glyphs *glyphs, const QJsonObject &content,
                                const QString &songDir, const QStringList &files, bool &ok) {
    resetCollections();
    Rig rig(root, glyphs, content, songDir + "/index-failure", files);
    auto &music = *rig.music;
    const auto a = rig.alpha.value("id").toString();
    const auto c = rig.gamma.value("id").toString();
    music.like(rig.alpha);
    expect(rig.likedOnDisk() == QStringList{a}, ok, "Write-failure fixture could not first persist Alpha");
    const auto jsonPath = collectionsPath();
    QFile::remove(jsonPath);
    QDir().mkpath(jsonPath);
    const auto beforeItem = likedPlaylist(music);
    rig.requests.clear();
    music.like(rig.alpha);
    expect(music.status == "无法写入本地收藏", ok,
           QString("Local cancel with unwritable storage did not report failure: ") + music.status);
    expect(music.songLiked(rig.alpha).value_or(false) && likedPlaylist(music).value("trackCount").toInt() == 1 &&
               music.lists[1].size() == 4, ok,
           "A failed local cancel changed in-memory favorite state or the all-songs lane");
    expect(QDir(jsonPath).exists() && !QFileInfo(jsonPath).isFile(), ok,
           "A failed local cancel replaced the blocked collections storage path");
    music.like(rig.gamma);
    expect(music.status == "无法写入本地收藏", ok,
           QString("Local like with unwritable storage did not report failure: ") + music.status);
    expect(music.songLiked(rig.gamma).has_value() && !music.songLiked(rig.gamma).value() &&
               likedPlaylist(music).value("trackCount").toInt() == 1, ok,
           "A failed local like left Gamma in memory even though persistence failed");
    expect(rig.requests.isEmpty(), ok, "Write-failure local favorite attempts used the network");
    expect(beforeItem.value("title").toString() == "喜欢的歌曲", ok,
           "The favorites playlist disappeared before the write-failure checks");
    QDir(jsonPath).removeRecursively();
}

void checkLocalFavoritesCollectionUi(const QString &root, Glyphs *glyphs, const QJsonObject &content,
                                     const QString &songDir, const QStringList &files, bool &ok) {
    resetCollections();
    {
        Rig rig(root, glyphs, content, songDir + "/index-ui", files);
        auto &music = *rig.music;
        auto &hud = *rig.hud;
        const auto a = rig.alpha.value("id").toString();
        const auto b = rig.beta.value("id").toString();
        const auto c = rig.gamma.value("id").toString();
        music.like(rig.alpha);
        music.like(rig.beta);
        const auto item = likedPlaylist(music);
        expect(item.value("kind").toString() == "playlist" && item.value("trackCount").toInt() == 2, ok,
               "Favorites collection prereq failed before opening the directory");
        const auto itemId = item.value("id").toString();

        music.openArchiveCollection(item, false);
        expect(music.directory && music.directory->item.value("id").toString() == itemId &&
                   ids(music.directory->songs) == QStringList{b, a}, ok,
               "openArchiveCollection did not open the local favorites in newest-first order");
        expect(music.playDirectoryIndex(0) && music.player.current.value("id").toString() == b, ok,
               "Playing the first local-favorite directory row did not select the newest favorite, Beta");
        expect(ids(music.player.queue.items()) == QStringList{b, a}, ok,
               "Directory playback did not queue the local-favorite rows newest-first");
        music.player.stop();
        music.leaveDirectory(false);
        music.directory.reset();

        music.enterDirectory(item);
        expect(music.directory && ids(music.directory->songs) == QStringList{b, a}, ok,
               "enterDirectory did not recognize the local favorites collection");
        hud.draw(QJsonObject{{"mode", "archive"}}, 1920., rig.time++);
        hud.action("music:result:2:0");
        expect(music.directory && ids(music.directory->songs) == QStringList{b, a}, ok,
               "HUD music:result:2:0 did not open the local favorites collection");
        music.directory.reset();

        music.selectResult(0, 2, true);
        expect(music.directory && ids(music.directory->songs) == QStringList{b, a}, ok,
               "selectResult did not open the local favorites collection");
        music.leaveDirectory(false);
        music.directory.reset();

        music.player.current = rig.gamma;
        music.like(rig.gamma);
        music.playCollection(likedPlaylist(music));
        expect(music.player.current.value("id").toString() == c, ok,
               "Title playback of the local favorites did not start the newest favorite");
        expect(ids(music.player.queue.items()) == QStringList{c, b, a}, ok,
               "Title playback of the local favorites did not queue every favorite newest-first");
        music.player.stop();

        const auto enterItem = likedPlaylist(music);
        music.directory.reset();
        music.enterDirectory(enterItem);
        const auto openedBefore = music.directory ? ids(music.directory->songs) : QStringList{};
        const auto enteredItem = music.directory ? music.directory->item : QJsonObject{};
        expect(openedBefore == QStringList{c, b, a}, ok,
               "Open favorites directory did not contain the three liked songs newest-first: " +
                   openedBefore.join(",") + " expected=" + QStringList{c, b, a}.join(",") +
                   " enterItem=" + enterItem.value("id").toString() + "/" + enterItem.value("title").toString() +
                   "/" + QString::number(enterItem.value("trackCount").toInt()) +
                   " dirItem=" + enteredItem.value("id").toString() + "/" + enteredItem.value("title").toString() +
                   "/" + QString::number(enteredItem.value("trackCount").toInt()) +
                   " provider=" + music.provider + " local=" + (music.isLocal() ? "1" : "0"));
        music.player.current = rig.gamma;
        music.like(rig.gamma);
        expect(likedPlaylist(music).value("trackCount").toInt() == 2 &&
                   ids(music.lists[2].first().toObject().value("songs").toArray()).isEmpty(), ok,
               "Cancelling a displayed favorite did not update the synthetic playlist item");
        expect(music.directory && ids(music.directory->songs) == QStringList{b, a} &&
                   music.directory->ids.size() == 2, ok,
               "Cancelling a favorite did not refresh the already-open favorites directory newest-first");
    }
    resetCollections();
    {
        Rig rig(root, glyphs, content, songDir + "/index-empty", files);
        auto &music = *rig.music;
        auto &hud = *rig.hud;
        auto item = likedPlaylist(music);
        expect(item.value("kind").toString() == "playlist" && item.value("trackCount").toInt() == 0, ok,
               "Local library with songs but no favorites did not expose an empty 喜欢的歌曲 collection");
        const bool opened = music.openArchiveCollection(item, false);
        expect(opened && music.directory && music.directory->songs.isEmpty(), ok,
               "Empty local favorites could not be opened as an empty directory");
        music.directory.reset();
        music.enterDirectory(item);
        expect(music.directory && music.directory->songs.isEmpty(), ok,
               "enterDirectory crashed or retained tracks for empty local favorites");
        music.directory.reset();
        music.player.current = rig.alpha;
        music.playCollection(item);
        expect(music.player.current.value("id").toString() == rig.alpha.value("id").toString(), ok,
               "Title playback of the empty favorites replaced the current song");
        music.like(rig.alpha);
        music.like(rig.alpha);
        expect(likedPlaylist(music).value("trackCount").toInt() == 0 && rig.likedOnDisk().isEmpty(), ok,
               "Cancelling the last local favorite did not leave an empty persisted collection");
        const auto playerHit = [&] {
            rig.draw();
            return getHit(hud.hits, "music:like-current");
        }();
        expect(!playerHit.isEmpty() && playerHit.value("label").toString() == "喜欢当前歌曲", ok,
               "PlayerBar lost its enabled local favorite action after the last favorite was cancelled");
    }
}

void checkLocalDetailAndSirenRegression(const QString &root, Glyphs *glyphs, const QJsonObject &content,
                                        const QString &songDir, const QStringList &files, bool &ok) {
    resetCollections();
    Rig rig(root, glyphs, content, songDir + "/index-detail", files);
    auto &music = *rig.music;
    auto &hud = *rig.hud;
    // lists[1] deliberately contains every local song, including unliked Beta.
    music.player.current = rig.beta;
    music.current = rig.beta;
    rig.draw();
    auto detailHit = getHit(hud.hits, "music:like");
    expect(!detailHit.isEmpty(), ok, "Local unliked SongDetail did not expose music:like");
    if (!detailHit.isEmpty()) {
        const auto label = detailHit.value("label").toString();
        expect(label.contains("喜欢") && !label.contains("已喜欢") && !label.contains("取消"), ok,
               "Unliked local SongDetail was misclassified as liked from the all-songs lane: " + label);
    }
    hud.action("music:like");
    expect(music.status == "已加入喜欢的歌曲" && rig.likedOnDisk() == QStringList{rig.beta.value("id").toString()}, ok,
           "SongDetail music:like action did not favorite the current unliked local song");
    rig.draw();
    detailHit = getHit(hud.hits, "music:like");
    expect(!detailHit.isEmpty() && detailHit.value("label").toString().contains("已喜欢") ||
               !detailHit.isEmpty() && detailHit.value("label").toString().contains("取消"), ok,
           "Liked local SongDetail did not update its favorite action label");
    hud.action("music:like");
    expect(music.status == "已从喜欢的歌曲移除" && rig.likedOnDisk().isEmpty(), ok,
           "Second SongDetail music:like action did not cancel the local favorite");

    auto remote = MusicData::item("song", "remote-favorite", "Remote fixture", "Remote artist", "siren");
    remote["provider"] = "siren";
    music.provider = "siren";
    music.api.provider = "siren";
    music.uid = "fixture-account";
    music.likedIDs = QJsonArray{};
    music.replaceLikedIDs(QJsonArray{"remote-favorite"});
    expect(music.canMutate("/like") && music.songLiked(remote).has_value() && music.songLiked(remote).value(), ok,
           "Siren likedIDs/songLiked regression appeared after local favorites changes");
    music.provider = "local";
    music.api.provider = "local";
    music.uid.clear();
}

} // namespace

namespace {
using Check = decltype(&checkLocalLikeCore);

bool runFavoriteCheck(Check check) {
    const auto root = qEnvironmentVariable("RHINE_RESOURCES");
    if (root.isEmpty()) {
        return false;
    }
    QTemporaryDir storage;
    if (!storage.isValid() || !AppStorage::initializePortable(storage.path()).isEmpty()) {
        qCritical() << "Could not create isolated AppStorage directory";
        return false;
    }
    const auto content = readObject(root + "/slots.json");
    QTemporaryDir songs;
    if (!songs.isValid()) {
        return false;
    }
    const auto songDir = songs.path();
    const QStringList files{songDir + "/fixture/01-Alpha.wav", songDir + "/fixture/02-Beta.wav",
                            songDir + "/fixture/03-Gamma.wav", songDir + "/fixture/04-Delta.wav"};
    const QList<QByteArray> names{"Alpha", "Beta", "Gamma", "Delta"};
    bool fixtureOk = true;
    for (int index = 0; index < files.size(); ++index) {
        fixtureOk &= writeFile(files.at(index), wave(names.at(index)));
    }
    bool ok = fixtureOk && !content.isEmpty();
    if (!ok) {
        qCritical() << "Could not prepare isolated WAV and scene fixture";
        return false;
    }
    Glyphs glyphs(root);
    check(root, &glyphs, content, songDir, files, ok);
    return ok;
}
} // namespace

class LocalFavoritesTests : public QObject {
    Q_OBJECT

private:
    RHINE_TEST(persist_changes, "本地收藏与取消持久化") {
        QVERIFY(runFavoriteCheck(checkLocalLikeCore));
    }

    RHINE_TEST(keeps_state_when_write_fails, "收藏写入失败时保持原有状态") {
        QVERIFY(runFavoriteCheck(checkLocalLikeWriteFailure));
    }

    RHINE_TEST(refresh_open_collection, "收藏变化同步到已打开的列表") {
        QVERIFY(runFavoriteCheck(checkLocalFavoritesCollectionUi));
    }

    RHINE_TEST(distinguish_local_and_siren, "详情页区分本地与塞壬收藏状态") {
        QVERIFY(runFavoriteCheck(checkLocalDetailAndSirenRegression));
    }
};

int main(int argc, char **argv) {
    if (argc == 2 && QByteArrayView(argv[1]) == "--list-cases") {
        return listQtTests(LocalFavoritesTests::staticMetaObject);
    }
    QGuiApplication app(argc, argv);
    LocalFavoritesTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "LocalFavoritesChecks.moc"
