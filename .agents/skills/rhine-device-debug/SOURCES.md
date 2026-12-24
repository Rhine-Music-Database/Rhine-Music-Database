# Sources and Decisions

## Authoritative Repository Sources

- `AGENTS.md`: 构建入口、硬门、提交与报告约定。
- `docs/ANDROID.md`: Android 构建链、模式生命周期、HUD/渲染策略、验证与排障。
- `docs/RENDER-ARCHITECTURE.md`: 渲染管线、性能面板字段、诊断与探针说明。
- `android/app/src/main/kotlin/rhine/music/database/EntryActivity.kt`、`MainActivity.kt`、`ModeLaunchSession.kt`、`LiteModeStore.kt`: 模式选择与冷启动门。
- `Qt/qml/Overlay.qml`、`Qt/qml/PerformancePanel.qml`: F10 快捷入口、性能面板按钮与诊断导出。
- `Qt/src/FrameProfiler.cpp`: 性能 JSON 字段与采样口径。
- `Qt/src/NativeApplication.cpp`、`Qt/src/Engine.cpp`、`Qt/src/Glyphs.cpp`、`Qt/src/Hud.cpp`: HUD/场景探针与可复现实验开关。
- `docs/flutter-migration/evidence/device-2026-12-07-fullmode-performance.md`: 既有真机性能基线、simpleperf/gfxinfo 方法与限制。

## Supporting Generic Skills

- `.agents/skills/android-cli/SKILL.md`: `android layout` / `android screen capture` / input 工具。
- `.agents/skills/android-performance/SKILL.md`: Simpleperf、Perfetto 与 gfxinfo 的通用取证方法。
- `.agents/skills/android-profiler/SKILL.md`: Android system trace 录制与分析约束。
- `.agents/skills/android-emulator-qa/SKILL.md`: 设备选择的通用边界；本 skill 面向物理机，不把 emulator 结论当真机证据。

## Design Decisions

- Class: `workflow-process`。这是可重复的真机操作与排障流程，重点在顺序、安全边界与证据。
- Shape: `reference-backed-expert`。基础约束放在 `SKILL.md`；精确命令、性能口径和排障矩阵只在对应分支加载，避免把长命令表塞进每次运行时上下文。更简单的纯 inline 方案不足以承载诊断字段和恢复矩阵。
- Location: `.agents/skills/rhine-device-debug/`。仓库已有 `.agents/skills/` 项目级布局；不改外部 `skills-lock.json`，因为其中记录的是 GitHub 来源 skill，而这个 skill 由本仓库原地维护。
- Updatable marker: `SKILL.md` frontmatter 的 `metadata.updatable: "true"`、`metadata.version`、`metadata.last-updated` 与 `SPEC.md` 的 Maintenance Notes 共同标记可更新。

## Coverage and Known Gaps

- 已覆盖 2026-12-21 真机验证得到的模式切换、F10 keycode、内置诊断、gfxinfo/SurfaceFlinger 与 artifact 路径经验。
- 设备和面板坐标会随分辨率/版本变化，刻意不写入固定点击坐标。
- PerfettoSQL 在固定 `trace_processor` 下载失败的机器上不可用；该分支保留为可选并明确标记证据缺口。
- 尚未提供独立脚本：当前操作均为少量可审计 adb 命令，避免增加需要跨设备维护的自动化层。

## Trigger Quality Check

- Should trigger: “把 debug APK 装到真机测一下 fullmode 滑动帧率”、“切到驻派模式并抓 logcat”、“用 adb 截屏定位设置页布局问题”、“验证这个改动在调试机上是否生效”。
- Should not trigger: “只跑这个 Dart 单元测试”、“修复 Linux 桌面构建”、“解释 Android Activity 生命周期概念”、“配置 release 签名密钥”。
- Description boundary: 明确排除纯离线单测、发布签名、通用 Android 教程与 Linux 桌面调试，减少误触发。

## Changelog

- 2026-12-21: 初始版本（v1.0.0），创建可更新的项目级真机操作与调试 skill，并接入 Android 文档入口。
