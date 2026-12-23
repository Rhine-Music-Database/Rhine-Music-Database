# Performance Diagnostics

## 1. 固定可重复的滑动流程

1. 选定页面（如 FullMode 的 `播放队列` 3D 书架/列表）与起始曲目区间，避开列表两端 clamp。
2. 先截图确认画面和方向；记录当前渲染分辨率/输出分辨率。
3. 测量前关闭不必要的浮层；若用内置性能面板，先开始收集再关闭面板，避免面板本身影响帧率。
4. 用同一设备、同一 APK、同一手势序列重复至少两轮；记录每轮时长、起始/结束画面或索引。
5. 同时记录“是否在滑动”“是否在惯性/停稳”“是否刚发生模式切换”，不要把空闲 FPS 或首帧过渡混入平均值。

## 2. 内置 RHINE Diagnostics（首选）

1. FullMode 前台按 `adb shell input keyevent 140`，截图确认面板出现；必要时点标题展开。
2. 点击 `开始收集`，确认按钮变为 `停止并导出`。
3. 点击 `关闭` 收起面板（采集继续；不要停在这一步后忘记回来导出）。
4. 执行固定滑动流程（例如 3 次 × 3 秒连续拖动，或 5 组 × 0.5 秒交替拖动；按目标场景选并保持一致）。
5. 再按 F10 打开面板，点击 `停止并导出`；记录面板显示的状态与时间。
6. 找到最新 `rhine-performance-*.json` 并拉取到 `$ARTIFACT_DIR`（见 `device-operations.md`）。

### JSON 口径

- `samples[]` 约每 500 ms 采样；`elapsedMs` 是整个录制时间轴，包含准备、空闲和停稳，必须按实际滑动窗口筛选，不能直接对全部样本平均。
- 用 `sampleDurationMs` 对 `qtFps` 做时间加权；也可用相邻 `presentCount` 差值验证。
- 同时看 `gapP50Ms`、`gapP95Ms`、`gapMaxMs`、`stepMeanCpuMs`、`stepMaxCpuMs`、`latestSyncCpuMs`、`latestSubmitCpuMs`、`gpuTimeMs`、`mainProcessCpuOneCorePercent`。
- 同时记录 `renderWidth`/`renderHeight` 与 `displayWidth`/`displayHeight`，不要把动态降分辨率后的帧率与全分辨率直接比较。
- `hudPaints`、`hudDirtyPercent`、`hudCullPercent` 用来确认 HUD 局部重绘是否生效；`hudDirtyPercent` 接近 100 说明局部重绘没有减成本。
- `frames[]` 每行是 `[elapsedMs, presentGapMs, syncCpuMs, submitCpuMs]`；用于看帧间隔尾部和 CPU 提交分布。
- 从空闲切入滑动的首个样本可能包含很长的 idle gap，应单独标记为过渡，不把它当作持续滑动帧率。

示例筛选/加权（按实际录制窗口替换）：

```sh
jq -r '.samples[] | select(.elapsedMs>=<start> and .elapsedMs<=<end>) |
  [.sampleDurationMs, .qtFps, .gapP95Ms, .gapMaxMs,
   .stepMeanCpuMs, .latestSyncCpuMs, .latestSubmitCpuMs,
   .gpuTimeMs, .renderWidth, .renderHeight] | @tsv' "$REPORT" |
awk -F'\t' '{w+=$1; f+=$1*$2} END {printf "weighted_fps=%.2f\n", f/w}'
```

## 3. gfxinfo 与 SurfaceFlinger

在流程开始前 reset，结束后立即 dump，避免空闲帧混入：

```sh
adb -s "$SERIAL" shell dumpsys gfxinfo "$PACKAGE" reset
# 执行滑动流程
adb -s "$SERIAL" shell dumpsys gfxinfo "$PACKAGE" > "$ARTIFACT_DIR/gfxinfo.txt"
adb -s "$SERIAL" shell dumpsys gfxinfo "$PACKAGE" framestats > "$ARTIFACT_DIR/framestats.txt"
```

阅读 `Total frames rendered`、`Janky frames`、50/90/95/99th percentile、`Number Frame deadline missed`、`Slow issue draw commands`，并注明统计是相对哪个刷新率/帧预算。

SurfaceFlinger `--latency` 返回最近 128 帧：

```sh
adb -s "$SERIAL" shell dumpsys SurfaceFlinger --list | rg 'rhine.music.database/rhine.music.database.MainActivity#'
# 取当前进程的精确层名 LAYER，在滑动结束瞬间执行
adb -s "$SERIAL" shell "dumpsys SurfaceFlinger --latency '$LAYER'" > "$ARTIFACT_DIR/latency.txt"
```

首行是刷新周期（ns），后续每行三列（desired present、actual present、frame ready）。只在流程尾段采样并配合内置报告；不要用空闲时段最后 128 帧冒充滑动 FPS。`gfxinfo` 的 `GPU HISTOGRAM` 可能出现 4950 ms 之类的聚合噪声，不能直接当作单帧 GPU 时间。

## 4. logcat 与探针

```sh
adb -s "$SERIAL" logcat -c
# 执行操作
adb -s "$SERIAL" logcat -d > "$ARTIFACT_DIR/logcat.txt"
rg -i 'FATAL EXCEPTION|SIGSEGV|SIGABRT|AndroidRuntime|scene render mode|scene_geometry|startup_render|Qt.*(warning|error)' "$ARTIFACT_DIR/logcat.txt"
```

构建内置的可观测项优先于环境变量：FullMode 性能面板可导出 step/sync/submit/GPU/render size/HUD 账本。`RHINE_STEP_PROBE=1`、`RHINE_HUD_PROBE=1`、`RHINE_GRAPHICS`、`RHINE_RENDER_SCALE` 等环境变量/启动参数只在能合法控制目标进程时使用，并在结果中注明配置；user 构建上 `setprop wrap.<package>` 可能被拒绝，不要依赖它。

## 5. Perfetto 与 Simpleperf

- 需要 system trace 时，可用 Android CLI `android profiler systemtrace start/stop` 或设备侧 `perfetto`；日志与 trace 放到 `$ARTIFACT_DIR`。
- 需要 CPU 热点时，debug APK 可试：

```sh
adb -s "$SERIAL" shell simpleperf record --app "$PACKAGE" \
  -o /data/local/tmp/rhine-fullmode.perf.data -e cpu-clock -f 4000 -g --duration 15
adb -s "$SERIAL" pull /data/local/tmp/rhine-fullmode.perf.data "$ARTIFACT_DIR/"
```

- 若固定 `trace_processor` 预编译下载失败，保留原始 trace 并明确标注“未查询”，改用内置诊断 + `gfxinfo` + SurfaceFlinger 作为交叉证据；不要把未分析的 trace 写成已证实结论。

## 6. 性能报告模板

| 字段 | 内容 |
| --- | --- |
| 设备 | 型号、serial、Android/API、SoC、GPU |
| 构建 | APK 路径、`versionCode`、`versionName`、debug/release |
| 画面 | 输出分辨率、渲染分辨率/倍率、横竖屏 |
| 流程 | 页面、起始/结束曲目或索引、手势次数与持续时间、是否复测 |
| 帧率 | 时间加权 FPS、P50/P95、样本数与采样窗口 |
| 尾部/成本 | gfxinfo 90/95/99th、jank/deadline、step/sync/submit/GPU、HUD dirty/cull |
| 结论 | 是否达到目标、瓶颈分类、剩余风险 |
| 证据 | `$ARTIFACT_DIR` 下截图、JSON、gfxinfo、latency、logcat/trace 路径 |
