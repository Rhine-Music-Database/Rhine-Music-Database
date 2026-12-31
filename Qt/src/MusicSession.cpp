#include "NativeApplication.h"
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
#include "WebMusic.h"
#endif
#include "AppStorage.h"
#include "MusicData.h"
#include "MusicDiscover.h"
#include "MusicGrouping.h"
#include "PlatformFeatures.h"
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace {
// 会话保留元数据与逻辑索引；播放时重新获取有时效的在线音源。
QJsonObject directoryState(const MusicDirectory &folder) {
    return {{"item", folder.item},
            {"songs", folder.songs},
            {"sortField", folder.sortField},
            {"manualOrder", folder.manualOrder},
            {"sortDescending", folder.sortDescending},
            {"ids", folder.ids},
            {"albums", folder.albums},
            {"cursor", folder.cursor},
            {"index", folder.index},
            {"lastSelectedTrack", folder.lastSelectedTrack},
            {"anchor", folder.anchor},
            {"page", folder.page},
            {"parentPhysical", folder.parentPhysical},
            {"parentLane", folder.parentLane},
            {"parentItem", folder.parentItem},
            {"albumCursor", folder.albumCursor},
            {"artistSongCursor", folder.artistSongCursor},
            {"artistSongsPaged", folder.artistSongsPaged},
            {"artistSongsMore", folder.artistSongsMore},
            {"albumsMore", folder.albumsMore}};
}
int nonnegative(const QJsonValue &value) {
    return std::max(0, value.toInt());
}
}

// 本机顺序属于账号和集合，不能随曲目详情的有效期或缓存预算一起淘汰。
void MusicLibrary::rememberArchiveOrder() {
    if (!archiveViewing() || directory->manualOrder.isEmpty() || !m_archiveOrder.contains(m_archiveKey) ||
        m_archiveAccount != accountKey() + ':' + uid || m_archiveAccountGeneration != m_accountGeneration) {
        return;
    }
    m_archiveManualOrders[m_archiveAccount].insert(m_archiveKey, QJsonObject{
        {"manualOrder", directory->manualOrder}, {"sortField", directory->sortField},
        {"sortDescending", directory->sortDescending}});
}

void MusicLibrary::restoreArchiveOrder(const QString &key, MusicDirectory &folder) const {
    const auto saved = m_archiveManualOrders.value(m_archiveAccount).value(key).toObject();
    const auto order = saved["manualOrder"].toArray();
    if (order.isEmpty()) {
        return;
    }
    // 旧快照只在手动排序生效时写入 manualOrder，没有单独的显示字段。
    const auto field = saved["sortField"].toString();
    const auto sort = MusicData::trackSortFields().contains(field) ? field : QStringLiteral("manual");
    folder.updateSongs(folder.songs, sort, saved["sortDescending"].toBool(), order);
}

QJsonObject MusicLibrary::sessionState() const {
    QJsonArray sources;
    for (int lane = 0; lane < 5; ++lane) {
        sources.append(QJsonObject{{"items", lists[lane]},
                                   {"total", totals[lane]},
                                   {"offset", offsets[lane]},
                                   {"more", hasMore[lane]},
                                   {"row", rowMemory[lane]}});
    }
    const bool inArchive = archiveViewing();
    QJsonArray folders;
    for (auto folder = inArchive ? nullptr : directory;
         folder && folders.size() < 64; folder = folder->parent) {
        folders.prepend(directoryState(*folder));
    }
    QJsonObject archiveCollections;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (m_archiveAccount == accountKey() + ':' + uid &&
        m_archiveAccountGeneration == m_accountGeneration) {
        auto order = m_archiveOrder;
        order.removeAll(m_archiveKey);
        order.prepend(m_archiveKey);
        qsizetype byteBudget = 8 * 1024 * 1024;
        for (const auto &key : order) {
            const auto entry = m_archiveEntries.constFind(key);
            if (entry == m_archiveEntries.cend() ||
                (entry->item["kind"] != "playlist" && entry->item["kind"] != "album") ||
                !entry->loaded || !entry->folder || entry->fetchedMs == 0 || entry->fetchedMs > now ||
                entry->folder->ids.size() > ArchiveCollectionCachedIds) {
                continue;
            }
            if (!isOnlineArchivePlaylist(entry->item) && now - entry->fetchedMs >= ArchiveCollectionFreshnessMs) {
                continue;
            }
            const auto &folder = *entry->folder;
            // 本地专辑从索引直接读取，截断的快照无法走在线分页补齐。
            if (isLocal() && (folder.songs.size() > ArchiveCollectionCachedSongs ||
                              folder.songs.size() < folder.ids.size())) {
                continue;
            }
            const auto songs = MusicData::slice(folder.songs, 0, ArchiveCollectionCachedSongs);
            if (songs.size() < folder.songs.size() && MusicData::cursor(songs, folder.ids) >= folder.ids.size()) {
                continue;
            }
            QJsonObject snapshot{{"fetchedMs", entry->fetchedMs},
                                 {"trackCount", entry->item["trackCount"]},
                                 {"songs", songs},
                                 {"ids", folder.ids}};
            if (!entry->needsDetails) {
                snapshot.insert("detail", folder.item);
            }
            if (entry->needsRevalidation) {
                snapshot.insert("needsRevalidation", true);
            }
            const auto bytes = QJsonDocument(snapshot).toJson(QJsonDocument::Compact).size();
            if (bytes > byteBudget) {
                continue;
            }
            byteBudget -= bytes;
            archiveCollections.insert(key, snapshot);
            if (archiveCollections.size() == ArchiveCollectionCacheLimit) {
                break;
            }
        }
    }
    QJsonArray indices;
    for (auto index : groupIndices) {
        indices.append(index);
    }
    // 会话文件由所有音源共用。保留旧版当前账号字段，其他账号只存排序，不恢复其浏览状态。
    const auto activeAccount = accountKey() + ':' + uid;
    QJsonObject otherOrders;
    for (auto it = m_archiveManualOrders.cbegin(); it != m_archiveManualOrders.cend(); ++it) {
        if (it.key() != activeAccount && !it.value().isEmpty()) {
            otherOrders.insert(it.key(), it.value());
        }
    }
    return {{"provider", provider},
            {"variant", providerVariant},
            {"uid", uid},
            {"sources", sources},
            {"directories", folders},
            {"archiveCollections", archiveCollections},
            {"archiveManualOrders", m_archiveManualOrders.value(activeAccount)},
            {"otherArchiveManualOrders", otherOrders},
            {"current", inArchive ? QJsonObject{} : current},
            {"selectedPhysical", selectedPhysical},
            {"selectedLane", selectedLane},
            {"keyword", keyword},
            {"searchKind", searchKind},
            {"status", status},
            {"searchLoading", searchLoading},
            {"directoryLoading", !inArchive && directoryLoading},
            {"detailLoading", !inArchive && detailLoading},
            {"privateSelection", privateSelection},
            {"searchCursor", searchCursor},
            {"playlistCursor", playlistCursor},
            {"albumCursor", albumCursor},
            {"likedCursor", likedCursor},
            {"appleSongsFiltered", isAppleMusic()},
#ifdef RHINE_MUSICKIT
            {"applePlaylistsFetchedMs", m_applePlaylists.fetchedMs},
#endif
            {"likedIDs", likedIDs ? QJsonValue(*likedIDs) : QJsonValue()},
            {"groupName", groupName},
            {"groupIndices", indices},
            {"groupLane", groupLane},
            {"tracks", inArchive ? QJsonArray{} : tracks},
            {"trackIDs", inArchive ? QJsonArray{} : trackIDs},
            {"trackCursor", trackCursor},
            {"albumLoaded", albumLoaded},
            {"playContext", inArchive ? QJsonArray{} : playContext},
            {"directoryInfo", directoryInfo},
            {"wantsSongDetails", wantsSongDetails},
            {"discover", QJsonObject{{"tab", discover->tab},
                                     {"items", discover->items},
                                     {"offset", discover->offset},
                                     {"more", discover->more},
                                     {"category", discover->category},
                                     {"newSongArea", discover->newSongArea}}}};
}

#ifdef RHINE_COMMUNITY_MUSICKIT_JS
bool MusicLibrary::deferWebSession(const QJsonObject &saved, std::function<void()> resume) {
    const auto expected = saved["uid"].toString();
    if (provider != WebMusic::Id || saved["provider"] != provider || !uid.isEmpty() ||
        expected.isEmpty() || expected != host->preference("account-id-" + provider)) {
        return false;
    }
    m_resumeWebSession = [this, expected, selection = m_selectionGeneration, query = keyword,
                          resume = std::move(resume)] {
        if (provider == WebMusic::Id && uid == expected && selection == m_selectionGeneration && keyword == query) {
            resume();
        }
    };
    return true;
}

#endif
bool MusicLibrary::restoreSessionState(const QJsonObject &saved) {
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    if (deferWebSession(saved, [this, saved] { restoreSessionState(saved); })) {
        return false;
    }
#endif
    const auto savedVariant = saved["variant"].toString(saved["edition"].toString());
    // 启动时可能已经切换音源或尚未恢复登录。先取回各自的排序，避免下一次保存覆盖它们。
    const auto savedProvider = saved["provider"].toString();
    if (!savedProvider.isEmpty()) {
        const auto scope = savedVariant.isEmpty() ? savedProvider : savedProvider + "-" + savedVariant;
        auto accounts = saved["otherArchiveManualOrders"].toObject();
        accounts.insert(scope + ':' + saved["uid"].toString(), saved["archiveManualOrders"].toObject());
        for (auto it = accounts.constBegin(); it != accounts.constEnd(); ++it) {
            if (!m_archiveManualOrders.contains(it.key()) && !it.value().toObject().isEmpty()) {
                m_archiveManualOrders.insert(it.key(), it.value().toObject());
            }
        }
    }
    if (saved["provider"] != provider || savedVariant != providerVariant ||
        saved["uid"].toString() != uid) {
        return false;
    }
    const auto sources = saved["sources"].toArray();
    if (sources.size() != 5) {
        return false;
    }
    // 浏览位置可能来自旧布局，不能因此丢弃同一账号的资料库、队列与当前歌曲。
    int lane = saved["selectedLane"].toInt(-1);
    int physical = saved["selectedPhysical"].toInt(-1);
    if (lane < 0 || lane >= 5) {
        lane = 0;
        physical = -1;
    } else if (!physicalSlots[lane].contains(physical)) {
        physical = -1;
    }
    const auto folders = saved["directories"].toArray();
    if (folders.size() > 64) {
        return false;
    }
    ++m_selectionGeneration;
    ++m_directoryGeneration;
    ++m_wikiGeneration;
    m_restoredArchiveCollections = saved.value("archiveCollections").toObject(
        saved.value("archivePlaylists").toObject());
    if (m_restoredArchiveCollections.size() > ArchiveCollectionCacheLimit) {
        m_restoredArchiveCollections = {};
    }
    auto orders = saved["archiveManualOrders"].toObject();
    for (auto it = m_restoredArchiveCollections.constBegin(); it != m_restoredArchiveCollections.constEnd(); ++it) {
        const auto snapshot = it.value().toObject();
        const auto order = snapshot["manualOrder"].toArray();
        if (!orders.contains(it.key()) && !order.isEmpty() && order.size() <= ArchiveCollectionCachedIds) {
            orders.insert(it.key(), QJsonObject{{"manualOrder", order}, {"sortField", snapshot["sortField"]},
                                               {"sortDescending", snapshot["sortDescending"]}});
        }
    }
    m_archiveManualOrders.insert(accountKey() + ':' + uid, orders);
    for (int i = 0; i < 5; ++i) {
        const auto source = sources[i].toObject();
        const auto raw = source["items"].toArray();
        lists[i] = visiblePlaylistItems(raw);
        totals[i] = lists[i].size() == raw.size() ? std::max(int(lists[i].size()), nonnegative(source["total"]))
                                                   : int(lists[i].size());
        offsets[i] = std::clamp(source["offset"].toInt(), 0, std::max(0, int(lists[i].size()) - 1));
        rowMemory[i] = std::clamp(source["row"].toInt(), 0, 7);
        hasMore[i] = source["more"].toBool();
    }
    if (isAppleMusic()) {
        m_applePlaylists = {saved["applePlaylistsFetchedMs"].toInteger()};
    }
    // Old session rows predate the MusicKit import filter. Re-fetch ambiguous
    // rows because the serialized track does not retain Apple's playParams.
    const bool reloadAppleSongs = isAppleMusic() && !saved["appleSongsFiltered"].toBool() &&
        std::any_of(lists[1].cbegin(), lists[1].cend(),
        [](const QJsonValue &value) {
            const auto song = value.toObject();
            return song["title"] == QStringLiteral("标题") && song["id"].toString().startsWith("library-") &&
                   song["artist"].toString().isEmpty() && song["album"].toString().isEmpty() &&
                   song["cover"].toString().isEmpty() && song["duration"].toInt() <= 1500;
        });
    if (reloadAppleSongs) {
        lists[1] = {};
        offsets[1] = rowMemory[1] = totals[1] = 0;
        hasMore[1] = true;
        m_pendingLane = 1;
    }
    directory.reset();
    for (const auto &entry : folders) {
        const auto value = entry.toObject();
        if (isHiddenPlaylist(value["item"].toObject())) {
            continue;
        }
        auto folder = std::make_shared<MusicDirectory>();
        folder->parent = directory;
        folder->item = value["item"].toObject();
        folder->songs = value["songs"].toArray();
        const auto sortField = value["sortField"].toString("none");
        folder->manualOrder = value["manualOrder"].toArray();
        if (MusicData::trackSortFields().contains(sortField) ||
            (sortField == "manual" && !folder->manualOrder.isEmpty())) {
            folder->sortField = sortField;
        }
        folder->sortDescending = sortField == "reverse" || value["sortDescending"].toBool();
        folder->ids = value["ids"].toArray();
        folder->albums = value["albums"].toArray();
        folder->cursor = std::clamp(value["cursor"].toInt(), 0, int(folder->ids.size()));
        folder->index = std::clamp(value["index"].toInt(), 0, std::max(0, int(folder->songs.size()) - 1));
        folder->lastSelectedTrack = value["lastSelectedTrack"].toString();
        folder->anchor = std::clamp(value["anchor"].toInt(), 0, 39);
        folder->page = folder->index / 40 * 40;
        folder->parentPhysical = std::clamp(value["parentPhysical"].toInt(), 0, 39);
        folder->parentLane = std::clamp(value["parentLane"].toInt(), 0, 4);
        folder->parentItem = value["parentItem"].toObject();
        folder->albumCursor = nonnegative(value["albumCursor"]);
        folder->artistSongCursor = nonnegative(value["artistSongCursor"]);
        folder->artistSongsPaged = value["artistSongsPaged"].toBool();
        folder->artistSongsMore = value["artistSongsMore"].toBool();
        folder->albumsMore = value["albumsMore"].toBool();
        directory = folder;
    }
    selectedLane = lane;
    selectedPhysical = physical;
    keyword = saved["keyword"].toString();
    searchKind = saved["searchKind"].toString("song");
    status = saved["status"].toString();
    searchCursor = nonnegative(saved["searchCursor"]);
    playlistCursor = nonnegative(saved["playlistCursor"]);
    albumCursor = nonnegative(saved["albumCursor"]);
    likedCursor = nonnegative(saved["likedCursor"]);
    if (reloadAppleSongs) {
        likedCursor = 0;
        clearLikedIDs();
    } else if (!isLocal() && saved["likedIDs"].isArray()) {
        replaceLikedIDs(saved["likedIDs"].toArray());
    } else {
        clearLikedIDs();
    }
    groupName = saved["groupName"].toString();
    groupLane = std::clamp(saved["groupLane"].toInt(-1), -1, 4);
    groupIndices.clear();
    for (const auto &value : saved["groupIndices"].toArray()) {
        groupIndices.append(nonnegative(value));
    }
    if (reloadAppleSongs && groupLane == 1) {
        groupIndices.clear();
        groupLane = -1;
        groupName.clear();
    }
    current = saved["current"].toObject();
    if (isHiddenPlaylist(current)) {
        current = {};
    }
    tracks = saved["tracks"].toArray();
    trackIDs = saved["trackIDs"].toArray();
    trackCursor = nonnegative(saved["trackCursor"]);
    albumLoaded = saved["albumLoaded"].toBool();
    playContext = visiblePlaylistItems(saved["playContext"].toArray());
    privateSelection = saved["privateSelection"].toBool();
    directoryInfo = saved["directoryInfo"].toBool();
    wantsSongDetails = saved["wantsSongDetails"].toBool();
    detailLoading = directoryLoading = trackLoad = false;
    const auto discovery = saved["discover"].toObject();
    discover->tab = discovery["tab"].toString("playlists");
    discover->items = discovery["items"].toArray();
    discover->offset = nonnegative(discovery["offset"]);
    discover->more = discovery["more"].toBool();
    discover->category = discovery["category"].toString("全部");
    discover->newSongArea = discovery["newSongArea"].toString("5");
    coverImage.clear();
    coverKey.clear();
    emit musicIdentityRequested(current["key"].toString());
    loadCover(current);
    if (isLocal()) {
        ensureLocalCollections();
        if (!local->songs().isEmpty()) {
            refreshLocal();
        } else {
            changed();
        }
    } else {
        changed();
    }
    if (saved["searchLoading"].toBool() && !keyword.isEmpty()) {
        if (searchKind == "all") {
            searchAll(keyword);
        } else {
            search(keyword, searchKind, !lists[0].isEmpty());
        }
    }
    if (saved["directoryLoading"].toBool() && directory && directory->songs.isEmpty()) {
        const auto item = directory->item;
        directory = directory->parent;
        enterDirectory(item);
    } else if (saved["detailLoading"].toBool() && !current.isEmpty()) {
        choose(current, directoryInfo, wantsSongDetails);
    }
    if (isSiren()) {
        if (!collections) {
            collections = std::make_unique<LocalCollections>(provider, QString(), this);
        }
        if (!sirenSongs.isEmpty()) {
            lists[3] = sirenSongs;
            lists[4] = sirenAlbums;
            totals[3] = int(lists[3].size());
            totals[4] = int(lists[4].size());
            hasMore[3] = false;
            hasMore[4] = false;
        }
        // 本地列表从磁盘重建，旧收藏游标不能沿用；歌单封面依赖已恢复的曲库。
        reloadSirenCollections();
        for (int lane = 3; lane <= 4; ++lane) {
            sirenOffsets[lane] = int(lists[lane].size());
        }
    }
    if (!directory && selectedLane > 0 && lists[selectedLane].isEmpty()) {
        if (isSiren()) {
            loadMoreSource(selectedLane);
        } else {
            m_pendingLane = selectedLane;
        }
    }
    return true;
}

QJsonObject NativeApplication::sessionState(bool includePlaybackState) const {
    return {{"version", 1},
            {"library", music.sessionState()},
            {"player", music.player.sessionState(includePlaybackState)},
            {"view", QJsonObject{{"mode", m_scene->mode()},
                                 {"selected", m_scene->selection()},
                                 {"tab", hud.tab},
                                 {"modal", hud.closing ? QString() : hud.modal},
                                 {"queueOffset", hud.queueOffset},
                                 {"settingsScroll", hud.settingsScroll},
                                 {"query", hud.query},
                                 {"groupBy", hud.groupBy},
                                 {"activeGroup", hud.activeGroup},
                                 {"artistTab", hud.artistTab},
                                 {"listOffset", hud.listOffset},
                                 {"trackOffset", hud.trackOffset},
                                 {"bodyOffset", hud.bodyOffset},
                                 {"musicCollection", hud.musicCollection},
                                 {"trackListMode", hud.trackListMode},
                                 {"lyricsMode", hud.lyricsMode}}}};
}

bool NativeApplication::restoreSessionState(const QJsonObject &saved) {
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    if (saved["version"] == 1 && music.deferWebSession(saved["library"].toObject(), [this, saved] {
            if (restoreSessionState(saved)) {
                music.refreshArchive();
                music.restoreArchivePlaybackSelection();
                hud.trackListMode = false;
                hud.lyricsMode = false;
                if (!hud.modal.isEmpty()) {
                    hud.action("close-modal");
                }
            }
        })) {
        return false;
    }
#endif
    if (saved["version"] != 1 || !music.restoreSessionState(saved["library"].toObject())) {
        return false;
    }
    const auto view = saved["view"].toObject();
    const auto modal = view["modal"].toString();
    if (QStringList{"saved", "search", "discover", "queue", "settings", "player", "local"}.contains(modal)) {
        hud.openModal(modal);
    }
    hud.queueOffset = nonnegative(view["queueOffset"]);
    hud.settingsScroll = std::clamp(view["settingsScroll"].toDouble(), 0., hud.settingsScrollMaximum());
    const auto tab = view["tab"].toString();
    hud.tab = QStringList{"overview", "notes", "history"}.contains(tab) ? tab : "overview";
    hud.query = view["query"].toString();
    const auto savedGroupBy = view["groupBy"].toString("none");
    hud.groupBy = MusicGrouping::normalize(savedGroupBy, music.isLocal());
    hud.activeGroup = hud.groupBy == savedGroupBy ? view["activeGroup"].toString() : QString();
    hud.artistTab = view["artistTab"].toString("songs");
    hud.listOffset = nonnegative(view["listOffset"]);
    hud.trackOffset = nonnegative(view["trackOffset"]);
    hud.bodyOffset = nonnegative(view["bodyOffset"]);
    hud.musicCollection = std::clamp(view["musicCollection"].toInt(1), 1, 4);
    hud.trackListMode = view["trackListMode"].toBool();
    hud.lyricsMode = view["lyricsMode"].toBool();
    const auto selected = std::clamp(view["selected"].toInt(), 0, 39);
    m_scene->select(selected);
    m_scene->setMode(view["mode"] == "detail" && !music.current.isEmpty() ? "detail" : "archive");
    if (!m_host->playbackConnection()) {
        music.player.restoreSessionState(saved["player"].toObject());
    }
    return true;
}

void NativeApplication::saveSession() {
#ifdef RHINE_MUSICKIT
    // 后台自动换曲后可能不再收到退出通知，不能用普通快照覆盖播放意图。
    writeSession(QGuiApplication::applicationState() != Qt::ApplicationActive);
#else
    writeSession(false);
#endif
}

void NativeApplication::saveSessionOnExit() {
    writeSession(true);
}

void NativeApplication::writeSession(bool includePlaybackState) {
#ifdef RHINE_COMMUNITY_MUSICKIT_JS
    if (music.webSessionPending()) {
        return;
    }
#endif
    if (m_host->offline) {
        return;
    }
    const auto directory = AppStorage::dataDirectory();
    const auto path = directory + "/session.json";
    const auto bytes = QJsonDocument(sessionState(includePlaybackState)).toJson(QJsonDocument::Compact);
    if (bytes.size() > 64 * 1024 * 1024) {
        qWarning("会话过大，已保留原有存档");
        return;
    }
    if (bytes == m_lastSavedSession && QFile::exists(path)) {
        return;
    }
    QSaveFile file(path);
    if (!QDir().mkpath(directory) || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
        !file.commit()) {
        qWarning("无法保存上次会话");
        return;
    }
    m_lastSavedSession = bytes;
}
