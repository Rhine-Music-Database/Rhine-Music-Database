#pragma once
#include <QString>

// 在线音频开始播放前的同步失败分类；只输出固定标识与文案，不携带原始 URL。
enum class MediaLoadFailure { None, InvalidPosition, SourceRejected, NativeBackendOpenFailed };

inline QString mediaLoadFailureCode(MediaLoadFailure failure) {
    switch (failure) {
    case MediaLoadFailure::InvalidPosition:
        return QStringLiteral("online_media_invalid_position");
    case MediaLoadFailure::SourceRejected:
        return QStringLiteral("online_media_source_rejected");
    case MediaLoadFailure::NativeBackendOpenFailed:
        return QStringLiteral("online_media_native_open_failed");
    case MediaLoadFailure::None:
        break;
    }
    return QStringLiteral("online_media_load_failed");
}

inline bool mediaLoadFailureRecoverable(MediaLoadFailure failure) {
    return failure == MediaLoadFailure::NativeBackendOpenFailed;
}

inline QString mediaLoadFailureMessage(MediaLoadFailure failure) {
    switch (failure) {
    case MediaLoadFailure::InvalidPosition:
        return QStringLiteral("播放位置无效，请重新开始播放");
    case MediaLoadFailure::SourceRejected:
        return QStringLiteral("音频地址不受支持，请检查音源设置后重试");
    case MediaLoadFailure::NativeBackendOpenFailed:
        return QStringLiteral("播放组件启动失败，请重试");
    case MediaLoadFailure::None:
        break;
    }
    return QStringLiteral("音频加载失败，请重试");
}
