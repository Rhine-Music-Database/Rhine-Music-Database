#include "NativeHud.h"
#include "MusicData.h"
#include <QPointer>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
QString trackKey(const QJsonValue &value) {
    return PlaybackQueue::identity(value.toObject());
}

bool canCollect(const MusicLibrary &music) {
    return music.canMutate("/playlist/tracks") &&
           (music.isSiren() || (!music.uid.isEmpty() && !music.accountExpired));
}

// 来源按歌曲 ID 删除，不能把重复收录的其中一行误删成整组。
bool hasDuplicateSelection(const MusicDirectory &folder, const QJsonArray &selected) {
    QSet<QString> deleting;
    for (const auto &value : selected) {
        const auto id = value.toObject()["id"].toString();
        if (deleting.contains(id)) {
            return true;
        }
        deleting.insert(id);
    }
    // 选区已经按歌曲去重。完整 ID 列表可发现未加载的重复项，歌曲列表覆盖未提供 ID 的来源。
    const auto repeated = [&](const QJsonArray &entries, const auto &idOf) {
        QSet<QString> seen;
        for (const auto &entry : entries) {
            const auto id = idOf(entry);
            if (!deleting.contains(id)) {
                continue;
            }
            if (seen.contains(id)) {
                return true;
            }
            seen.insert(id);
        }
        return false;
    };
    return repeated(folder.ids, [](const QJsonValue &id) { return id.toString(); }) ||
           repeated(folder.songs, [](const QJsonValue &song) { return song.toObject()["id"].toString(); });
}

bool canRemove(const MusicLibrary &music) {
    return music.directory && music.directory->item["id"] == music.current["id"] &&
           music.canRemovePlaylistTrack(music.directory->item);
}
}

bool NativeHud::sameCollection() const {
    return MusicData::isTrackCollection(m_music->current["kind"].toString()) &&
           m_music->current["key"] == m_collectionEdit.key &&
           m_music->accountGeneration() == m_collectionEdit.account &&
           m_music->directory == m_collectionEdit.directory.lock();
}

// 按钮位置来自 QML 的安全区和实际字号。窗口逻辑坐标只在这里换算为 HUD 舞台坐标。
void NativeHud::drawPlaylistNameBar(double unit) {
    if (playlistNameBar.size() != 2) {
        return;
    }
    ResponsiveHudCanvas canvas(*m_glyphs, unit, 1080. / unit, true, true, true);
    for (const auto &value : playlistNameBar) {
        const auto button = value.toMap();
        const auto rect = button.value("bounds").toRectF();
        const auto label = button.value("text").toString();
        if (rect.isEmpty() || label.isEmpty()) {
            return;
        }
        const bool enabled = button.value("enabled").toBool();
        const bool primary = button.value("primary").toBool();
        const bool pressed = button.value("pressed").toBool();
        canvas.beginGlassSurface(rect, rect.height() / 2.);
        if (primary && enabled) {
            auto tint = canvas.amber;
            tint[3] = pressed ? .72 : .90;
            canvas.roundedFill(rect, rect.height() / 2., tint);
        } else if (pressed) {
            canvas.roundedFill(rect, rect.height() / 2., {1., 1., 1., .16});
        }
        if (button.value("focused").toBool()) {
            canvas.border(rect.adjusted(2., 2., -2., -2.), primary && enabled ? canvas.paper : canvas.ink,
                          HudUi::Shape::Capsule);
        }
        // 玻璃合成后比纸面更亮，禁用文字需要比普通次级文字更高的亮度。
        const auto foreground = !enabled ? QJsonArray{.79, .83, .90, 1.} : primary ? canvas.paper : canvas.ink;
        canvas.centered(label, rect.center().x(), rect.center().y(), button.value("fontSize").toDouble(),
                        primary ? "demibold" : "regular", foreground);
        canvas.endGlassSurface();
    }
    glassSurfaces = std::move(canvas.glassSurfaces);
}

void NativeHud::resetCollectionEdit() {
    if (m_sortRequest && m_sortRequest->selectAll) {
        m_sortRequest.reset();
    }
    ++m_collectionRevision;
    ++m_batchToken;
    m_collectionEdit = {};
}

void NativeHud::prepareCollectionCard(CollectionDetailCard::Model &card) {
    auto &edit = m_collectionEdit;
    const auto &music = *m_music;
    if (!sameCollection()) {
        resetCollectionEdit();
        edit.key = music.current["key"].toString();
        edit.account = music.accountGeneration();
        edit.directory = music.directory;
    }
    const bool syncing = !edit.orderPreview.isEmpty();
    const bool busy = !edit.pending.isEmpty();
    const bool loading = m_sortRequest && m_sortRequest->selectAll;
    card.selecting = edit.selecting;
    if (!edit.selecting) {
        if (card.loadedCount > 0) {
            card.select = {"选择", "playlist:select"};
        }
        if (!card.source.action.isEmpty() || !card.rename.action.isEmpty() || !card.remove.action.isEmpty() ||
            !card.returnToPlayback.action.isEmpty()) {
            card.options = {edit.expanded ? "收起" : "更多", "playlist:options", edit.expanded};
        }
        if (music.directory && m_responsive.compact()) {
            static const QHash<QString, QString> labels{
                {"title", "歌名"}, {"album", "专辑"}, {"artist", "歌手"}, {"manual", "本机"}};
            card.sort.label = labels.value(music.directory->sortField, "默认");
            if (music.directory->sortDescending) {
                card.sort.label += "↓";
            }
        } else if (music.directory && music.directory->sortField == "manual") {
            card.sort.label = "本机顺序 ▾";
        }
        return;
    }
    card.select = {busy || loading ? "停止" : "完成", "playlist:done"};
    const bool all = !trackPaging().more && !edit.checked.isEmpty() && edit.checked.size() == m_distinctTrackCount;
    if (!syncing && !busy && !loading) {
        card.selectAll = {all ? "取消全选" : "全选", "playlist:all"};
    }
    card.selectionTitle = QStringLiteral("已选 %1 首").arg(edit.checked.size());
    card.canMove = !syncing && !music.writeLoading && !busy && !loading && card.loadedCount > 1 && m_trackFilter.isEmpty() &&
                   !music.directoryLoading && !music.trackLoad && !music.detailLoading;
    if (syncing) {
        card.selectionHint = "正在同步曲目顺序…";
    } else if (busy) {
        card.selectionHint = QStringLiteral("正在%1 · %2 / %3")
                                 .arg(edit.removing ? "移除" : "收藏")
                                 .arg(edit.completed)
                                 .arg(edit.pending.size());
    } else if (loading) {
        card.selectionHint = QStringLiteral("正在载入全部曲目 · 已载入 %1 首").arg(m_sortTracks.size());
    } else if (!edit.notice.isEmpty()) {
        card.selectionHint = edit.notice;
    } else if (!m_trackFilter.isEmpty()) {
        card.selectionHint = "仅选择搜索结果 · 清空搜索后可排序";
    } else if (card.canMove) {
        card.selectionHint = music.canSyncPlaylistOrder()
                                 ? QStringLiteral("拖动右侧手柄，松开后同步至") + music.providerName()
                                 : QStringLiteral("拖动右侧手柄调整本机顺序");
    }
    if ((!card.canMove && !edit.drag.dropping) || !modal.isEmpty() || edit.drag.order.size() != card.loadedCount) {
        edit.drag = {};
    }
    if (edit.drag.active()) {
        edit.drag.advance(lastTime, reduced);
        card.reorder = edit.drag;
    }
    const bool enabled = !syncing && !busy && !loading && !edit.checked.isEmpty();
    card.batchActions.append({"下一首播放", "playlist:next", false, enabled});
    if (canCollect(music)) {
        card.batchActions.append({"收藏到歌单", "playlist:collect", false, enabled && !music.writeLoading});
    }
    if (canRemove(music)) {
        card.batchActions.append({"移除", "playlist:remove", false, enabled && !music.writeLoading});
    }
}

QJsonArray NativeHud::selectedCollectionTracks() const {
    QJsonArray songs;
    // 同曲的所有收录共享勾选状态。按第一次出现的显示顺序，每首只提交一次。
    auto remaining = m_collectionEdit.checked;
    for (const int index : m_trackOrder) {
        const auto value = m_sortTracks.at(index);
        if (remaining.remove(trackKey(value))) {
            songs.append(value);
            if (remaining.isEmpty()) {
                break;
            }
        }
    }
    return songs;
}

void NativeHud::selectCollectionResults() {
    // 补页结束时下一帧尚未重建显示索引，必须从最新目录重新取匹配结果。
    const auto songs = m_music->directory ? m_music->directory->orderedSongs() : m_music->tracks;
    const auto ids = m_music->directory ? m_music->directory->ids : m_music->trackIDs;
    if (songs.size() < ids.size()) {
        m_collectionEdit.notice = "部分曲目不可用，仅选择可读取的歌曲";
    }
    auto &checked = m_collectionEdit.checked;
    checked.clear();
    for (const int index : MusicData::searchOrder(songs, m_trackFilter, "none", true)) {
        checked.insert(trackKey(songs.at(index)));
    }
}

/** 同一落点只更新手势坐标。跨行时才重排索引，不复制封面和曲目数据。 */
void NativeHud::previewCollectionMove(int from, int to, double centerY) {
    auto &drag = m_collectionEdit.drag;
    const auto &music = *m_music;
    if (from < 0 || to < 0 || from >= m_trackOrder.size() || to >= m_trackOrder.size() ||
        !m_trackFilter.isEmpty() || music.directoryLoading || music.trackLoad || music.detailLoading ||
        music.writeLoading || !std::isfinite(centerY)) {
        drag = {};
        return;
    }
    if (drag.dropping || drag.source != from) {
        drag = {};
    }
    drag.centerY = centerY;
    if (drag.target == to) {
        return;
    }
    const auto &checked = m_collectionEdit.checked;
    const auto selected = [&](int row) {
        return checked.contains(trackKey(m_sortTracks.at(m_trackOrder.at(row))));
    };
    const bool group = selected(from) && checked.size() > 1;
    QVector<int> order(m_trackOrder.size());
    std::iota(order.begin(), order.end(), 0);
    if (!group || from == to) {
        order.move(from, to);
    } else {
        // 保持组内顺序，以抓住的那首歌为锚点，只有首尾不足以容纳整组时才靠边。
        QVector<int> moved;
        QVector<int> remaining;
        for (int row = 0; row < order.size(); ++row) {
            (selected(row) ? moved : remaining).append(row);
        }
        const int begin = std::clamp(to - int(moved.indexOf(from)), 0, int(remaining.size()));
        std::copy_n(remaining.cbegin(), begin, order.begin());
        std::copy(moved.cbegin(), moved.cend(), order.begin() + begin);
        std::copy(remaining.cbegin() + begin, remaining.cend(), order.begin() + begin + moved.size());
    }
    drag.retarget(std::move(order), from, to, group ? int(checked.size()) : 1);
}

void NativeHud::moveCollectionTracks(int from, int to) {
    auto &drag = m_collectionEdit.drag;
    const bool previewed = drag.active() && !drag.dropping && drag.source == from;
    previewCollectionMove(from, to, drag.centerY);
    if (!drag.active()) {
        return;
    }
    QJsonArray songs;
    for (const auto index : drag.order) {
        songs.append(m_sortTracks.at(m_trackOrder.at(index)));
    }
    const auto moved = drag.count;
    if (previewed && !reduced) {
        // 数据提交后，落点槽位就是新的行号。让未完成的让位动画连续播放。
        drag.dropping = true;
        drag.source = drag.landing;
        std::iota(drag.order.begin(), drag.order.end(), 0);
    } else {
        drag = {};
    }
    auto &music = *m_music;
    if (from == to || (!music.directory && songs == music.tracks) ||
        (music.directory && songs == music.directory->orderedSongs())) {
        return;
    }
    if (music.canSyncPlaylistOrder()) {
        m_collectionEdit.orderPreview = songs;
        const auto token = ++m_batchToken;
        const QPointer<NativeHud> owner(this);
        music.syncPlaylistOrder(songs, [owner, token](bool ok) {
            if (!owner || token != owner->m_batchToken || !owner->sameCollection()) {
                return;
            }
            auto &state = owner->m_collectionEdit;
            state.orderPreview = {};
            if (!ok) {
                state.drag = {};
            } else if (!owner->m_music->directory) {
                owner->detailSort = "none";
                owner->detailSortDescending = false;
            }
            state.notice = (ok ? QStringLiteral("曲目顺序") : QStringLiteral("顺序未同步 · ")) +
                           owner->m_music->status;
            owner->m_host->invalidate();
        });
        return;
    }
    if (music.directory) {
        music.setManualOrder(songs);
    } else {
        music.tracks = songs;
        detailSort = "none";
        detailSortDescending = false;
        music.changed();
    }
    m_collectionEdit.notice = QStringLiteral("已调整 %1 首的本机顺序").arg(moved);
}

void NativeHud::changeCollectionSelection(const QStringList &parts, const QJsonArray &songs) {
    auto &music = *m_music;
    auto &edit = m_collectionEdit;
    const auto name = parts.value(1);
    if (name == "all") {
        if (trackPaging().more) {
            m_sortRequest = SortRequest{music.provider,
                                        music.accountGeneration(),
                                        m_searchGeneration,
                                        edit.key,
                                        music.directory,
                                        -1,
                                        true};
            QTimer::singleShot(0, this, &NativeHud::continueSort);
        } else if (edit.checked.size() == m_distinctTrackCount) {
            edit.checked.clear();
        } else {
            selectCollectionResults();
        }
        return;
    }
    if (name == "check" || name == "move" || name == "grip") {
        bool valid = false;
        const int row = parts.value(3).toInt(&valid);
        if (!valid || row < 0 || row >= m_trackOrder.size() ||
            parts.value(2).toULongLong() != m_collectionRevision) {
            return;
        }
        if (name == "move") {
            const int target = parts.value(4).toInt(&valid);
            if (valid) {
                moveCollectionTracks(row, target);
            }
        } else if (name == "grip") {
            moveCollectionTracks(row, 0);
        } else {
            const auto key = trackKey(songs.at(m_trackOrder.at(row)));
            if (!edit.checked.remove(key)) {
                edit.checked.insert(key);
            }
        }
        return;
    }
}

void NativeHud::collectionAction(const QStringList &parts) {
    auto &music = *m_music;
    auto &edit = m_collectionEdit;
    const auto name = parts.value(1);
    if (frame["mode"] != "detail" || !sameCollection() || closing) {
        return;
    }
    if (name == "pick" && modal == "playlist-picker" && edit.selecting) {
        const auto id = parts.mid(2).join(':');
        const int index = MusicData::indexOfId(music.lists[2], id);
        const auto target = music.lists[2].at(index).toObject();
        const bool allowed =
            music.isAppleMusic() ? target["canAddTracks"].toBool() : music.canEditPlaylist(target);
        const bool sameTarget = music.current["kind"] == "playlist" && id == music.current["id"];
        if (index >= 0 && allowed && !sameTarget && canCollect(music)) {
            closeModal();
            startPlaylistBatch(id, false, selectedCollectionTracks());
        }
        return;
    }
    if (!modal.isEmpty()) {
        return;
    }
    if (name == "cancel-drag") {
        edit.drag = {};
        return;
    }
    if (name == "done") {
        resetCollectionEdit();
        return;
    }
    if (!edit.selecting) {
        if (name == "select" && !m_trackOrder.isEmpty()) {
            edit.selecting = true;
            edit.expanded = false;
            playlistSearchActive = false;
        } else if (name == "options") {
            edit.expanded = !edit.expanded;
        }
        return;
    }
    if (!edit.orderPreview.isEmpty() || !edit.pending.isEmpty() || (m_sortRequest && m_sortRequest->selectAll)) {
        return;
    }
    const auto songs = music.directory ? music.directory->orderedSongs() : music.tracks;
    if (songs != m_sortTracks) {
        return;
    }
    if (name == "drag") {
        bool valid = false;
        const int from = parts.value(3).toInt(&valid);
        if (!valid || parts.value(2).toULongLong() != m_collectionRevision) {
            return;
        }
        const int to = parts.value(4).toInt(&valid);
        if (!valid) {
            return;
        }
        const double centerY = parts.value(5).toDouble(&valid);
        if (valid) {
            previewCollectionMove(from, to, centerY);
        }
        return;
    }
    if (name != "move") {
        edit.drag = {};
    }
    edit.notice.clear();
    if (name == "all" || name == "check" || name == "move" || name == "grip") {
        changeCollectionSelection(parts, songs);
        return;
    }
    auto selected = selectedCollectionTracks();
    if (selected.isEmpty()) {
        return;
    }
    if (name == "next") {
        // 桌面服务快照按身份去重，全选时保留当前播放位置，避免重复入队后误报失败。
        const auto current = PlaybackQueue::identity(music.player.queue.current());
        for (int index = int(selected.size()) - 1; index >= 0; --index) {
            if (trackKey(selected.at(index)) == current) {
                selected.removeAt(index);
            }
        }
        if (selected.isEmpty()) {
            edit.notice = "这首歌正在播放";
        } else if (music.player.enqueueNext(selected)) {
            edit.checked.clear();
            edit.notice = QStringLiteral("已将 %1 首排到下一首").arg(selected.size());
        } else {
            edit.notice = "未能加入队列，请重试";
        }
    } else if (name == "collect" && canCollect(music) && !music.writeLoading) {
        openModal("playlist-picker");
        if (music.lists[2].isEmpty()) {
            music.loadMoreSource(2);
        }
    } else if (name == "remove" && canRemove(music)) {
        if (hasDuplicateSelection(*music.directory, selected)) {
            edit.notice = "有重复收录的歌曲，无法单独移除";
            return;
        }
        const auto id = music.directory->item["id"].toString();
        const auto token = m_batchToken;
        confirmTitle = QStringLiteral("移除 %1 首歌曲？ · %2")
                           .arg(selected.size())
                           .arg(music.current["title"].toString());
        confirmMessage = "仅从此歌单移除，保留音乐文件和播放队列。";
        confirmLabel = "确认移除";
        m_confirm = [this, id, selected, token] {
            if (token == m_batchToken && sameCollection()) {
                startPlaylistBatch(id, true, selected);
            }
        };
        openModal("confirm");
    }
}

void NativeHud::startPlaylistBatch(QString target, bool remove, QJsonArray songs) {
    if (songs.isEmpty() || !m_collectionEdit.pending.isEmpty() || m_music->writeLoading) {
        return;
    }
    m_collectionEdit.target = target;
    m_collectionEdit.removing = remove;
    m_collectionEdit.pending = songs;
    m_collectionEdit.completed = 0;
    writePlaylistTrack(++m_batchToken);
}

/** 复用来源单曲写入契约，逐首确认后再提交下一首。失败保留未完成选区，不自动重试。 */
void NativeHud::writePlaylistTrack(quint64 token) {
    auto &edit = m_collectionEdit;
    auto &music = *m_music;
    if (token != m_batchToken || !sameCollection() || frame["mode"] != "detail") {
        return;
    }
    const auto song = edit.pending.at(edit.completed).toObject();
    const QPointer<NativeHud> owner(this);
    const auto complete = [owner, token, song](bool ok) {
        if (!owner || token != owner->m_batchToken || !owner->sameCollection()) {
            return;
        }
        auto &state = owner->m_collectionEdit;
        if (ok) {
            state.checked.remove(PlaybackQueue::identity(song));
            ++state.completed;
        }
        if (!ok || state.completed == state.pending.size()) {
            const auto verb = state.removing ? QStringLiteral("移除") : QStringLiteral("收藏");
            state.notice = QStringLiteral("已%1 %2 首").arg(verb).arg(state.completed);
            if (!ok) {
                state.notice += " · 写入失败，请核对后重试";
            }
            state.pending = {};
        } else {
            QTimer::singleShot(0, owner, [owner, token] { owner->writePlaylistTrack(token); });
        }
        owner->m_host->invalidate();
    };
    if (!edit.removing && (!canCollect(music) || MusicData::indexOfId(music.lists[2], edit.target) < 0)) {
        complete(false);
        return;
    }
    if (edit.removing && (!canRemove(music) || music.directory->item["id"] != edit.target ||
                          MusicData::indexOfId(music.directory->songs, song["id"].toString()) < 0)) {
        complete(false);
        return;
    }
    music.playlistTrack(edit.target, song, edit.removing, complete);
}
