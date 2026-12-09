#pragma once
#include <QtGlobal>

// 移动端（Android / iOS / iPadOS）架构能力边界：单进程运行、无独立后台播放服务进程、
// 无桌面窗口装饰。具体平台 API 仍按 Q_OS_ANDROID / Q_OS_IOS 分叉。
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
#define RHINE_MOBILE 1
#else
#define RHINE_MOBILE 0
#endif
