#pragma once

// 显示名称与持久化、诊断标识独立。
#ifdef RHINE_APP_STORE
#define RHINE_PRODUCT_NAME "Track 0"
#define RHINE_HUD_BRAND RHINE_PRODUCT_NAME
#define RHINE_SHORT_NAME RHINE_PRODUCT_NAME
#define RHINE_PRIMARY_FONT "HarmonyOS Sans SC"
#else
#define RHINE_PRODUCT_NAME "RHINE MUSIC DATABASE"
#define RHINE_HUD_BRAND "RHINE LAB"
#define RHINE_SHORT_NAME "Rhine"
#define RHINE_PRIMARY_FONT "Rhine MiSans"
#endif
#define RHINE_LOG_SUBSYSTEM "com.rhine.music"
#define RHINE_TERMINAL_LABEL "莱茵生命 / 音频终端"
#define RHINE_TERMINAL_CODE "RL–004"
#define RHINE_REPORT_PREFIX "rhine-performance-"
#define RHINE_DIAGNOSTICS_FOLDER "/RHINE Diagnostics"
