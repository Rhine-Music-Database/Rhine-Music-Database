#pragma once
#include <QtGlobal>
#include <QMarginsF>
#include <QObject>
#include "MobileTarget.h"

// 平台特性宏
namespace PlatformFeatures {
#if defined(Q_OS_ANDROID) || defined(Q_OS_HARMONY) || defined(Q_OS_IOS)
inline constexpr bool TouchInterface = true;
#else
inline constexpr bool TouchInterface = false;
#endif
#if defined(RHINE_APP_STORE) && defined(Q_OS_IOS)
void requestMusicAuthorization(QObject *owner);
#endif
#if (defined(RHINE_APP_STORE) || (defined(Q_OS_ANDROID) && defined(RHINE_MUSICKIT))) && \
    (defined(Q_OS_IOS) || defined(Q_OS_ANDROID) || !defined(USE_MUSICKIT_MOCK))
int musicAuthorization();
#endif
#ifdef Q_OS_MACOS
inline constexpr auto MusicQualityPath = "音乐 → 设置 → 播放 → 音频质量";
#else
inline constexpr auto MusicQualityPath = "设置 → App → 音乐 → 音频质量";
#endif
#ifdef RHINE_APP_STORE
inline constexpr bool ExternalPlugins = false;
#else
inline constexpr bool ExternalPlugins = true;
#endif
#ifdef Q_OS_IOS
bool isIPad();
bool isIPhone();
inline bool desktopHudAvailable() {
    return isIPad();
}
bool discRotationAvailable();
bool textScaleAvailable();
QMarginsF safeAreaInsets();
#else
inline constexpr bool isIPad() {
    return false;
}
inline constexpr bool isIPhone() {
    return false;
}
inline constexpr bool desktopHudAvailable() {
    return true;
}
inline constexpr bool discRotationAvailable() {
    return true;
}
inline constexpr bool textScaleAvailable() {
    return true;
}
inline QMarginsF safeAreaInsets() {
    return {};
}
#endif

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
inline constexpr bool GlobalShortcuts = true;
#else
inline constexpr bool GlobalShortcuts = false;
#endif
inline constexpr bool PagedSongDetail = true;
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS)
inline constexpr bool NativeAppleAudio = true;
#else
inline constexpr bool NativeAppleAudio = false;
#endif
inline constexpr bool SpatialAudio = NativeAppleAudio;
#if defined(Q_OS_MACOS) || defined(Q_OS_IOS) || defined(Q_OS_WIN)
inline constexpr bool InterfaceSounds = true;
#else
inline constexpr bool InterfaceSounds = false;
#endif
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_HARMONY) && (defined(Q_OS_WIN) || defined(Q_OS_LINUX) || defined(Q_OS_MACOS) || defined(Q_OS_IOS))
inline constexpr bool DesktopMusicSearch = true;
#else
inline constexpr bool DesktopMusicSearch = false;
#endif
#if !RHINE_MOBILE && !defined(RHINE_APP_STORE) && \
    (defined(Q_OS_WIN) || (defined(Q_OS_LINUX) && !defined(Q_OS_HARMONY)) || defined(Q_OS_MACOS))
inline constexpr bool MusicVideo = true;
#else
inline constexpr bool MusicVideo = false;
#endif
#if RHINE_REHEARSAL && !RHINE_MOBILE
inline constexpr bool Rehearsal = true;
#else
inline constexpr bool Rehearsal = false;
#endif
#ifdef Q_OS_WIN
inline constexpr bool DesktopWallpaper = true;
#else
inline constexpr bool DesktopWallpaper = false;
#endif
inline constexpr bool DesktopWindowControls = !RHINE_MOBILE;
#if RHINE_MOBILE || defined(RHINE_APP_STORE)
inline constexpr bool OfficialPlayback = false;
inline constexpr bool LocalMusic = false;
inline constexpr bool ApplicationVolume = false;
#else
inline constexpr bool OfficialPlayback = true;
inline constexpr bool LocalMusic = true;
inline constexpr bool ApplicationVolume = true;
#endif
// 桌面悬浮歌词
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
inline constexpr bool DesktopLyrics = true;
#else
inline constexpr bool DesktopLyrics = false;
#endif
}
