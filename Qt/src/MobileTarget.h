#pragma once
#include <QtGlobal>

// 移动端布局与播放进程独立选择。
// 涉及具体平台 API（钥匙串、UIKit、NodeMobile 框架）的位置仍直接使用 Q_OS_IOS。
#if defined(Q_OS_IOS)
#define RHINE_MOBILE 1
#else
#define RHINE_MOBILE 0
#endif

#if RHINE_MOBILE || defined(RHINE_APP_STORE)
#define RHINE_IN_PROCESS_PLAYBACK 1
#else
#define RHINE_IN_PROCESS_PLAYBACK 0
#endif
