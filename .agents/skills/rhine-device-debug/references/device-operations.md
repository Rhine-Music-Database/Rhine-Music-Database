# Device Operations

## 1. 建立会话与 artifact 目录

```sh
adb devices -l
SERIAL=<从上一行确认的 serial>
PACKAGE=rhine.music.database
APK=build/app/outputs/flutter-apk/app-arm64-v8a-debug.apk
ARTIFACT_DIR="$(mktemp -d /tmp/rhine-device.XXXXXX)"
printf '%s\n' "$ARTIFACT_DIR"
```

不要把 serial 写死；多设备时每条 adb 命令都带 `-s "$SERIAL"`。artifact 写到 `$ARTIFACT_DIR`，不写入 `.agents/skills/`。

## 2. 设备与当前包核验

```sh
adb -s "$SERIAL" shell getprop ro.build.version.release
adb -s "$SERIAL" shell getprop ro.build.version.sdk
adb -s "$SERIAL" shell getprop ro.soc.model
adb -s "$SERIAL" shell wm size
adb -s "$SERIAL" shell wm density
adb -s "$SERIAL" shell dumpsys display | rg -n -m 8 'mOverrideDisplayInfo|real [0-9]+ x [0-9]+|rotation'
adb -s "$SERIAL" shell dumpsys SurfaceFlinger | rg -i -m 8 'GLES|Vulkan|renderer|gpu'
```

确认当前前台与包版本：

```sh
adb -s "$SERIAL" shell dumpsys activity activities | rg -n 'topResumedActivity|mResumedActivity|rhine\.music\.database' | head -n 20
adb -s "$SERIAL" shell dumpsys package "$PACKAGE" | rg -n 'versionName|versionCode|DEBUGGABLE|lastUpdateTime' | head -n 20
```

FullMode 在竖握设备上可能把显示覆盖为横屏（例如物理 `1800x2880`，显示覆盖 `2880x1800`）。截图尺寸和输入坐标以当前显示方向为准；用 `identify` 或 PNG 元数据确认原始像素尺寸。

## 3. 构建与保数据安装

```sh
npm run build:flutter:android -- --debug
adb -s "$SERIAL" install -r "$APK"
```

覆盖安装保留应用数据；不要改为 `uninstall` 或 `pm clear`。安装后检查：

```sh
adb -s "$SERIAL" shell dumpsys package "$PACKAGE" | rg -n 'versionName|versionCode|DEBUGGABLE|lastUpdateTime' | head -n 20
```

若当前 APK 需要临时测试标记，可在用户明确要求时用 `install -r -t`；不要用 `-d` 降级，除非用户明确要求。

## 4. 启动与模式切换

模式选择写入 `LiteModeStore`（SharedPreferences），下一次冷启动才生效。统一从桌面 Launcher 冷启：

```sh
adb -s "$SERIAL" shell am force-stop "$PACKAGE"
adb -s "$SERIAL" shell monkey -p "$PACKAGE" -c android.intent.category.LAUNCHER 1
sleep 3
adb -s "$SERIAL" shell dumpsys activity activities | rg -n 'topResumedActivity|mResumedActivity|rhine\.music\.database' | head -n 12
```

### LiteMode → FullMode

1. 点击底部 `设置 / SETTINGS`。
2. 在设置页滚到底部，打开 `模式切换`。
3. 选择 `驻派模式`，确认显示“完全退出后从桌面图标冷启生效”。
4. 执行上面的 `am force-stop` + Launcher 冷启。
5. 前台应为 `rhine.music.database/.MainActivity`（`QtActivityBase`）。

### FullMode → LiteMode

1. 点击 FullMode 右上角齿轮打开设置。
2. 左侧选择 `外观与操作`。
3. 找到 `使用模式 / APP MODE`，点击 `切换到行动模式`，确认状态提示“已保存行动模式，完全退出并重新启动应用后生效”。
4. 执行 `am force-stop` + Launcher 冷启；前台应为 `rhine.music.database/.lite.MainActivity`。

不要直接 `am start -n rhine.music.database/.MainActivity`：没有 `ModeLaunchSession` 授权时会回退到 Flutter 入口。

## 5. 截图、UI 树与输入

优先使用 Android CLI 的布局与截图工具（若可用），不可用时退回 `uiautomator dump` / `adb exec-out screencap -p`：

```sh
android layout --device "$SERIAL" --no-idle -p > "$ARTIFACT_DIR/layout.json"
android screen capture --device "$SERIAL" -o "$ARTIFACT_DIR/screen.png"
```

必须实际打开并查看截图后，再根据 bounds/像素坐标操作：

```sh
adb -s "$SERIAL" shell input tap <x> <y>
adb -s "$SERIAL" shell input swipe <x1> <y1> <x2> <y2> <duration_ms>
adb -s "$SERIAL" shell input keyevent 4   # BACK / Escape
```

FullMode 横屏队列页中，竖直滑动返回/前进曲目；列表两端会 clamp 边界，连续复测前先把选择移到中间区间，避免撞边界造成假负载。

## 6. FullMode 性能面板

FullMode 前台时用 Android `KEYCODE_F10` 打开/关闭性能面板。Android keycode `140` 是 F10（`131` 是 F1）：

```sh
adb -s "$SERIAL" shell input keyevent 140
sleep 1
android screen capture --device "$SERIAL" -o "$ARTIFACT_DIR/panel.png"
```

面板首次出现可能处于精简态；点击标题区域展开后应看到“开始收集 / 诊断目录 / 关闭”。具体按钮坐标从当前截图或 layout 取，不跨分辨率写死。

## 7. 诊断文件位置

debug 应用导出的性能 JSON 通常位于应用的 external Documents：

```text
/sdcard/Android/data/rhine.music.database/files/Documents/RHINE Diagnostics/
```

若不同 Android 版本/存储映射导致位置变化，点击面板中的 `诊断目录` 确认实际目录，用户文稿目录下的 `RHINE Diagnostics` 也是候选路径。路径含空格时远端命令必须保留内层引号：

```sh
adb -s "$SERIAL" shell "ls -lt '/sdcard/Android/data/rhine.music.database/files/Documents/RHINE Diagnostics'" | head -n 10
adb -s "$SERIAL" pull "/sdcard/Android/data/rhine.music.database/files/Documents/RHINE Diagnostics/<report>.json" "$ARTIFACT_DIR/"
```

不要把性能报告写进 skill 目录，也不要把账号/URL/凭据加入 artifact。
