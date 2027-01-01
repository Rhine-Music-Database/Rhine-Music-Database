#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// 判断是否还有下一页时采用 SDK 原始条数。过滤或去重后的数量不能用作偏移量。
static inline bool rhineHasMoreCatalogRows(int64_t offset, int64_t count, int64_t total, bool hasCursor) {
    return count > 0 && offset >= 0 && (hasCursor || (total > offset && count < total - offset));
}

// 原生 MusicKit 在获取曲目之前就要决定是否展开目录关联。与 Qt 使用同一判定，
// 缺少任何标志都不能把同名的普通歌单识别为喜爱歌曲。调用处先核对资料库歌单类型。
static inline bool rhineIsFavoritePlaylist(const char *title, size_t length, bool readOnly, bool isPrivate,
                                           bool hasCatalog, bool hasGlobalId) {
    if (!readOnly || !isPrivate || !hasCatalog || !hasGlobalId || !title || strlen(title) != length) {
        return false;
    }
    static const char *const names[] = {"喜爱歌曲", "喜爱的歌曲", "喜愛歌曲",       "喜愛的歌曲",
                                        "最愛歌曲", "最愛的歌曲", "Favorite Songs", "Favourite Songs"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (strcmp(title, names[i]) == 0) {
            return true;
        }
    }
    return false;
}
