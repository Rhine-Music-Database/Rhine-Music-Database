#pragma once

// 两个分发渠道共用 Rhine 品牌与诊断标识；商店版仍使用独立的 HarmonyOS Sans 字体。
#define RHINE_HUD_BRAND "RHINE LAB"
#define RHINE_SHORT_NAME "Rhine"
#define RHINE_LOG_SUBSYSTEM "com.rhine.music"
#define RHINE_TERMINAL_LABEL "莱茵生命 / 音频终端"
#define RHINE_TERMINAL_CODE "RL–004"
#define RHINE_PRODUCT_NAME "RHINE MUSIC DATABASE"
#define RHINE_REPORT_PREFIX "rhine-performance-"
#define RHINE_DIAGNOSTICS_FOLDER "/RHINE Diagnostics"
#ifdef RHINE_APP_STORE
#define RHINE_PRIMARY_FONT "HarmonyOS Sans SC"
#else
#define RHINE_PRIMARY_FONT "Rhine MiSans"
#endif
