#pragma once
#include "../../apple-music/SongInfo.h"

// 社区版在限流提示和资料署名中显示服务名称，原生版沿用其发行文案。
inline AppleMusic::SongLabels webSongLabels() {
    return {QStringLiteral("网易云音乐请求受限，请稍后重试"), QStringLiteral("来源：网易云音乐百科")};
}
