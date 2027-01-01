#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
// 每次规划中相同的字符串编号映射为相同的正整数。0 代表缺失。
typedef struct {
    int32_t nativeID;
    int32_t nativeItem;
    int32_t nativeCatalog;
    int32_t remoteID;
    int32_t remoteItem;
    int32_t remoteCatalog;
    int32_t linkedCatalog;
    int32_t libraryID;
    int32_t expected;
    int32_t requested;
    int32_t song;
} RhinePlaylistEntry;

typedef enum { RhinePlaylistRemove, RhinePlaylistReorder } RhinePlaylistAction;

// 投影期间即可中止不一致的快照，不必等整张大歌单完成转换。
const char *rhineCheckPlaylistEntry(RhinePlaylistEntry row);

// 调用方拥有等长的输入和输出缓冲区。仅在返回空指针时使用输出，移除后的长度为 count - 1。
const char *rhinePlaylistEdit(RhinePlaylistAction action, const RhinePlaylistEntry *entries, int32_t count,
                              int32_t target, int32_t libraryID, int32_t *order);
#ifdef __cplusplus
}
#endif
