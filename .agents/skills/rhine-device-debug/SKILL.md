---
name: rhine-device-debug
description: 操作 Rhine Android 真机并完成调试取证：核验设备与 APK、保数据安装、切换 Lite/FullMode、驱动 UI、采集 logcat/截图/gfxinfo/内置 RHINE Diagnostics，以及复现和验证性能、崩溃或布局问题。用于 adb 真机测试、fullmode 滑动帧率、模式切换、安装排障或设备证据采集；不用于纯离线单测、发布签名、通用 Android 教程或 Linux 桌面调试。
metadata:
  short-description: "Rhine Android 真机操作与调试取证"
  version: "1.0.0"
  last-updated: "2026-12-21"
  updatable: "true"
---

# Rhine Android 真机操作与调试

用于本仓库 Android 真机的安装、模式切换、UI 驱动、故障复现与性能取证。目标是用最小改动取得可复现的设备证据，不用截图猜测或把未运行项写成通过。

## 硬约束

- 开始前读仓库根 `AGENTS.md` 与 `docs/ANDROID.md`；涉及 3D、HUD、性能或渲染证据时再读 `docs/RENDER-ARCHITECTURE.md`。
- 默认保留应用数据：使用 `adb -s "$SERIAL" install -r <apk>`。除非用户明确要求，否则不要 `uninstall`、`pm clear`、清应用数据、降级安装或改动系统设置。
- 每次命令显式指定 `-s "$SERIAL"`。先运行 `adb devices -l` 并确认目标；多设备且目标不明确时先问用户。
- 正式调试构建只走 `npm run build:flutter:android -- --debug`；不要用裸 `flutter build apk` / `flutter run` 代替正式出包链路。
- 模式选择是冷启动设置。不要直接 `am start` 业务 Activity 作为首次启动；统一从 Launcher/`EntryActivity` 冷启，让 `ModeLaunchSession` 生效。
- 截图后必须先查看 PNG 再决定输入坐标；坐标以原始截图尺寸或 `android layout` bounds 为准，不按聊天缩略图估算。
- 性能结论必须来自实际滑动窗口；空闲时性能面板显示 0–2 FPS 不是性能结果。
- 汇报设备、Android 版本、APK 版本/`versionCode`、操作流程、采样窗口、指标与 artifact 路径。未运行、局部通过或存在环境失败时要写明。
- 不触碰与本任务无关的工作区修改，提交时只暂存本任务文件。

## 标准流程

1. **盘点环境**：`adb devices -l`；读取设备 Android SDK/SoC、`wm size`/`wm density`、GPU 与已装包版本；确认当前前台 Activity 和模式。
2. **构建与保数据安装**：用正式脚本构建 debug APK，`install -r` 覆盖安装后再次核对 `versionCode`/`versionName`。若 Flick 子模块在构建期间变脏，先完成还原再验证。
3. **进入正确模式**：在 Lite 或 FullMode 的设置页切换模式，`am force-stop` 后从 Launcher 冷启；核对 `topResumedActivity`。
4. **驱动并观察**：先用 `android screen capture` 和 `android layout --no-idle` 找目标；再用 `adb shell input tap/swipe/keyevent` 操作。FullMode 的性能面板用 Android `KEYCODE_F10`（数字 keycode `140`）。
5. **采集证据**：内置性能面板先开始收集、关闭面板再复现、最后停止并导出；同时按需采 `logcat`、`gfxinfo`/`framestats`、SurfaceFlinger `--latency`。产物放到 `/tmp` 下独立 artifact 目录，不写进 skill 目录。
6. **复测与收尾**：同一设备、构建、手势与起始区间至少复测一轮；检查截图、日志与 JSON；确认未留下异常后台进程或 dirty submodule；按项目约定提交。

## 按需查阅

| 需要做什么 | 打开 |
| --- | --- |
| 精确的 adb/UI 命令、模式切换路径、截图/layout 与输入 | `references/device-operations.md` |
| 测滑动 FPS、读取内置诊断 JSON、gfxinfo/SurfaceFlinger、Perfetto/simpleperf | `references/performance-diagnostics.md` |
| adb/构建/模式/启动/面板/报告/回归失败时排障 | `references/troubleshooting.md` |
| 维护范围、验证门与可更新策略 | `SPEC.md` |
| 来源、设计决策与已知缺口 | `SOURCES.md` |

## 交付检查

- [ ] 设备 serial、Android/API、SoC/GPU、画面尺寸已记录。
- [ ] 安装 APK 的路径、`versionCode`、`versionName` 与实际前台 Activity 已核对。
- [ ] 模式切换经过冷启动验证，不是只看设置页文案。
- [ ] 截图已实际查看；交互目标与方向/坐标一致。
- [ ] 性能样本取自真实滑动窗口，包含 FPS 与尾部分布，不只报单个峰值。
- [ ] 日志、截图、报告或 trace 的 artifact 路径可复查；失败与未运行项明确列出。

`metadata.updatable: "true"` 表示这是随本仓库维护、可原地更新的项目级 skill；设备流程变化时同步更新本目录和 `docs/ANDROID.md`。
