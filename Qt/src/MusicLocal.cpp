#include "MusicLibrary.h"
#include "MusicData.h"
#include "ProviderRegistry.h"
#include <QFileInfo>
#include <QHash>
#include <utility>

namespace {
void refreshDirectory(MusicDirectory &folder, const QJsonArray &songs) {
    folder.updateSongs(songs, folder.sortField);
    folder.ids = {};
    for (const auto &song : songs) {
        folder.ids.append(song.toObject()["id"]);
    }
    folder.cursor = folder.ids.size();
    if (folder.item["kind"] == "album") {
        // 重扫后旧的聚合值不能作为新标签的回退值，尤其是被删除的封面。
        folder.item.remove("cover");
        folder.item.remove("artist");
        folder.item.remove("date");
        folder.item = LocalMusicLibrary::enrichAlbum(std::move(folder.item), songs);
    } else {
        folder.item["trackCount"] = songs.size();
    }
}
}

QString MusicLibrary::localLikedPlaylistId() {
    return QStringLiteral("local-liked");
}

bool MusicLibrary::isLocalLikedItem(const QJsonObject &value) {
    return value.value("provider").toString() == QStringLiteral("local") &&
           value.value("kind").toString() == QStringLiteral("playlist") &&
           value.value("id").toString() == localLikedPlaylistId();
}

void MusicLibrary::ensureLocalCollections() {
    if (!isLocal()) {
        return;
    }
    if (!collections || collections->provider() != QStringLiteral("local")) {
        collections = std::make_unique<LocalCollections>(QStringLiteral("local"), QString(), this);
    }
}

QJsonArray MusicLibrary::localLikedSongs() const {
    QJsonArray result;
    if (!isLocal() || !collections || collections->provider() != QStringLiteral("local") || !local) {
        return result;
    }
    QHash<QString, QJsonObject> indexed;
    for (const auto &entry : local->songs()) {
        const auto song = entry.toObject();
        indexed.insert(song.value("id").toString(), song);
    }
    QSet<QString> seen;
    for (const auto &id : collections->likedIDs()) {
        if (seen.contains(id)) {
            continue;
        }
        seen.insert(id);
        const auto found = indexed.constFind(id);
        if (found != indexed.cend()) {
            result.append(*found);
        }
    }
    return result;
}

/** 更新本地栏目并清理已移除歌曲的队列引用；后台索引不会切换在线平台的界面状态。 */
void MusicLibrary::refreshLocal() {
    if (!isLocal()) {
        return;
    }
    ensureLocalCollections();
    const auto descriptorColumns = ProviderRegistry::instance().columns("local");
    if (!descriptorColumns.isEmpty()) {
        columns = descriptorColumns;
    }
    lists[1] = local->songs();
    lists[2] = visiblePlaylistItems(local->collections("folder"));
    if (!lists[1].isEmpty()) {
        auto likedItem = MusicData::item("playlist", localLikedPlaylistId(), QStringLiteral("喜欢的歌曲"), QString(),
                                         QStringLiteral("local"));
        likedItem["description"] = QStringLiteral("本地收藏 · 仅保存在本机");
        likedItem["trackCount"] = static_cast<int>(localLikedSongs().size());
        lists[2].prepend(likedItem);
    }
    lists[3] = visiblePlaylistItems(local->collections("album"));
    lists[4] = local->collections("artist");
    if (!m_searchAll) {
        lists[0] = visiblePlaylistItems(local->search(keyword, searchKind));
    }
    for (int lane = m_searchAll ? 1 : 0; lane < 5; ++lane) {
        totals[lane] = lists[lane].size();
        hasMore[lane] = false;
    }
    if (!local->busy) {
        details.clear();
        // 已打开过的专辑即使曲数不变也可能换过标签。只为加载过的目录收集曲目，
        // 复用下方的索引遍历，避免为每张缓存专辑重新扫描整个曲库。
        const auto loadedLocalAlbum = [](const ArchiveEntry &entry) {
            return entry.loaded && entry.folder && entry.item["provider"] == "local" && entry.item["kind"] == "album";
        };
        QHash<QString, QJsonArray> cachedAlbums;
        for (const auto &entry : std::as_const(m_archiveEntries)) {
            if (loadedLocalAlbum(entry)) {
                cachedAlbums.insert(entry.item["id"].toString(), {});
            }
        }
        QHash<QString, QJsonObject> indexed;
        for (const auto &entry : lists[1]) {
            const auto song = entry.toObject();
            indexed.insert(song["path"].toString(), song);
            if (auto album = cachedAlbums.find(song["albumID"].toString()); album != cachedAlbums.end()) {
                album->append(song);
            }
        }
        bool currentAlbumCached = false;
        for (auto &entry : m_archiveEntries) {
            if (!loadedLocalAlbum(entry)) {
                continue;
            }
            currentAlbumCached |= entry.folder == directory;
            const auto songs = cachedAlbums.value(entry.item.value("id").toString());
            if (entry.folder->songs != songs) {
                refreshDirectory(*entry.folder, songs);
                entry.item = entry.folder->item;
            }
        }
        if (current.value("kind") == "song" && indexed.contains(current.value("path").toString())) {
            const auto replacement = indexed.value(current.value("path").toString());
            const bool changedFile = current.value("fingerprint") != replacement["fingerprint"];
            if (albumLoaded || changedFile) {
                albumLoaded = false;
                trackCursor = 0;
                tracks = {};
                trackIDs = {};
                current = replacement;
            }
            if (changedFile) {
                ++m_selectionGeneration;
                coverImage.clear();
                coverKey.clear();
                loadCover(current);
            }
        }
        for (int index = int(player.queue.size()) - 1; index >= 0; --index) {
            const auto track = player.queue.at(index);
            const auto path = track["path"].toString();
            // GUI 重新连接时本地索引可能尚未恢复；仍可读的后台曲目不能因此被停止。
            const bool missing =
                !indexed.contains(path) && (!host->playbackConnection() || !QFileInfo(path).isReadable());
            if (track["provider"] == "local" && missing) {
                if (index == player.queue.index()) {
                    player.stop();
                    break;
                }
                player.remove(index);
            }
        }
        if (directory && directory->item["key"] != "playback:queue" &&
            !(archiveViewing() && directory->item["virtual"].toBool())) {
            if (!currentAlbumCached) {
                const bool liked = isLocalLikedItem(directory->item);
                refreshDirectory(*directory, liked ? localLikedSongs() : local->tracks(directory->item));
            }
            if (directoryInfo) {
                const bool coverChanged = current.value("cover") != directory->item.value("cover");
                current = directory->item;
                if (current["kind"] == "album") {
                    tracks = directory->orderedSongs();
                    trackIDs = directory->ids;
                }
                if (coverChanged) {
                    ++m_selectionGeneration;
                    coverImage.clear();
                    coverKey.clear();
                    loadCover(current);
                }
            }
        }
        if (!current.isEmpty() && current.value("kind") == "song" &&
            !local->contains(current.value("path").toString())) {
            choose({});
        }
    }
    status = local->status;
    changed();
}
void MusicLibrary::importLocal(const QStringList &paths) {
    if (isLocal()) {
        local->importPaths(paths);
    }
}
void MusicLibrary::searchLocal(QString text, QString kind) {
    ++m_generation;
    if (!kind.isEmpty()) {
        searchKind = kind;
    }
    keyword = text.trimmed();
    searchLoading = false;
    groupLane = -1;
    groupIndices.clear();
    groupName.clear();
    lists[0] = local->search(keyword, searchKind);
    totals[0] = lists[0].size();
    hasMore[0] = false;
    offsets[0] = 0;
    rowMemory[0] = 0;
    setSearchStatus(QStringLiteral("本地检索：%1 条结果").arg(totals[0]));
    changed();
}
