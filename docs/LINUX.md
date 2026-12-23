# Linux 桌面（Flutter）

当前工作树在 Linux x86_64 上以 Flutter 作为入口，再按模式选择进入两条运行路径：

- **行动模式（LiteMode）：** 留在 Flutter 进程内，使用 Flick Rust/CPAL 音频、GStreamer 视频与 MPRIS。
- **驻派模式（FullMode）：** `LinuxModeHost` 调用 GTK runner 启动 bundle 内的 `bin/rhine-fullmode`，由 Qt 桌面宿主与独立 `RhinePlaybackService` 承担界面、3D、播放、插件和托盘；随后退出 Flutter。

这里不经过 Android Activity / PlatformView。Qt 原生 Windows/macOS/iOS 构建路径仍保留在共享源码中，但不属于本 Linux Flutter bundle 流程。

## 前置条件

- Flutter 3.47.x / Dart 3.13.x（CI 固定 Flutter `3.47.8`）
- Flutter Linux 桌面工具链：`clang`、CMake 3.24+、Ninja、`pkg-config`、`build-essential`、`file`、`binutils`
- GTK 3 与 X11/Wayland 客户端开发包：`libgtk-3-dev`、`libxkbcommon-dev`、`libxkbcommon-x11-dev`、`libxcb-cursor0`
- GStreamer 1.x 开发包：`gstreamer-1.0`、`gstreamer-app-1.0`、`gstreamer-video-1.0`；运行时还需基础、HTTP 与 H.264 解码插件（如 `gst-plugins-base`、`gst-plugins-good`、`gst-libav`）
- Rust stable 工具链（Flick 通过 cargokit 现场编译）
- ALSA、libva、OpenGL、Vulkan 与 curl 开发/运行依赖：`libasound2-dev`、`libva-dev`、`libgl1-mesa-dev`、`libvulkan-dev`、`libcurl4-openssl-dev`
- 字体回退：`fontconfig`、`fonts-noto-cjk`（构建后执行一次 `fc-cache -f`）
- Qt 6.12.1 桌面 kit：Core、Gui、Widgets、Qml、Quick、Network、Multimedia、DBus、ShaderTools 与私有头；bundle 会收集 X11/Wayland、imageformats、SQLite、multimedia 等运行插件
- Node.js 与 npm（插件桥运行时）；未设置 `RHINE_NODE_BINARY` 时，构建产物允许运行时使用 `PATH` 中的 `node`
- 打包工具：`tar`、`ar`（binutils）与 `zstd`；默认同时生成 `.deb` 和 pacman `.pkg.tar.zst`，不依赖 `dpkg-deb` 或 `makepkg`
- Flick、Vulkan 头文件、FidelityFX SDK 与 glslang 子模块；glslang 的 `known_good.json` 嵌套依赖需按 CI 固定提交检出

初始化主要子模块：

```sh
git submodule update --init --depth 1 \
  third_party/Flick \
  third_party/vulkan-headers \
  FidelityFX-SDK \
  third_party/glslang
```

## 构建

```sh
npm ci
flutter pub get
npm run build:flutter:linux -- --debug --no-pub
npm run build:flutter:linux -- --no-pub
# 只构建 bundle，不生成 deb / pacman：追加 --no-package
# 已有完整 bundle 时可单独重打包：npm run package:linux
```

`scripts/build-flutter-linux.cjs` 与 `build:flutter:android` 同结构：

- release 是默认档；`--debug` 出调试包，`--no-pub` 跳过 `pub get`。
- 默认在完整构建后同时生成 Debian `.deb` 与 Arch Linux pacman `.pkg.tar.zst`；`--no-package` 可跳过，`--skip-qt` 因不是完整产物会自动跳过打包。
- 本地默认附 `--verbose`（`--silent` 可关），CI 下默认关。
- `--flutter-only` 只重打 Dart 层并复用上次完整构建的 Qt staging（含 `bin/RhineMusicDatabase`、`bin/RhinePlaybackService`、`bin/rhine-fullmode`、`resources/`、`plugins/`、`qml/`）；改过 Qt 或资源时不要用它。
- `--skip-qt` 只出 Flutter 层，驻派模式没有 `bin/rhine-fullmode`，仅供诊断。
- 脚本先检查 Flutter SDK、`clang`/CMake/Ninja/pkg-config、GTK 3、GStreamer、Rust、Node 与 Qt kit；缺项时直接给出安装提示。
- Qt kit 路径取 `RHINE_QT_ROOT` 或 `QT_ROOT`，缺省 `/usr`；Qt 原生 CMake 构建目录默认为 `build/qt-linux/<debug|release>`，可用 `RHINE_QT_BUILD_DIR` 覆盖。
- Flick 定制补丁位于 `patches/flick/*.patch`，脚本在编译 `rust_builder` 前应用整套补丁，并在结束（成功或失败）后还原子模块。直接跑裸 `flutter build linux` / `flutter run -d linux` 会编译未打补丁的 Flick，导致 Dart 与 Rust 的 FFI 函数号不匹配并在播放时崩溃。

产物：

- Debug：`build/linux/x64/debug/bundle/rhine_music_database`
- Release：`build/linux/x64/release/bundle/rhine_music_database`
- Debian：`build/linux/x64/<debug|release>/packages/rhine-music-database_<upstream>-1_amd64.deb`
- pacman：`build/linux/x64/<debug|release>/packages/rhine-music-database-<upstream>-1-x86_64.pkg.tar.zst`

上游版本取 `RHINE_VERSION`（如 `v1.2.3` → `1.2.3`）；未设置时使用 `0.0.0+g<commit>` 开发版标识，两个格式的包版本都追加发行修订号 `-1`。

安装布局：

- `/usr/lib/rhine-music-database/`：完整 bundle（Flutter、Flick、Qt FullMode、Qt 播放服务、插件、QML 与资源）
- `/usr/bin/rhine_music_database`：指向上述可执行文件的符号链接
- `/usr/share/applications/rhine-music-database.desktop` 与 `/usr/share/icons/hicolor/256x256/apps/rhine-music-database.png`
- Debian 许可证/版权信息位于 `/usr/share/doc/rhine-music-database/`；pacman 位于 `/usr/share/licenses/rhine-music-database/`

包元数据声明 GTK 3、GStreamer（含基础/Good/libav 插件）、ALSA、PulseAudio、libusb、OpenGL/EGL/Vulkan、X11/XCB/Wayland、字体与 `xdg-utils` 等运行时依赖；未随包独立 Node 时还会声明 `nodejs` 依赖。

Release bundle 需要包含：

```text
bundle/rhine_music_database
bundle/lib/libflutter_linux_gtk.so
bundle/lib/librust_lib_flick_player.so
bundle/bin/RhineMusicDatabase
bundle/bin/RhinePlaybackService
bundle/bin/rhine-fullmode
bundle/bin/qt.conf
bundle/resources/slots.json
bundle/resources/MusicBridge/worker.cjs
bundle/plugins/platforms/libqxcb.so
bundle/data/music_bridge/MusicBridge/ios-runtime.cjs
bundle/data/music_bridge/MusicBridge/worker.cjs
```

GitHub Actions 的 `Flutter Build`（`.github/workflows/flutter.yaml`）包含 Linux job，与本地共用 `npm run build:flutter:linux`，校验并上传 `.deb`（`RMD-linux-x64-deb`）、pacman 包（`RMD-linux-x64-pacman`）以及压缩后的 `build/linux/x64/release/bundle/`（`RMD-linux-x64-bundle`）。

### Node 运行时

- 默认运行时查找 `PATH` 中的 `node`。
- 自包含分发时，在构建前把官方独立 Node 设为 `RHINE_NODE_BINARY`；`scripts/prepare-linux-bridge.cjs` 会校验其动态依赖并复制为 `MusicBridge/node`，打包方还需随附对应 LICENSE。
- 运行时可用 `RHINE_NODE_EXECUTABLE` 显式覆盖可执行文件；未设置时优先使用 bundle 内 `MusicBridge/node`，再回退 `node`。
- 插件与 CLI 数据位于 `$XDG_DATA_HOME/rhine.music.rhine_music_database/`，模式选择保存在 `$XDG_CONFIG_HOME/rhine-music-database/mode`；缓存遵循 `$XDG_CACHE_HOME`。

## 运行与能力

- 首次启动选择驻派模式或行动模式，选择写入配置文件并可在设置中切换启动模式。
- **行动模式：** 使用 Flick Rust/CPAL 音频链路，支持 EQ、动态、FX、卷积 IR 文件选择、AutoEQ、流信息轮询和重启恢复；Android 专属 UAC2 桥在 Linux 关闭。
- **视频：** `video_player` 使用 GStreamer `playbin` 解码到 RGBA 像素缓冲并注册为 Flutter 纹理；支持网络地址、本地文件、播放/暂停、定位、倍速、循环、缓冲与错误事件。MV 音频由主播放器负责，视频链路保持静音。
- **键盘：** 绑定与平台无关（桌面、Android 外接键盘、电视遥控器同一套）：`Space` 播放/暂停，`←`/`→` 上/下一首，`↑`/`↓` 调应用内音量，`J`/`L` 前后跳 2% 进度，`Q` 打开队列，`Esc` 返回，`1`–`4` 切换资料库/搜索/发现/设置（小键盘同样有效），`PageUp`/`PageDown` 前后翻页。输入框里的按键优先交给输入框，只有 `Esc` 例外。
- **驻派模式：** 启动 bundle 内 Qt 桌面宿主，保留 Qt HUD、3D 场景、独立 `RhinePlaybackService`、托盘、引导页与插件运行时；Flutter 入口只负责模式选择。
- **系统媒体：** 行动模式经 `org.mpris.MediaPlayer2.rhine` 提供播放、暂停、切歌、`Seek`、`SetPosition`、`Stop`、`Raise`、`Quit` 与状态同步；Qt FullMode 由 `Qt/src/Platform.cpp` 注册同名 MPRIS 服务。
- **插件桥：** 行动模式沿用 `MusicBridge/ios-runtime.cjs` 协议，由 Linux Node 宿主通过本地回环与随机令牌启动 Worker；FullMode 使用 Qt 的基于进程的插件宿主。
- **CLI：** 行动模式内置 CLI Agent 终端与兼容后端，见 [CLI 终端平台](CLI.md)。
- **封面保存：** 行动模式保存到 `xdg-user-dir PICTURES` 下的 `RHINE Music`。
- **Linux 无 UAC2 桥：** 设备列表保持为空，硬件路由显示未连接；`uac2Settings` 接受软件 DSP 设置，避免普通音频设置事务被误回滚。

### 已知边界

- GStreamer 编解码插件由系统提供，发布包需要自行声明运行时依赖；缺少 H.264 等解码器时会在视频播放阶段返回错误。
- 当前 Linux 默认产出可重定位 bundle、Debian `.deb` 与 pacman `.pkg.tar.zst`，不包含 AppImage 打包流程。
- 真实音频输出仍依赖系统 PipeWire / PulseAudio / ALSA 配置；构建与离线测试不能替代硬件验收。

## 验证

```sh
flutter test --no-pub \
  test/entry/platform_entry_test.dart \
  test/platform/linux_full_mode_test.dart \
  test/platform/linux_mode_store_test.dart \
  test/platform/linux_mpris_test.dart \
  test/platform/linux_platform_services_test.dart \
  test/platform/linux_plugin_bridge_test.dart \
  test/platform/linux_video_player_test.dart \
  test/platform/linux_window_test.dart \
  test/cli/cli_gateway_test.dart \
  test/cli/lite_cli_terminal_page_test.dart \
  test/lite/audio/lite_audio_ports_test.dart \
  test/lite/audio/lite_flick_audio_port_test.dart \
  -r expanded

flutter test --no-pub integration_test/linux_video_player_test.dart -d linux -r expanded
node --test scripts/test-flick-patches.cjs scripts/test-cli-terminal.cjs
npm run test:linux-package
npm run check:provider-literals
python3 scripts/check-qt-project.py
```

涉及 Qt FullMode、QML 或平台资源时，还应验证构建后的完整 bundle 而不是只检查 Flutter 目录。
