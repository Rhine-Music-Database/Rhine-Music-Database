#include "PlaylistEdit.h"
#include <algorithm>
#include <array>
#include <unordered_map>
#include <unordered_set>

const char *rhineCheckPlaylistEntry(RhinePlaylistEntry r) {
    if (!r.nativeID && !r.nativeItem && !r.nativeCatalog) {
        return "歌单包含不可用的曲目";
    }
    const std::array local{r.nativeID, r.nativeItem, r.nativeCatalog};
    const std::array remote{r.remoteID, r.remoteItem, r.remoteCatalog, r.linkedCatalog};
    for (const auto id : local) {
        if (id && std::find(remote.begin(), remote.end(), id) != remote.end()) {
            return nullptr;
        }
    }
    return "歌单顺序尚未同步，请稍后重试";
}

const char *rhinePlaylistEdit(RhinePlaylistAction action, const RhinePlaylistEntry *entries, int32_t count,
                              int32_t target, int32_t libraryID, int32_t *order) {
    const bool move = action == RhinePlaylistReorder;
    if (!entries || !order || count < 1 || (move && count < 2) ||
        (!move && (action != RhinePlaylistRemove || !target))) {
        return "歌单曲目不完整或重复，请刷新后重试";
    }
    std::unordered_map<int32_t, int32_t> positions;
    std::unordered_set<int32_t> seen;
    if (move) {
        positions.reserve(count);
        seen.reserve(size_t(count) * 2);
    }
    int removed = -1;
    for (int32_t i = 0; i < count; ++i) {
        const auto &r = entries[i];
        const std::array local{r.nativeID, r.nativeItem, r.nativeCatalog};
        const std::array remote{r.remoteID, r.remoteItem, r.remoteCatalog, r.linkedCatalog};
        if (auto error = rhineCheckPlaylistEntry(r)) {
            return error;
        }
        if (move) {
            const auto catalog = r.linkedCatalog ? r.linkedCatalog : r.remoteCatalog;
            const auto linked = catalog ? catalog : r.libraryID;
            const auto id = r.libraryID ? linked : r.remoteID;
            if (!r.song || !r.expected || (id != r.expected && r.libraryID != r.expected) ||
                !positions.emplace(r.expected, i).second) {
                return "歌单顺序不同步或含重复曲目，请刷新后重试";
            }
            const auto exists = [&](auto value) { return value && seen.contains(value); };
            if (std::any_of(local.begin(), local.end(), exists) ||
                std::any_of(remote.begin(), remote.end(), exists)) {
                return "歌单顺序不同步或含重复曲目，请刷新后重试";
            }
            for (auto value : local) {
                if (value) {
                    seen.insert(value);
                }
            }
            for (auto value : remote) {
                if (value) {
                    seen.insert(value);
                }
            }
        } else {
            const auto matches = [&](auto id) { return id && (id == target || id == libraryID); };
            if (std::any_of(local.begin(), local.end(), matches) ||
                std::any_of(remote.begin(), remote.end(), matches)) {
                if (removed >= 0) {
                    return "歌单有重复歌曲，无法单独移除";
                }
                if (!r.song) {
                    return "歌单包含不可用的曲目";
                }
                removed = i;
            }
        }
    }
    if (!move && removed < 0) {
        return "未在歌单中找到此曲，请刷新后重试";
    }
    for (int32_t i = 0; i < count; ++i) {
        if (move) {
            const auto match = positions.find(entries[i].requested);
            if (match == positions.end()) {
                return "歌单顺序不同步或含重复曲目，请刷新后重试";
            }
            order[i] = match->second;
            positions.erase(match);
        } else if (i != removed) {
            order[i - (i > removed)] = i;
        }
    }
    return nullptr;
}
