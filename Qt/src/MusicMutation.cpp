#include "MusicLibrary.h"
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebMusic.h"
#endif
#include "MusicData.h"
#include "ProviderRegistry.h"
#include <QDateTime>
#include <algorithm>

namespace {
constexpr int SongLikedCacheLimit = 8;

QJsonArray without(const QJsonArray &values, const QString &field, const QJsonValue &key) {
    QJsonArray result;
    for (const auto &value : values) {
        const auto match = field.isEmpty() ? value : value.toObject().value(field);
        if (match != key) {
            result.append(value);
        }
    }
    return result;
}
}

void MusicLibrary::replaceLikedIDs(QJsonArray values) {
    likedIDs = std::move(values);
    m_likedIDIndex.clear();
    for (const auto &value : *likedIDs) {
        m_likedIDIndex.insert(value.toString());
    }
    invalidateSongLikedCache();
}

void MusicLibrary::clearLikedIDs() {
    likedIDs.reset();
    m_likedIDIndex.clear();
    invalidateSongLikedCache();
}

void MusicLibrary::insertLikedID(QString id) {
    if (likedIDs && !m_likedIDIndex.contains(id)) {
        likedIDs->append(id);
    }
    m_likedIDIndex.insert(std::move(id));
    invalidateSongLikedCache();
}

void MusicLibrary::removeLikedID(const QString &id) {
    if (likedIDs) {
        likedIDs = without(*likedIDs, {}, id);
    }
    m_likedIDIndex.remove(id);
    invalidateSongLikedCache();
}

bool MusicLibrary::hasLikedID(const QString &id) const {
    return m_likedIDIndex.contains(id);
}

void MusicLibrary::invalidateSongLikedCache() {
    m_songLikedCache.clear();
    m_songLikedCacheOrder.clear();
}

bool MusicLibrary::supportsOperation(const QString &operation) const {
    return ProviderRegistry::instance().descriptor(provider)["operations"].toObject()[operation].toBool();
}

bool MusicLibrary::commentsAvailable() const {
    return !isLocal() && !CommentsController::commentsProvider(provider).isEmpty();
}

bool MusicLibrary::canMutate(const QString &route) const {
    if (isLocal()) {
        return route == QStringLiteral("/like");
    }
    if (isSiren()) {
        return QStringList{"/like", "/playlist/create", "/playlist/name/update", "/playlist/delete",
                           "/playlist/tracks"}
            .contains(route);
    }
    if (route == "/playlist/create" || route == "/playlist/name/update") {
        if (uid.isEmpty() || accountExpired || !supportsOperation("mutate")) {
            return false;
        }
#ifdef RHINE_MUSICKIT
        if (!host->authenticated() || !m_cloudLibraryEnabled) {
            return false;
        }
#endif
    }
    static const QHash<QString, QPair<QString, QString>> features{
        {"/like", {"mutations", "likeSong"}},
        {"/album/sub", {"mutations", "subscribeAlbum"}},
        {"/playlist/subscribe", {"mutations", "subscribePlaylist"}},
        {"/artist/sub", {"mutations", "subscribeArtist"}},
        {"/playlist/tracks", {"mutations", "updatePlaylistTracks"}},
        {"/playlist/tracks/order", {"playlistManagement", "reorderPlaylistTracks"}},
        {"/playlist/create", {"playlistManagement", "createPlaylist"}},
        {"/playlist/name/update", {"playlistManagement", "renamePlaylist"}},
        {"/playlist/delete", {"playlistManagement", "deletePlaylist"}},
    };
    const auto feature = features.value(route);
    if (feature.first.isEmpty()) {
        return false;
    }
    const auto capabilities = ProviderRegistry::instance().descriptor(provider)["capabilities"].toObject();
    return capabilities[feature.first].toObject()[feature.second].toBool();
}

bool MusicLibrary::canRemovePlaylistTrack(const QJsonObject &value) const {
#if defined(Q_OS_MACOS) && defined(RHINE_MUSICKIT) && !defined(USE_MUSICKIT_MOCK)
    if (isAppleMusic()) {
        return false;
    }
#endif
    const auto id = value["id"].toString();
    if (value["kind"] != "playlist" || value["virtual"].toBool() || id.isEmpty() ||
        !canMutate("/playlist/tracks")) {
        return false;
    }
    if (provider != "apple") return canEditPlaylist(value);
    // Apple 的 canEdit 允许发起曲目编辑。重装或换设备后本机不一定有创建记录，
    // 此时交给 MusicKit 校验创建应用，不能据此授予改名或删除整个歌单的权限。
    if (uid.isEmpty() || accountExpired || !id.startsWith("library-") ||
        value["appleFavorites"].toBool() || value["special"].toBool()) {
        return false;
    }
    if (value.contains("canAddTracks")) return value["canAddTracks"].toBool();
    const auto entry = m_archiveEntries.constFind(archiveItemKey(value));
    return (entry != m_archiveEntries.cend() && entry->sourceLane == 2 &&
            entry->item["canAddTracks"].toBool()) || canEditPlaylist(value);
}

bool MusicLibrary::canCreatePlaylist() const {
    return canMutate("/playlist/create");
}

bool MusicLibrary::canRenamePlaylist(const QJsonObject &value) const {
    return canMutate("/playlist/name/update") && !value["id"].toString().isEmpty() &&
           value["provider"].toString(provider) == provider && !value["virtual"].toBool() &&
           !value["appleFavorites"].toBool() && canEditPlaylist(value);
}

bool MusicLibrary::canEditPlaylist(const QJsonObject &value) const {
#if defined(Q_OS_MACOS) && defined(RHINE_MUSICKIT) && !defined(USE_MUSICKIT_MOCK)
    if (isAppleMusic()) {
        return false;
    }
#endif
    if (isSiren()) {
        return collections && value["kind"] == "playlist" &&
               value["creatorID"].toString() == collections->creatorID();
    }
    // “我喜欢的音乐”由账号维护，不能改名、删除或按普通歌单处理。
    if (value["special"].toBool()) {
        return false;
    }
    auto creator = value["creatorID"].toString();
    if (provider == "apple") {
        if (value["canAddTracks"] == false) return false;
        // 详情和旧缓存可能缺少归属字段。仅信任当前账号同 ID 的个人歌单记录。
        const auto entry = m_archiveEntries.constFind(archiveItemKey(value));
        if (entry != m_archiveEntries.cend() && entry->sourceLane == 2 && entry->item["owned"].toBool()) {
            if (entry->item["canAddTracks"] == false) return false;
            creator = entry->item["creatorID"].toString();
        } else if (!value["owned"].toBool()) {
            return false;
        }
    }
    if (!editable() || uid.isEmpty() || value["kind"] != "playlist" || creator != uid) {
        return false;
    }
    const auto library = ProviderRegistry::instance().descriptor(provider)["library"].toObject();
    const auto rule = library["playlistEditableRule"].toString("all");
    if (rule == "none") {
        return false;
    }
    if (rule == "owned-with-dir-range") {
        const auto range = library["dirIdRange"].toArray();
        bool parsed = false;
        const auto directoryId = value["dirId"].toString().toInt(&parsed);
        const auto minimum = range.size() == 2 ? range.at(0).toInt(0) : 0;
        const auto maximum = range.size() == 2 ? range.at(1).toInt(0) : 0;
        return value["owned"].toBool() && parsed && directoryId >= minimum && directoryId <= maximum;
    }
    return true;
}

/** 按当前账号与选中条目读取三态收藏信息。 */
void MusicLibrary::loadSubscriptionStatus(const QJsonObject &value) {
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    if (provider == WebMusic::Id && WebMusic::favoriteId(value).toString().isEmpty()) {
        return;
    }
#endif
    const auto kind = value["kind"].toString();
    const auto operations = ProviderRegistry::instance().descriptor(provider)["operations"].toObject();
    if (!operations["subscriptionStatus"].toBool() || uid.isEmpty() || value["virtual"].toBool() ||
        !(QStringList{"song", "album", "playlist"}.contains(kind) || (isAppleMusic() && kind == "artist"))) {
        return;
    }
    const auto key = value["key"].toString();
    const auto token = ++m_subscriptionGeneration;
    const auto accountAlive = valid(m_accountGeneration, &m_accountGeneration);
    const auto selectionAlive = valid(token, &m_subscriptionGeneration);
    api.call(
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        "subscriptionStatus", {kind, provider == WebMusic::Id ? WebMusic::favoriteId(value) : value["id"]},
#else
        "subscriptionStatus", {kind, value["id"]},
#endif
        [this, key](MusicReply result) {
            if (current["key"] != key) {
                return;
            }
            subscriptionStates[key] = result.ok() ? result.value.toString("unknown") : "unknown";
            changed();
        },
        [accountAlive, selectionAlive] { return accountAlive() && selectionAlive(); });
}

void MusicLibrary::applyFavoriteStates(const QJsonObject &page) {
    if (!isAppleMusic()) {
        return;
    }
    const auto flags = page["favoriteStates"].toObject();
    for (const auto &item : page["items"].toArray()) {
        const auto song = item.toObject();
        const auto flag = flags.value(song["id"].toString()).toString();
        const auto id = song["id"].toString();
        if (!flag.isEmpty() && !m_removedAppleFavorites.contains(id) &&
            MusicData::indexOfId(m_pendingAppleFavorites, id) < 0) {
            subscriptionStates[song["key"].toString()] = flag;
        }
    }
}

/** 重置喜欢列表状态 */
void MusicLibrary::resetLikeState() {
    writeLoading = false;
    m_applePlaylists = {};
    ++m_appleFavoriteRefresh;
    m_pendingAppleFavorites = {};
    m_removedAppleFavorites.clear();
    m_removingFrom.reset();
    m_pendingLikedRefresh = {};
    ++m_playbackLikeGeneration;
    m_playbackLikeContext.clear();
    if (isLocal()) {
        invalidateSongLikedCache();
        return;
    }
    clearLikedIDs();
    lists[1] = {};
    totals[1] = 0;
    likedCursor = 0;
    hasMore[1] = true;
    subscriptionStates.clear();
}

/** 读取当前账号下的歌曲喜欢状态 */
std::optional<bool> MusicLibrary::songLiked(const QJsonObject &value) const {
    const auto cacheKey = value["kind"].toString() + '\n' + value.value("provider").toString(provider) +
                          '\n' + value["id"].toString() + '\n' + value["key"].toString() + '\n' + uid + '\n' +
                          QString::number(m_accountGeneration);
    const auto hit = m_songLikedCache.constFind(cacheKey);
    if (hit != m_songLikedCache.cend()) {
        return *hit;
    }
    const auto remember = [this, &cacheKey](std::optional<bool> result) {
        if (m_songLikedCacheOrder.size() >= SongLikedCacheLimit) {
            m_songLikedCache.remove(m_songLikedCacheOrder.takeLast());
        }
        m_songLikedCacheOrder.removeOne(cacheKey);
        m_songLikedCacheOrder.prepend(cacheKey);
        m_songLikedCache.insert(cacheKey, result);
        return result;
    };
    if (value["kind"] != "song" || value.value("provider").toString(provider) != provider) {
        return remember(std::nullopt);
    }
    if (isSiren()) {
        return remember(likedIDs ? std::optional<bool>(hasLikedID(value["id"].toString())) : std::nullopt);
    }
    if (isLocal()) {
        return remember(collections ? std::optional<bool>(collections->isLiked(value["id"].toString()))
                                    : std::nullopt);
    }
    if (uid.isEmpty() || !canMutate("/like")) {
        return remember(std::nullopt);
    }
    const auto state = subscriptionStates.value(value["key"].toString());
    if (state == "subscribed" || state == "not-subscribed") {
        return remember(state == "subscribed");
    }
    if (isAppleMusic()) {
        // Membership in the library is independent of Apple's favorite flag.
        return remember(std::nullopt);
    }
    if (likedIDs) {
        return remember(hasLikedID(value["id"].toString()));
    }
    if (MusicData::indexOfId(lists[1], value["id"].toString()) >= 0) {
        return remember(true);
    }
    return remember(std::nullopt);
}

/** 为正在播放的歌曲补齐喜欢状态 */
void MusicLibrary::refreshPlaybackLike() {
    if (isSiren() || isLocal()) {
        return;
    }
    const auto track = player.current;
    if (writeLoading || uid.isEmpty() || track["kind"] != "song" ||
        track.value("provider").toString(provider) != provider) {
        return;
    }
    if (songLiked(track).has_value() || !canMutate("/like")) {
        return;
    }
    const auto library = ProviderRegistry::instance().descriptor(provider)["library"].toObject();
    const auto likedModel = library["likedModel"].toString();
    const auto context = provider + ":" + uid + ":" + QString::number(m_accountGeneration) + ":" +
                         (likedModel == "likedIDs" ? QStringLiteral("likedIDs") : track["key"].toString());
    if (m_playbackLikeContext == context) {
        return;
    }
    m_playbackLikeContext = context;
    const auto token = ++m_playbackLikeGeneration;
    const auto accountAlive = valid(m_accountGeneration, &m_accountGeneration);
    const auto readAlive = valid(token, &m_playbackLikeGeneration);
    if (likedModel == "likedIDs") {
        api.call(
            "likedIDs", {uid},
            [this](MusicReply result) {
                if (result.ok() && result.value.isArray()) {
                    replaceLikedIDs(result.value.toArray());
                    changed();
                }
            },
            [accountAlive, readAlive] { return accountAlive() && readAlive(); });
        return;
    }
    const auto key = track["key"].toString();
    const auto id = track["id"].toString();
    api.call(
        "likedState", {QJsonArray{id}, uid},
        [this, key, id](MusicReply result) {
            if (!result.ok()) {
                return;
            }
            const auto state = result.value.toObject()[id].toString("unknown");
            subscriptionStates[key] = state;
            changed();
        },
        [accountAlive, readAlive] { return accountAlive() && readAlive(); });
}

/** 写操作串行化并核对账号代数；成功后才更新本地集合和失效元数据缓存。 */
void MusicLibrary::mutate(QString route, QJsonObject values, std::function<void(QJsonObject)> success,
                          Completion done) {
    if (isSiren() && route == "/playlist/delete") {
        const auto id = values["id"].toString();
        const bool ok = collections && collections->deletePlaylist(id);
        if (ok) {
            refreshSirenPlaylists();
            status = QStringLiteral("已删除歌单");
            if (success) {
                success({{"id", id}});
            }
        } else {
            status = QStringLiteral("无法删除歌单");
        }
        changed();
        if (done) {
            done(ok);
        }
        return;
    }
    if (!canMutate(route) || writeLoading || uid.isEmpty()) {
        if (!editable()) {
            status = providerName() + QStringLiteral("当前支持读取与播放");
        } else if (uid.isEmpty()) {
            status = QStringLiteral("请先登录") + providerName();
        } else if (!canMutate(route)) {
            status = QStringLiteral("当前服务未开放此编辑功能");
        }
        changed();
        if (done) {
            done(false);
        }
        return;
    }
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    m_syncingFavoriteId =
        (provider == "apple" || isAppleMusic()) && route == "/like" ? values["id"].toString() : QString{};
#else
    m_syncingFavoriteId = provider == "apple" && route == "/like" ? values["id"].toString() : QString{};
#endif
    writeLoading = true;
    ++m_playbackLikeGeneration;
    m_playbackLikeContext.clear();
    ++m_subscriptionGeneration;
    changed();
    const auto complete = [this, success, done, route, values](MusicReply result) {
        // 写入期间启动的状态读取也必须作废，不能在确认结果后回填旧状态。
        ++m_subscriptionGeneration;
        const auto invalidate = [this] {
#ifdef RHINE_APPLE_MUSIC_LIVE
            if (isAppleMusic()) {
#ifdef RHINE_MUSICKIT
                host->invalidateAppleCatalog();
#endif
                // 社区版由播放服务在整笔写入完成时作废 Apple 目录，保留歌词和其他来源。
                return;
            }
#endif
            host->invalidateMetadata();
        };
        bool ok = result.ok();
        const auto body = result.value.toObject();
        const auto nestedCode = body["body"].toObject()["code"].toInt(200);
        const bool playlistName = route == "/playlist/create" || route == "/playlist/name/update";
        if (ok && playlistName &&
            (body["applied"] != true || (body.contains("code") && body["code"] != 200))) {
            ok = false;
            status = body["message"].toString().trimmed();
            if (status.isEmpty()) {
                status = QStringLiteral("平台未确认歌单修改，请刷新后核实");
            }
            invalidate();
        } else if (ok && route == "/playlist/tracks" && body["applied"] == false) {
            // 插件可在正常响应中拒绝写入。原生 MusicKit 成功时允许返回空对象。
            ok = false;
            status = body["message"].toString().trimmed();
            if (status.isEmpty()) {
                status = QStringLiteral("平台未确认歌单曲目修改，请刷新后核实");
            }
            invalidate();
        } else if (ok && route == "/playlist/tracks/order" &&
            (body["applied"] != true || body["code"].toInt(200) != 200)) {
            ok = false;
            status = "平台未确认排序，请刷新后重试";
            invalidate();
        } else if (ok && nestedCode != 200) {
            ok = false;
            status = providerName() + QStringLiteral("返回 ") + QString::number(nestedCode);
        } else if (ok) {
            invalidate();
            status = QStringLiteral("已同步至") + providerName();
            if (success) {
                success(body);
            }
            if (route == "/playlist/delete") {
                refreshSearchCollection(
                    MusicData::item("playlist", values["id"].toString(), {}, {}, provider), true);
            }
        } else {
            status = result.error;
            if (!isAppleMusic()) subscriptionStates.clear();
            // 写入可能已经生效；下次刷新必须绕开旧列表缓存，不能自动再写。
            invalidate();
        }
        writeLoading = false;
        m_syncingFavoriteId.clear();
        changed();
        if (done) {
            done(ok);
        }
        resumeLikedRefresh();
    };
    const auto alive = valid(m_accountGeneration, &m_accountGeneration);
    api.call("mutate", {route, values}, complete, alive);
}

bool MusicLibrary::canSyncPlaylistOrder() const {
    if (current["kind"] != "playlist" || (directory && directory->item["id"] != current["id"]) ||
        !canMutate("/playlist/tracks/order") || !supportsOperation("mutate")) {
        return false;
    }
    const auto &item = directory ? directory->item : current;
    return item["kind"] == "playlist" && !item["id"].toString().isEmpty() &&
           !item["virtual"].toBool() && !item["localCollection"].toBool() &&
           !item["appleFavorites"].toBool() && !item["special"].toBool() && canEditPlaylist(item);
}

/** 只提交完整 ID 序列。首屏拖动只能重排已载入的前缀，未载入的尾页原样保留。 */
void MusicLibrary::syncPlaylistOrder(const QJsonArray &ordered, Completion done) {
    const auto folder = directory;
    const auto &item = folder ? folder->item : current;
    const auto &source = folder ? folder->songs : tracks;
    const auto original = folder ? folder->ids : trackIDs;
    const auto cursor = folder ? folder->cursor : trackCursor;
    const auto reject = [&] {
        status = "歌单已变化或曲目不完整，请刷新后重试";
        if (done) {
            done(false);
        }
    };
    if (!canSyncPlaylistOrder() || accountExpired || writeLoading || directoryLoading || trackLoad ||
        detailLoading || ordered.size() < 2 || ordered.size() != source.size()) {
        return reject();
    }
    const auto idsFor = [](const QJsonArray &songs) {
        QJsonArray ids;
        for (const auto &song : songs) {
            ids.append(song.toObject()["id"].toString());
        }
        return ids;
    };
    const auto loaded = idsFor(source);
    const auto expected = original.isEmpty() ? loaded : original;
    auto ids = idsFor(ordered);
    if (expected.size() < loaded.size() || item["trackCount"].toInt() > expected.size() ||
        (!original.isEmpty() && cursor != loaded.size())) {
        return reject();
    }
    QSet<QString> remaining;
    for (int i = 0; i < expected.size(); ++i) {
        const auto id = expected.at(i).toString();
        if (id.isEmpty() || remaining.contains(id) || (i < loaded.size() && expected.at(i) != loaded.at(i))) {
            return reject();
        }
        remaining.insert(id);
        if (i >= loaded.size()) {
            ids.append(id);
        }
    }
    for (const auto &id : ids) {
        if (!remaining.remove(id.toString())) {
            return reject();
        }
    }
    const auto pid = item["id"].toString();
    const auto selection = m_selectionGeneration;
    mutate("/playlist/tracks/order", {{"pid", pid}, {"uid", uid}, {"expected", expected}, {"ids", ids}},
           [this, folder, pid, original, ids, loaded, idsFor, selection](QJsonObject) {
               if (!folder) {
                   if (!directory && selection == m_selectionGeneration && current["id"] == pid &&
                       trackIDs == original && (!original.isEmpty() || idsFor(tracks) == loaded)) {
                       tracks = MusicData::ordered(ids, tracks);
                       if (!original.isEmpty()) {
                           trackIDs = ids;
                       }
                   }
                   archivePlaylistEdited(pid, true);
                   return;
               }
               // 异步返回时可能已换页或补齐了尾页。只更新仍属于同一份来源快照的目录。
               if (folder->item["id"] != pid || folder->ids != original ||
                   (original.isEmpty() && idsFor(folder->songs) != loaded)) {
                   archivePlaylistEdited(pid, true);
                   return;
               }
               const auto songs = MusicData::ordered(ids, folder->songs);
               folder->updateSongs(songs, "none", false, QJsonArray{});
               // 云端已确认新顺序，下一次打开也不再套用以前的本机顺序。
               m_archiveManualOrders[accountKey() + ':' + uid].remove(archiveItemKey(folder->item));
               if (!original.isEmpty()) {
                   folder->ids = ids;
               }
               folder->prefetchedCursor = -1;
               if (directory == folder && directoryInfo) {
                   tracks = songs;
                   trackIDs = folder->ids;
               }
               // 旧校验响应不能覆盖刚确认的顺序，也不主动读取可能尚未更新的云端副本。
               auto entry = m_archiveEntries.find(archiveItemKey(folder->item));
               if (entry != m_archiveEntries.end() && entry->folder == folder) {
                   entry->request = 0;
                   entry->loading = false;
                   entry->refreshing = false;
                   ++m_archiveContentRevision;
                   entry->needsRevalidation = false;
                   entry->fetchedMs = QDateTime::currentMSecsSinceEpoch();
               } else {
                   archivePlaylistEdited(pid, true);
               }
           }, done);
}

void MusicLibrary::removeArchiveTrack(const QJsonObject &song) {
    const auto folder = directory;
    const bool favorite = viewingFavoriteSongs();
    const auto id = song["id"].toString();
    if (writeLoading || id.isEmpty() || (!favorite && !folder)) return;
    const auto pid = folder ? folder->item["id"].toString() : QString{};
    if (isLocal() || isSiren()) {
        if (favorite) like(song, LikeAction::Remove);
        else playlistTrack(pid, song, true);
        return;
    }

    // 只暂存受影响的行和分页信息。写入期间可切换目录或排序。
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    const bool appleFavorites = provider == "apple" || isAppleMusic();
    const bool generated = favorite && (!folder || folder->item["virtual"].toBool()) && !appleFavorites;
#else
    const bool generated = favorite && (!folder || folder->item["virtual"].toBool()) && provider != "apple";
#endif
    const int row = folder ? MusicData::indexOfId(folder->songs, id) : -1;
    const int pos = folder ? MusicData::indexOf(folder->ids, id) : -1;
    // 写入接口只能定位歌曲 ID，不能指定歌单中的第几次出现。
    if (folder && (std::count(folder->ids.cbegin(), folder->ids.cend(), QJsonValue(id)) > 1 ||
                   std::count_if(folder->songs.cbegin(), folder->songs.cend(), [&](const QJsonValue &track) {
                       return track.toObject()["id"] == id;
                   }) > 1)) {
        status = QStringLiteral("歌单中有多首相同歌曲，无法单独移除");
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
        if (appleFavorites && favorite) emit favoriteAnnouncement(status);
#else
        if (provider == "apple" && favorite) emit favoriteAnnouncement(status);
#endif
        else emit favoriteFeedback(status);
        return;
    }
    const int likedRow = generated ? MusicData::indexOfId(lists[1], id) : -1;
    const bool consumed = folder && pos >= 0 && pos < folder->cursor;
    const auto count = folder ? folder->item.value("trackCount") : QJsonValue{};
    // 喜爱歌曲的同步指示器留在原行，其他来源继续先移除再校验。
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    const bool waitForFavorite = favorite && appleFavorites;
#else
    const bool waitForFavorite = favorite && provider == "apple";
#endif
    const auto eraseRow = [this, folder, pid, id] {
        if (!folder || folder->item["id"] != pid) return;
        const int row = MusicData::indexOfId(folder->songs, id);
        if (row < 0) return;
        const int pos = MusicData::indexOf(folder->ids, id);
        const bool consumed = pos >= 0 && pos < folder->cursor;
        const auto count = folder->item.value("trackCount");
        auto songs = folder->songs;
        songs.removeAt(row);
        folder->updateSongs(songs, folder->sortField);
        if (pos >= 0) folder->ids.removeAt(pos);
        if (consumed) --folder->cursor;
        folder->prefetchedCursor = -1;
        folder->item["trackCount"] = std::max({int(folder->ids.size()), int(songs.size()), count.toInt() - 1});
        if (directory == folder && archiveViewing() && frame["mode"] == "archive" && !directoryInfo &&
            current["id"] == id) {
            choose(folder->orderedSongs().at(folder->index).toObject(), false, false);
        }
    };
    const auto done = [this, folder, pid, song, id, row, pos, likedRow, consumed, count, generated, favorite,
                       waitForFavorite, eraseRow](bool ok) {
        m_removingFrom.reset();
        if (waitForFavorite && ok) {
            eraseRow();
            changed();
        }
        if (!ok) {
            if (provider == "apple" && !favorite) {
                emit favoriteFeedback(status.isEmpty() ? QStringLiteral("Apple Music 未能移除歌曲") : status);
            }
            if (likedRow >= 0 && MusicData::indexOfId(lists[1], id) < 0) {
                lists[1].insert(std::min(likedRow, int(lists[1].size())), song);
            }
            if (row >= 0 && folder->item["id"] == pid && MusicData::indexOfId(folder->songs, id) < 0) {
                auto songs = folder->songs;
                songs.insert(std::min(row, int(songs.size())), song);
                folder->updateSongs(songs, folder->sortField);
                if (pos >= 0 && MusicData::indexOf(folder->ids, id) < 0) {
                    folder->ids.insert(std::min(pos, int(folder->ids.size())), id);
                    if (consumed) ++folder->cursor;
                }
                folder->item.insert("trackCount", count);
            }
            changed();
        }
        // 写入结束后再绕过缓存读取，防止旧快照覆盖尚未提交的删除。
        if (!generated && folder && directory == folder && folder->item["id"] == pid && archiveViewing() &&
            !(favorite && isAppleMusic())) {
            auto entry = m_archiveEntries.find(m_archiveKey);
            if (ok && provider == "apple" && entry != m_archiveEntries.end() && entry->folder == folder) {
                entry->removedAppleTrackIds.insert(id);
                const auto libraryId = song["libraryId"].toString();
                if (!libraryId.isEmpty()) entry->removedAppleTrackIds.insert("library-" + libraryId);
                entry->removalReadAttempt = 0;
            }
            loadArchiveColumn(m_archiveKey, true);
        }
    };
    if (favorite) {
        like(song, LikeAction::Remove, done);
    } else {
        playlistTrack(pid, song, true, done);
    }
    if (!writeLoading) return; // 同步拒绝或已同步完成
    if (generated) m_pendingLikedRefresh = validAccountSource(m_accountGeneration);
    if (likedRow >= 0) lists[1].removeAt(likedRow);
    if (row >= 0) {
        m_removingFrom = folder;
        // 旧分页基于删除前的 ID 数组。同步后按最新游标继续。
        ++m_directoryGeneration;
        directoryLoading = false;
        if (m_archivePendingTrack) m_archivePendingTrack->attemptedCursor = -1;
        if (favorite && isAppleMusic()) ++m_appleFavoriteRefresh;
        // 已发出的详情请求可能包含旧曲目，不能在写入期间将已移除的行补回。
        auto entry = m_archiveEntries.find(m_archiveKey);
        if (entry != m_archiveEntries.end() && entry->folder == folder && entry->loading && entry->loaded) {
            if (m_archiveDetailRequest == entry->request) m_archiveDetailRequest = 0;
            entry->request = 0;
            entry->loading = entry->refreshing = false;
        }
        if (!waitForFavorite) eraseRow();
    }
    changed();
}

void MusicLibrary::like(QJsonObject value, LikeAction action, Completion done) {
    const bool remove = action == LikeAction::Remove;
    if (value.isEmpty()) {
        value = current;
    }
    if (value["kind"] != "song") {
        return;
    }
    if (isSiren()) {
        if (!collections) {
            return;
        }
        const auto id = value["id"].toString();
        const bool enabled = !remove && !collections->isLiked(id);
        if (!collections->setLiked(id, enabled)) {
            status = QStringLiteral("无法写入本地收藏");
            changed();
            return;
        }
        const auto ids = collections->likedIDs();
        replaceLikedIDs(QJsonArray::fromStringList(ids));
        if (enabled) {
            // 收藏列表从新到旧
            lists[1] = MusicData::unique(QJsonArray{value}, lists[1]);
            likedCursor = std::min(likedCursor + 1, int(ids.size()));
        } else {
            const int index = MusicData::indexOfId(lists[1], id);
            lists[1] = without(lists[1], "id", id);
            if (index >= 0 && index < likedCursor) {
                --likedCursor;
            }
        }
        totals[1] = int(ids.size());
        hasMore[1] = likedCursor < totals[1];
        status = enabled ? QStringLiteral("已加入喜欢的歌曲") : QStringLiteral("已从喜欢的歌曲移除");
        changed();
        return;
    }
    if (isLocal()) {
        ensureLocalCollections();
        const auto id = value.value("id").toString();
        if (value.value("kind").toString() != "song" || value.value("provider").toString(provider) != provider ||
            id.isEmpty() || !local || MusicData::indexOfId(local->songs(), id) < 0) {
            return;
        }
        const bool enabled = !remove && !collections->isLiked(id);
        if (!collections->setLiked(id, enabled)) {
            status = QStringLiteral("无法写入本地收藏");
            changed();
            return;
        }
        refreshLocal();
        status = enabled ? QStringLiteral("已加入喜欢的歌曲") : QStringLiteral("已从喜欢的歌曲移除");
        changed();
        return;
    }
    if (uid.isEmpty()) {
        status = QStringLiteral("请先登录") + providerName();
        changed();
        return;
    }
    // 左滑删除有明确方向，不依赖可能尚未加载或过期的喜欢状态。回包只更新发起操作的目录。
    const auto folder = remove ? directory : nullptr;
    const auto update = [this, value, folder](bool enabled) {
        subscriptionStates[value["key"].toString()] = enabled ? "subscribed" : "not-subscribed";
        const auto id = value["id"].toString();
        if (!enabled && folder && !isAppleMusic() && !folder->item["virtual"].toBool()) {
            archivePlaylistEdited(folder->item["id"].toString(), true);
        }
        if (isAppleMusic()) {
            if (enabled) {
                appleFavoriteAdded(value);
            } else {
                m_pendingAppleFavorites = without(m_pendingAppleFavorites, "id", id);
                m_removedAppleFavorites.insert(id);
                scheduleAppleFavorites();
            }
            return;
        }
        if (!enabled) {
            lists[1] = without(lists[1], "id", value["id"]);
            if (likedIDs) {
                removeLikedID(value["id"].toString());
            }
        } else {
            lists[1] = MusicData::unique(lists[1], {value});
            if (likedIDs) {
                insertLikedID(value["id"].toString());
            }
        }
        totals[1] = int(likedIDs ? likedIDs->size() : lists[1].size());
        likedCursor = int(lists[1].size());
    };
    const auto operations = ProviderRegistry::instance().descriptor(provider)["operations"].toObject();
    if (!remove && !likedIDs && operations["likedIDs"].toBool()) {
        api.call(
            "likedIDs", {uid},
            [this, value](MusicReply result) {
                if (result.ok()) {
                    replaceLikedIDs(result.value.toArray());
                    like(value);
                } else {
                    status = result.error;
                    changed();
                }
            },
            valid(m_accountGeneration, &m_accountGeneration));
        return;
    }
    const auto liked = isAppleMusic() ? songLiked(value).value_or(false)
        : hasLikedID(value["id"].toString()) || MusicData::indexOfId(lists[1], value["id"].toString()) >= 0;
    const bool enabled = !remove && !liked;
    QJsonObject request{{"id", value["id"]}, {"like", enabled}};
    if (isAppleMusic()) {
        if (writeLoading) return;
        const bool addToLibrary =
            host && host->preference(QStringLiteral("apple-add-favorite-songs")) == QLatin1String("on");
        request["inLibrary"] = !value["libraryId"].toString().isEmpty() || hasLikedID(value["id"].toString());
        request["libraryId"] = value["libraryId"].toString();
        request["addToLibrary"] = addToLibrary;
        emit favoriteAnnouncement(enabled ? QStringLiteral("正在同步喜爱…") : QStringLiteral("正在取消喜爱…"));
    }
    mutate("/like", request,
           [update, enabled](QJsonObject body) {
               const auto state = body["state"].toString();
               update(state == "subscribed" ? true
                    : state == "not-subscribed" ? false
                                                : enabled);
           }, [this, request, enabled, done](bool ok) {
               if (done) done(ok);
               if (!isAppleMusic()) return;
               emit favoriteAnnouncement(
                   ok ? (enabled ? QStringLiteral("已设为喜爱") : QStringLiteral("已取消喜爱")) : status);
               if (ok && enabled && request["addToLibrary"].toBool() && !request["inLibrary"].toBool()) {
                   refreshPersonalInPlace(1);
               } else if (!ok) {
                   scheduleAppleFavorites();
               }
           });
}

/** 判断专辑、歌单或歌手是否已收藏；本次会话写入与已载入的收藏列表都算已收藏。 */
bool MusicLibrary::isSubscribed(const QJsonObject &value) const {
    const auto key = value["key"].toString();
    if (key.isEmpty()) {
        return false;
    }
    if (isAppleMusic()) {
        return subscriptionStates.value(key) == "subscribed";
    }
    if (subscriptions.contains(key)) {
        return true;
    }
    const auto kind = value["kind"].toString();
    if (kind != "playlist" && kind != "album") {
        return false;
    }
    const auto lane = kind == "album" ? 4 : 3;
    for (const auto &entry : lists[lane]) {
        if (entry.toObject()["key"] == key) {
            return true;
        }
    }
    return false;
}

void MusicLibrary::subscribe(QJsonObject value) {
    if (value.isEmpty()) {
        value = current;
    }
    const auto kind = value["kind"].toString();
    if (!QStringList{"album", "playlist", "artist"}.contains(kind)) {
        return;
    }
    if (value["special"].toBool()) {
        status = QStringLiteral("“我喜欢的音乐”不支持收藏操作");
        changed();
        return;
    }
    const auto lane = kind == "album" ? 4 : 3;
    const auto key = value["key"].toString();
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    if (provider == WebMusic::Id && WebMusic::favoriteId(value).toString().isEmpty()) {
        return;
    }
#endif
    const bool subscribed = isSubscribed(value);
    mutate(kind == "playlist" ? "/playlist/subscribe" : "/" + kind + "/sub",
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
           {{"id", provider == WebMusic::Id ? WebMusic::favoriteId(value) : value["id"]},
            {"t", subscribed ? 2 : 1}},
#else
           {{"id", value["id"]}, {"t", subscribed ? 2 : 1}},
#endif
           [this, value, kind, lane, key](QJsonObject body) {
               const auto state = body["state"].toString();
               const auto enabled = state == "subscribed"
                                        ? true
                                        : (state == "not-subscribed" ? false : !isSubscribed(value));
               subscriptionStates[key] = enabled ? "subscribed" : "not-subscribed";
               if (isAppleMusic()) {
                   return;
               }
               if (!enabled) {
                   subscriptions.remove(key);
                   if (kind != "artist") {
                       lists[lane] = without(lists[lane], "key", key);
                   }
               } else {
                   subscriptions.insert(key);
                   if (kind != "artist") {
                       lists[lane] = MusicData::unique(lists[lane], {value});
                   }
               }
               if (kind != "artist") {
                   totals[lane] = int(lists[lane].size());
                   refreshSearchCollection(value, !enabled);
               }
           });
}

int MusicLibrary::playlistNameMaxLength() const {
    const auto library = ProviderRegistry::instance().descriptor(provider)["library"].toObject();
    return library["playlistNameMaxLength"].toInt(100);
}

void MusicLibrary::playlistForm(QString kind, QString name, QString id, Completion done) {
    name = name.trimmed();
    const auto maximum = playlistNameMaxLength();
    if (name.isEmpty() || name.toUcs4().size() > maximum) {
        status = QStringLiteral("请输入 1–") + QString::number(maximum) + QStringLiteral(" 字歌单名称");
        changed();
        if (done) {
            done(false);
        }
        return;
    }
    if (isSiren()) {
        if (!collections) {
            if (done) {
                done(false);
            }
            return;
        }
        bool ok = false;
        if (kind == "create") {
            ok = !collections->createPlaylist(name).isEmpty();
            if (ok) {
                refreshSirenPlaylists();
                status = QStringLiteral("已创建歌单：") + name;
            } else {
                status = QStringLiteral("无法创建歌单，请检查名称或数量上限");
            }
        } else if (kind == "rename") {
            ok = collections->renamePlaylist(id, name);
            if (ok) {
                refreshSirenPlaylists();
                if (directory && directory->item["id"] == id) {
                    directory->item["title"] = name;
                }
                if (current["kind"] == "playlist" && current["id"] == id) {
                    current["title"] = name;
                }
                status = QStringLiteral("已重命名歌单");
            } else {
                status = QStringLiteral("无法重命名歌单");
            }
        }
        changed();
        if (done) {
            done(ok);
        }
        return;
    }
    // 表单打开后，账号、歌单归属或插件能力可能已经改变。
    bool allowed = kind == "create" && canCreatePlaylist();
    if (kind == "rename") {
        const auto index = MusicData::indexOfId(lists[2], id);
        if (directory && directory->item["id"] == id) {
            allowed = canRenamePlaylist(directory->item);
        } else if (index >= 0) {
            allowed = canRenamePlaylist(lists[2].at(index).toObject());
        }
    }
    if (!allowed) {
        status = uid.isEmpty() || accountExpired ? QStringLiteral("请先登录") + providerName()
                                                 : QStringLiteral("当前无法编辑此歌单");
        changed();
        if (done) {
            done(false);
        }
        return;
    }
    mutate(
        kind == "create" ? "/playlist/create" : "/playlist/name/update",
        kind == "create" ? QJsonObject{{"name", name}} : QJsonObject{{"id", id}, {"name", name}},
        [this, kind, name, id](QJsonObject body) {
            if (kind == "create") {
                const auto raw = body["item"].isObject() ? body["item"].toObject()
                                                         : body["playlist"].toObject();
                QJsonObject value;
                if (raw["provider"] == provider && raw["kind"] == "playlist") {
                    value = raw;
                } else if (provider == "netease" && !raw.contains("provider")) {
                    // 兼容旧版网易云插件直接返回的上游 playlist。
                    value = MusicData::parse(raw, "playlist");
                }
                const auto createdId = value["id"].toString();
                if (!createdId.isEmpty()) {
                    value["provider"] = provider;
                    value["key"] = provider + ":playlist:" + createdId;
                    value["creatorID"] = uid;
                    lists[2] = MusicData::unique(lists[2], {value});
                    refreshSearchCollection(value);
                } else {
                    // 平台已确认写入，列表可能尚未同步。只重读，不能重发创建。
                    status = body["message"].toString().trimmed();
                    if (status.isEmpty()) {
                        status = QStringLiteral("歌单已创建，请稍后刷新资料库查看");
                    }
                    emit favoriteFeedback(status);
                    schedulePersonalRefresh(2);
                }
            }
            if (kind == "rename") {
                const auto verifiedName = body["name"].toString(name);
                QJsonObject renamed;
                for (qsizetype i = 0; i < lists[2].size(); ++i) {
                    auto value = lists[2].at(i).toObject();
                    if (value["id"] == id) {
                        value["title"] = verifiedName;
                        lists[2].replace(i, value);
                        renamed = value;
                    }
                }
                if (directory && directory->item["id"] == id) {
                    directory->item["title"] = verifiedName;
                    if (renamed.isEmpty()) {
                        renamed = directory->item;
                    }
                }
                if (current["kind"] == "playlist" && current["id"] == id) {
                    current["title"] = verifiedName;
                }
                if (!renamed.isEmpty()) {
                    refreshSearchCollection(renamed);
                }
                archivePlaylistEdited(id, false);
            }
            totals[2] = int(lists[2].size());
        },
        done);
}

void MusicLibrary::playlistTrack(QString id, QJsonObject value, bool remove, Completion done) {
    if (value.isEmpty()) {
        value = current;
    }
    if (value["kind"] != "song") {
        if (done) {
            done(false);
        }
        return;
    }
    if (isSiren()) {
        if (!collections) {
            if (done) {
                done(false);
            }
            return;
        }
        const auto songID = value["id"].toString();
        const bool existed = collections->tracks(id).contains(songID);
        const bool ok = remove ? collections->removeTrack(id, songID) : collections->addTrack(id, songID);
        if (!ok) {
            status = QStringLiteral("无法写入本地歌单");
            changed();
            if (done) {
                done(false);
            }
            return;
        }
        refreshSirenPlaylists();
        if (directory && directory->item["kind"] == "playlist" && directory->item["id"] == id &&
            (remove ? existed : !existed)) {
            const auto contained = MusicData::indexOfId(directory->songs, songID) >= 0;
            // 歌单曲目从新到旧
            const auto songs = remove ? without(directory->songs, "id", songID)
                                      : MusicData::unique(QJsonArray{value}, directory->songs);
            directory->updateSongs(songs, directory->sortField);
            if (remove) {
                const auto old = MusicData::indexOf(directory->ids, songID);
                if (old >= 0 && old < directory->cursor) {
                    --directory->cursor;
                }
                directory->ids = without(directory->ids, {}, songID);
                directory->item["trackCount"] = std::max(0, directory->item["trackCount"].toInt() - 1);
                directory->index = std::min(directory->index, std::max(0, int(directory->songs.size()) - 1));
            } else {
                if (!contained) {
                    directory->item["trackCount"] = directory->item["trackCount"].toInt() + 1;
                }
                if (MusicData::indexOf(directory->ids, songID) < 0) {
                    directory->ids.prepend(songID);
                    ++directory->cursor;
                }
            }
        }
        status = remove ? QStringLiteral("已从歌单移除") : QStringLiteral("已加入歌单");
        changed();
        if (done) {
            done(true);
        }
        return;
    }
    const bool currentPlaylist = directory && directory->item["kind"] == "playlist" && directory->item["id"] == id;
    const bool allowed = provider == "apple" && remove
        ? currentPlaylist && canRemovePlaylistTrack(directory->item)
        : MusicData::indexOfId(lists[2], id) >= 0 || (currentPlaylist && directory->item["creatorID"] == uid);
    if (!allowed) {
        status = QStringLiteral("请选择自己创建的歌单");
        changed();
        if (done) {
            done(false);
        }
        return;
    }
    QJsonObject params{{"pid", id}, {"tracks", value["id"]}, {"op", remove ? "del" : "add"}};
    if (provider == "apple" && remove && !value["libraryId"].toString().isEmpty()) {
        params["libraryId"] = value["libraryId"];
    }
    if (isAppleMusic() && !remove) {
        const bool addToLibrary =
            host && host->preference(QStringLiteral("apple-add-playlist-songs")) == QLatin1String("on");
        params["addToLibrary"] = addToLibrary;
    }
    mutate(
        "/playlist/tracks", params,
        [this, id, value, remove](QJsonObject) {
            archivePlaylistEdited(id, true);
            const auto index = MusicData::indexOfId(lists[2], id);
            if (index >= 0) {
                refreshSearchCollection(lists[2].at(index).toObject());
            } else if (directory && directory->item["id"] == id) {
                refreshSearchCollection(directory->item);
            }
            if (!directory || directory->item["id"] != id || directory->item["kind"] != "playlist") {
                return;
            }
            const auto songId = value["id"].toString();
            const bool contained = MusicData::indexOfId(directory->songs, songId) >= 0;
            const bool archive = archiveViewing();
            const auto old = MusicData::indexOf(directory->ids, songId);
            if ((remove && !contained && old < 0) || (archive && !remove && (contained || old >= 0))) {
                return;
            }
            QJsonArray songs;
            if (remove) {
                songs = without(directory->songs, "id", songId);
            } else if (archive) {
                songs = MusicData::unique({value}, directory->songs);
            } else {
                songs = MusicData::unique(directory->songs, {value});
            }
            directory->updateSongs(songs, directory->sortField);
            if (remove) {
                if (old >= 0 && old < directory->cursor) {
                    --directory->cursor;
                }
                directory->ids = without(directory->ids, {}, songId);
                directory->item["trackCount"] = std::max(0, directory->item["trackCount"].toInt() - 1);
            } else if (!contained) {
                if (archive) {
                    directory->ids.prepend(songId);
                    ++directory->cursor;
                }
                directory->item["trackCount"] = directory->item["trackCount"].toInt() + 1;
            }
        },
        done);
}
