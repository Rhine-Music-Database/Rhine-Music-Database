# Rhine Device Debug Specification

## Intent

为 Rhine Music Database 的 Android 真机操作与调试提供项目内统一 runbook：让 agent 在保留用户数据的前提下安装 debug APK、进入正确模式、驱动真实界面、采集可复查证据，并对性能/崩溃/布局问题给出分层结论。

## Scope

In scope:
- 通过 adb 连接当前调试物理机，核对设备与构建身份。
- 使用正式构建脚本产出并保数据安装 Android debug APK。
- LiteMode / FullMode 的模式切换、冷启动与前台状态核验。
- 截图、UI layout、tap/swipe/keyevent、内置性能面板与诊断导出。
- `logcat`、`gfxinfo`/`framestats`、SurfaceFlinger、Perfetto/simpleperf 证据采集与对比。
- 在交付前做最小回归、清理构建副作用并保留可复查 artifact。

Out of scope:
- 发布签名、密钥管理、生产环境安装与用户数据清除。
- Linux 桌面、iOS 或纯 Dart/Flutter 离线单元测试。
- 未经用户明确要求卸载应用、清数据、降级、修改系统设置或刷机。

## Users And Trigger Context

- Primary users: 仓库维护者与在本仓库工作的 coding agent。
- Common user requests: “装到调试机测一下”“切到 fullmode”“抓滑动帧率”“看日志/截图”“复现这个 ANR/布局问题”“验证这个改动在真机有效”。
- Should not trigger for: 纯源码阅读、只跑离线单测、Linux 桌面构建、通用 Android 入门问答。

## Runtime Contract

- Required first actions: 读取根 `AGENTS.md`、`docs/ANDROID.md`（涉及渲染再加 `docs/RENDER-ARCHITECTURE.md`），确认 adb 设备 serial 与当前前台包。
- Required outputs: 设备/Android/SoC、APK 路径与版本、操作流程、结果/失败、采样或日志证据路径、未覆盖项。
- Non-negotiable constraints: 默认 `install -r` 保留数据；模式切换后必须冷启动；不把直接启动 `MainActivity` 当作合法入口；不把空闲 FPS、单帧峰值或未解析的 trace 当作通过证据。
- Expected bundled files loaded at runtime: `SKILL.md`；需要精确命令时读 `references/device-operations.md`，性能测量读 `references/performance-diagnostics.md`，排障读 `references/troubleshooting.md`。

## Source And Evidence Model

Authoritative sources:
- `AGENTS.md`、`docs/ANDROID.md`、`docs/RENDER-ARCHITECTURE.md`
- Android 入口与生命周期：`android/app/src/main/kotlin/rhine/music/database/`、`Qt/src/AndroidWindow.cpp`
- 性能面板与诊断：`Qt/qml/PerformancePanel.qml`、`Qt/src/FrameProfiler.cpp`、`Qt/src/NativeApplication.cpp`
- 设备实测记录：`docs/flutter-migration/evidence/device-2026-12-07-fullmode-performance.md`

Useful improvement sources:
- 真机复测的 artifact、失败日志、构建脚本报错与回归结果。
- 现有通用 skills：`android-cli`、`android-performance`、`android-profiler`、`android-emulator-qa`（仅作为通用方法参考，项目命令以本 skill 为准）。

Data that must not be stored:
- 账号 Cookie、token、密钥、签名口令、`.sentry-dsn`、私有下载链接或与本任务无关的个人数据。

## Reference Architecture

- `SKILL.md`: 所有任务都会用到的硬约束、标准流程与路由。
- `references/device-operations.md`: 可复制执行的设备核验、安装、模式切换、UI 驱动命令。
- `references/performance-diagnostics.md`: 性能场景、内置报告、gfxinfo、SurfaceFlinger 与 trace 证据方法。
- `references/troubleshooting.md`: 失败现象、原因与恢复动作矩阵。
- `SOURCES.md`: 来源、决策与已知缺口；不作为运行时指令。

## Validation

- Lightweight validation: `quick_validate.py` 检查 frontmatter、命名、描述与必填结构。
- Deeper validation: 在已连接 debug 真机上走一次“设备核验 → install -r → 模式切换冷启 → 截图/layout → 性能采集 → 日志/报告拉取”的闭环。
- Acceptance gates: 真机流程结果可复查；无 `FATAL EXCEPTION`/崩溃遗漏；artifact 路径明确；没有把部分通过写成全量通过。

## Known Limitations

- 坐标和面板位置随设备分辨率、方向与 UI 版本变化；必须用截图/layout 定位，不能把某一台设备坐标写死。
- 通用 `trace_processor` 预编译下载网络不可达时无法做 PerfettoSQL；可用内置诊断与 gfxinfo 作为交叉证据，但不能声称完成 trace 查询。
- `wrap.<package>` 环境探针在零售/user 构建上通常被禁止；优先使用内置性能面板或经许可的 debug 构建。
- 当前项目级 skill 是本仓库维护的本地 skill；`skills-lock.json` 只记录外部 GitHub 安装源，不应把本地 skill 伪造为远端包。

## Maintenance Notes

- `updatable: "true"` 是仓库维护标记：流程、命令或设备约束变化时，原地更新本目录，并同步 `docs/ANDROID.md`、`AGENTS.md` 与 `README.md` 的入口。
- 更新 `SKILL.md` 触发/流程时，同时更新 `SOURCES.md` 的变更记录与 `metadata.last-updated`。
- 真机复测只有形成新的可复查证据时才写入文档，不把口头推断写成设备结论。
