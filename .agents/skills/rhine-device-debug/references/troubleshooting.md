# Troubleshooting Matrix

| 现象 | 优先检查 | 处理 |
| --- | --- | --- |
| `adb` daemon 启动失败、`Operation not permitted` | 沙箱/权限限制 | 在宿主机允许 adb 的权限下重跑；不要改用卸载/清数据绕过 |
| 多台设备或命令连错设备 | 未指定 serial | 先 `adb devices -l`，后续所有命令带 `-s "$SERIAL"` |
| 构建在 Flick 补丁还原时失败 | `.git/modules` 只读或 `index.lock` | 让完整构建在可写权限下重跑；结束后 `git -C third_party/Flick status --short` 必须为空，不能留下补丁 dirty |
| APK 装完行为仍是旧版 | 安装的是旧产物或版本码未改 | 核对 `pubspec.yaml` build number、APK 时间戳与 `dumpsys package` 的 `versionCode`；`install -r` 后重新冷启 |
| 设置模式成功但界面没切换 | 模式是冷启动设置 | `am force-stop` 后从 Launcher 冷启；确认前台 Activity 是 `.MainActivity` 或 `.lite.MainActivity`，不要直接 `am start .MainActivity` |
| FullMode 冷启停在歌曲详情而非队列 | 上次会话页面/模式恢复 | 按 Android BACK（`keyevent 4`）或点击左上返回箭头，再确认进入 `播放队列` 3D 列表 |
| FullMode 界面方向与预期不同 | 竖握设备被 FullMode 旋转成横屏 | 以 `android screen capture` 的原始 PNG 尺寸为准，用 `dumpsys display` 看 override；不要把竖屏坐标套给横屏 |
| F10 没打开性能面板 | keycode 错（131 是 F1）或未等前台稳定 | FullMode 前台执行 `input keyevent 140`，等 0.5–1 秒再截图；若仍关闭，从设置进入 `渲染与诊断` 的性能面板动作 |
| 面板打开但 FPS 为 0–2 | 当前停留空闲画面 | 打开收集后关闭面板，执行真实滑动再回来停止导出；空闲值不是性能结果 |
| 找不到 `rhine-performance-*.json` | 路径随存储映射变化或路径带空格 | 查 `/sdcard/Android/data/rhine.music.database/files/Documents/RHINE Diagnostics/`，再看 public Documents；远端 `ls` 必须用内层引号包住整条路径 |
| `adb pull` 路径报错 | 空格被 shell 分词 | `adb pull "/sdcard/.../RHINE Diagnostics/<file>.json" "$ARTIFACT_DIR/"`；列表用 `adb shell "ls -lt '/sdcard/.../RHINE Diagnostics'"` |
| gfxinfo 空/数字异常或 GPU 4950 ms | TextureView/Qt 原生渲染链与聚合噪声 | 看 `TextureView`/`Gl View` 行，确认 reset/采样边界；用内置 JSON 与 SurfaceFlinger 交叉验证，不单凭 histogram 下结论 |
| SurfaceFlinger latency 像很高帧率 | 取到了空闲或滑动结束后的 128 帧 | 在滑动结束瞬间 dump；切分实际滑动窗口；用 `frames[]`/`qtFps` 对照 |
| 日志没有 Qt 输出 | 只抓了 logcat 或日志被清 | 同时拉内置诊断 JSON；用 `RHINE_HUD_PROBE`/`RHINE_STEP_PROBE` 仅作可选探针，不要把 `wrap.<package>` 失败当应用崩溃 |
| Perfetto trace 无法分析 | `trace_processor` 下载端点不可达 | 保留 `.pftrace` 并标记未查询；使用内置报告 + gfxinfo + logcat；不要把原始 trace 当已解析 |
| 日志出现 `setprop wrap.*` 失败 | 零售/user 构建禁止该 property | 不重复尝试，改用内置性能面板/正式基础探针；只在可授权 debug/eng 环境使用进程环境变量 |
| `NativeHudChecks` 全量回归卡住 | 宿主无 PipeWire/音频设备，停在音频初始化 | 记录为环境阻塞；运行 `RhineGlyphsRegression` 与不需要音频的 `NativeHudRegression --search-scroll-follow` 等定向用例 |
| `npm run format:check` 失败 | 环境缺少 `cmakelang`/`clang_format` | 记录依赖缺口；先跑 `git diff --check`、lint、项目守卫与相关测试，不伪称 format 通过 |
| 工作区混入无关修改 | 用户/其他任务改动 | 不覆盖、不暂存；先 `git status --short`，提交只 `git add` 本任务文件 |
| App 安装后黑屏或启动即退 | Qt staging/入口缺失 | 检查 `lib/android_entrypoints.dart` 的 `main`+`liteMain`、Gradle Qt staging 硬门与 `libs.xml`；重新走正式构建，不用裸 `flutter build apk` |
