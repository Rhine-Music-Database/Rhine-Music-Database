# RHINE MUSIC DATABASE

**简体中文** · [English](README.en.md)

**基于莱茵生命终端的音乐面板**

本项目是对《明日方舟》特别映像「莱茵生命：访问」终端界面的非官方复刻。

当前主发布目标为 **Android Flutter 入口 + Flutter LiteMode + 原生 Qt FullMode**，支持 Android 9（API 28）及以上，仅 `arm64-v8a`。Flutter `EntryActivity` 负责模式选择；选择驻派模式后由独立的 `QtActivityBase` Activity 接管窗口、3D、播放与插件运行时，选择行动模式后由 Flutter LiteMode 接管。两种模式处于同一应用进程，共用插件目录、凭据与缓存契约。

同一工作树还包含 **Linux x86_64 Flutter bundle** 构建目标：行动模式在 Flutter 进程内运行，驻派模式交接给 bundle 内的 Qt 桌面宿主与独立播放服务。Qt 原生桌面/iOS 源码与平台配置仍被共享原生层使用，但不属于当前 Android 发布链路；请勿把上游 `npm run build`、`npm run build:ios` 等旧命令套用到本仓库。

Rhine Music Database 提供插件化多来源检索、账号登录、播放、同步歌词、评论、本地音乐、关联 MV 与系统媒体控制。

默认支持**塞壬唱片**（官网音源）和**本地来源**（本地音乐在桌面/Linux 目标启用，Android 能力表关闭），第三方音乐来源可在插件市场安装、启用、卸载或回滚。

**音质和播放取决于账号权限；本项目不提供音乐下载。**

[快速开始](#快速开始) · [功能列表](#功能列表) · [架构](#架构) · [从源码构建](#从源码构建) · [Android 文档](docs/ANDROID.md) · [Linux 文档](docs/LINUX.md)

## 快速开始

Android 安装包请从 [GitHub Releases](https://github.com/Rhine-Music-Database/Rhine-Music-Database/releases) 获取。源码构建产物位于：

```text
build/app/outputs/flutter-apk/app-arm64-v8a-release.apk
build/app/outputs/flutter-apk/app-arm64-v8a-debug.apk
```

Android 包只包含 `arm64-v8a`。debug 构建使用 Gradle 调试签名；release 只有在提供完整签名材料时才签名，否则保持未签名，不会回退到调试密钥。安装和升级需要使用同一签名。

Linux Flutter bundle 产物位于：

```text
build/linux/x64/release/bundle/
build/linux/x64/debug/bundle/
```

完整构建默认同时生成安装包：

```text
build/linux/x64/release/packages/*.deb
build/linux/x64/release/packages/*.pkg.tar.zst
```

完整构建与运行说明见 [Android 构建与平台说明](docs/ANDROID.md) 和 [Linux 桌面（Flutter）](docs/LINUX.md)。

## 功能列表

勾选表示当前源码已实现；未勾选表示尚未实现，不代表承诺开发。不同模式与平台的能力边界以对应文档为准。

### 第三方音乐平台与插件

- [x] 歌曲、专辑、歌单、歌手搜索与分页
- [x] 歌手歌曲分页与发行专辑
- [x] 扫码、手机短信验证码及插件声明登录方式
- [x] 喜欢歌曲与收藏歌单、专辑、歌手
- [x] 创建、重命名、删除自己的歌单
- [x] 歌曲加入或移出歌单
- [x] 每日推荐、推荐歌单、排行榜、新专辑、分类歌单
- [x] 面板内播放与插件声明的官方客户端入口
- [x] 登录平台的播放生命周期与听歌时长上报
- [x] 同步歌词、逐句滚动、评论与关联 MV
- [x] 插件安装、启用、禁用、更新、回滚与即时重载
- [x] 官方/第三方来源区分，安装与回滚保留来源收据
- [x] Node 受控模块加载，限制高危内置模块、原生扩展与目录越界
- [ ] 云盘、电台

插件协议与维护说明见 [插件系统](docs/插件系统.md)，SDK 契约见 [MusicBridge 插件 SDK](MusicBridge/plugins/sdk/README.md)。

### 行动模式（Flutter LiteMode）

- [x] Android 使用 Flick Rust/Oboe；Linux 使用 Flick Rust/CPAL 音频链路
- [x] EQ、AutoEQ、动态、FX、卷积 IR、扩展音量与防削波
- [x] Android USB DAC（UAC2）直传、格式策略、原生 DSD、bit-perfect 与热插拔恢复
- [x] 播放页实时显示输出采样率、位深、声道与码率
- [x] 歌曲详情、歌词、评论、队列拖动重排与关联 MV
- [x] 插件登录与平台设置直连，与完全模式共用账号和插件目录
- [x] 按真实播放状态同步网易云听歌时长，上报失败不影响播放
- [x] 播放、暂停、切歌、进度、音量、循环与随机播放
- [x] 播放栏歌词入口、当前歌曲歌词页、点击跳词、单曲校准与离线缓存
- [x] 搜索历史、播放历史、浅色/深色/跟随系统与减少动效
- [x] 按歌手或专辑分组浏览已载入结果
- [x] 多来源插件选择及账号、请求、缓存隔离
- [x] 统一键盘绑定：桌面、Android 外接键盘与遥控器共用一套快捷键
- [x] Linux GStreamer MV 播放与 MPRIS 系统媒体控制
- [x] 内置 CLI Agent 终端平台与 MCP 能力桥，见 [CLI 终端平台](docs/CLI.md)

### 驻派模式（原生 Qt FullMode）

- [x] 首次启动引导、平台安装与登录引导、隐私说明
- [x] 原生 3D 资料库、唱片盒、唱片与动画场景
- [x] 响应式 HUD，支持横竖屏与桌面窗口尺寸切换
- [x] 播放队列、歌词、评论、发现、搜索、资料库、歌单管理与设置
- [x] 多来源插件直接选择与隔离账号、缓存及凭据
- [x] 插件市场安装确认、官方/第三方来源提示与可恢复安装事务
- [x] Android 使用 Qt Multimedia 的系统 MediaPlayer，并接入 `RhineMediaService` 的 MediaSession、通知与音频焦点
- [x] Linux 使用 Qt 播放服务、桌面托盘、MPRIS、窗口与全屏控制
- [x] Qt 桌面目标保留本地音乐索引、标签分组、红心收藏与喜欢列表、歌词/封面回退及忽略规则
- [ ] Android 本地音乐与官方客户端交付（移动端能力表关闭）

### 平台集成

- [x] Android 9（API 28）及以上、`arm64-v8a`
- [x] Android 文件导入插件包与沙箱内安装事务
- [x] Android 前台媒体通知、锁屏与耳机/蓝牙按键
- [x] Linux x86_64 Flutter bundle，含 Qt FullMode staging、Qt 播放服务与可重定位运行时
- [x] Linux XDG 数据/缓存路径、`xdg-open` 与封面保存到图片目录
- [x] Windows/macOS/iOS Qt 原生源码与平台配置保留在共享构建树中（非当前 Android 发布路径，见 [架构](docs/ARCHITECTURE.md)）

Qt 原生层还保留 Windows/macOS/iOS 的上游能力，例如 Apple 平台的播放页 DSP（均衡器、前级增益、耳机串馈、立体声音效、动态压缩和限幅，默认关闭并在下次载入音轨时生效）、Windows 的桌面壁纸/任务栏/全屏与 WASAPI DSP、macOS/iOS Metal 渲染与 AVPlayer 音频后端。它们与移动端 capability matrix 分开维护，不能据此推断 Android 发布包拥有相同能力。

## 架构

![面板总览](Assets/previews/panel.webp)

```text
Flutter 入口（lib/main.dart / lib/android_entrypoints.dart）
  ├─ 驻派模式（FullMode）
  │    ├─ Android: EntryActivity → 独立 QtActivityBase，Qt 独占窗口、3D、播放、HUD 与插件
  │    └─ Linux:   PlatformEntryApp → LinuxModeHost → bundle/bin/rhine-fullmode
  │                   → RhineMusicDatabase + RhinePlaybackService
  └─ 行动模式（LiteMode）
       └─ 独立 Flutter Activity / 进程内 LiteApp
            → Flick Rust 音频 + Flutter UI + 内嵌 Node 插件桥
```

- **Flutter 入口：** `lib/entry/` 负责模式选择、持久化保存与启动交接；`lib/lite/` 是行动模式。
- **Qt FullMode：** Android 由 `MainActivity : QtActivityBase` 承载；Linux 由 bundle 内 Qt 桌面宿主承载。两者都不由 Flutter 业务页面或生产 PlatformView 承载。
- **保留的内嵌契约：** `lib/basic/`、`lib/platform/qt_platform_view.dart`、`QtPlatformViewHost.kt` 与相关 MethodChannel/测试继续保留，用于既有宿主契约与嵌入式路径；当前生产入口不把驻派模式挂到 Flutter PlatformView 中。
- **Node 桥：** Android 以 `libnode.so` 在进程内启动 Node 运行时；Linux 行动模式使用随包 Node 或 `node`，由本地回环与随机令牌握手；插件业务 Worker 与控制 Worker 分离。
- **共享数据契约：** 插件目录、凭据、缓存与会话路径在 FullMode 与 LiteMode 间保持一致。Android 位于应用沙箱，Linux 遵循 XDG 目录。

### 界面预览

<table>
  <tr>
    <td width="50%"><img src="Assets/previews/detail.webp" alt="歌曲详情" /></td>
    <td width="50%"><img src="Assets/previews/lyrics.webp" alt="同步歌词" /></td>
  </tr>
  <tr>
    <td align="center"><strong>歌曲详情</strong></td>
    <td align="center"><strong>歌词页面</strong></td>
  </tr>
  <tr>
    <td width="50%"><img src="Assets/previews/discover.webp" alt="探索" /></td>
    <td width="50%"><img src="Assets/previews/list.webp" alt="歌手页与曲目列表" /></td>
  </tr>
  <tr>
    <td align="center"><strong>探索</strong></td>
    <td align="center"><strong>歌手页与曲目列表</strong></td>
  </tr>
  <tr>
    <td width="50%"><img src="Assets/previews/select.webp" alt="选择界面" /></td>
    <td width="50%"><img src="Assets/previews/settings.webp" alt="面板设置" /></td>
  </tr>
  <tr>
    <td align="center"><strong>歌单选择</strong></td>
    <td align="center"><strong>面板设置</strong></td>
  </tr>
  <tr>
    <td width="50%"><img src="Assets/previews/panel_glass.webp" alt="控制面板（透明主题）" /></td>
    <td width="50%"><img src="Assets/previews/select_glass.webp" alt="选择界面（透明主题）" /></td>
  </tr>
  <tr>
    <td align="center"><strong>资料库（透明主题）</strong></td>
    <td align="center"><strong>歌单选择（透明主题）</strong></td>
  </tr>
  <tr>
    <td width="50%"><img src="Assets/previews/detail_glass.webp" alt="歌曲详情（透明主题）" /></td>
    <td width="50%"><img src="Assets/previews/lyrics_glass.webp" alt="歌词页面（透明主题）" /></td>
  </tr>
  <tr>
    <td align="center"><strong>歌曲详情（透明主题）</strong></td>
    <td align="center"><strong>歌词页面（透明主题）</strong></td>
  </tr>
</table>

<table>
  <tr>
    <td width="33%"><img src="Assets/previews/mobile_library.webp" alt="移动端资料库" /></td>
    <td width="33%"><img src="Assets/previews/mobile_detail.webp" alt="移动端歌曲详情" /></td>
    <td width="33%"><img src="Assets/previews/mobile_lyrics.webp" alt="移动端歌词" /></td>
  </tr>
  <tr>
    <td align="center"><strong>资料库（移动端）</strong></td>
    <td align="center"><strong>唱片档案（移动端）</strong></td>
    <td align="center"><strong>歌词页面（移动端）</strong></td>
  </tr>
</table>



## 快速开始

### 获取应用

#### App Store 版

**iOS / iPadOS**：仅支持 **Apple Music**（如需其他音源请使用自签 IPA），前往 [TestFlight 下载](https://testflight.apple.com/join/cMMbbVKk)。

#### 社区版

请从 [GitHub Releases](https://github.com/Rhine-Music-Database/Rhine-Music-Database/releases) 下载对应平台的安装包。源码构建产物位于：

| 平台         | 程序                                                         |
| ------------ | ------------------------------------------------------------ |
| macOS        | `output/RHINE MUSIC DATABASE.app`                            |
| Windows      | `output/RhineMusicDatabase-<版本或提交号>-Windows-x64-Setup.exe` |
| Linux        | `output/RhineMusicDatabase-<版本或提交号>-Linux-x86_64.AppImage` |
| Linux（NixOS） | `result/bin/RhineMusicDatabase`                              |
| iOS / iPadOS | `output/RhineMusicDatabase-<版本或提交号>-ios-unsigned.ipa`      |

> [!WARNING]
> 仅在确认安装包来自本项目 Releases 后执行以下命令。
>
> macOS 若提示应用已损坏，可移除隔离属性：
>
> ```sh
> xattr -r -d com.apple.quarantine '/Applications/RHINE MUSIC DATABASE.app'
> ```
>
> 随后前往「系统设置 → 隐私与安全性」允许打开。

Windows 运行 `RhineMusicDatabase-<版本或提交号>-Windows-x64-Setup.exe` 安装程序。

Linux 赋予执行权限后直接运行 AppImage。Qt 运行时、QML 模块、FFmpeg 与 Node 桥接都已随包提供：

```sh
chmod +x 'RhineMusicDatabase-<版本或提交号>-Linux-x86_64.AppImage'
./'RhineMusicDatabase-<版本或提交号>-Linux-x86_64.AppImage'
```

没有 FUSE 的环境（容器、部分滚动发行版）可追加 `--appimage-extract-and-run` 参数。

iOS / iPadOS 需要使用自签工具安装，推荐使用 [iloader](https://github.com/nab138/iloader)。

Linux 和 Windows 默认使用 FFmpeg 音频后端。Windows 设置 `QT_MEDIA_BACKEND=windows` 可临时使用原生后端。macOS 和 iOS / iPadOS 使用 AVPlayer 音频后端。

Apple 平台可在设置的播放页调整均衡器、前级增益、耳机串馈、立体声音效、动态压缩和限幅。音效默认关闭，修改在下次载入音轨时生效。启用音效后，需要变速对拍的过渡改用原速淡入淡出。仅处理单声道或双声道 Float32 音频，无法取得可处理音轨时保持原声。



## 功能列表

勾选表示已实现；未勾选表示当前未实现，不代表承诺开发。

### 第三方音乐平台

- [x] 歌曲、专辑、歌单、歌手搜索与分页
- [x] 歌手歌曲分页与发行专辑
- [x] 扫码、手机短信验证码登录
- [x] 喜欢歌曲与收藏歌单、专辑、歌手
- [x] 创建、重命名、删除自己的歌单
- [x] 歌曲加入或移出歌单
- [x] 每日推荐、推荐歌单、排行榜、新专辑、分类歌单
- [x] 面板内播放与插件声明的官方客户端入口
- [x] 同步歌词与逐句滚动
- [x] 歌曲评论浏览：由支持评论 operation 的插件读取；塞壬唱片可匹配可用评论来源
- [x] 关联 MV 自动静音播放、独立窗口、视频版本选择、全屏与透明度调节
- [x] Windows 桌面壁纸模式、显示器选择、桌面进度控制与音乐频谱波浪
- [ ] 云盘、电台

### 本地音乐

- [x] 导入文件或递归导入文件夹并建立索引，支持 MP3、FLAC、M4A、MP4、AAC、OGG、Opus、APE、WAV、AIFF、WV、WMA、MPC
- [x] 读取标题、歌手、专辑、年份、时长、采样率与码率；无标签时从“歌手 - 歌名”文件名推断检索词
- [x] 同目录 `cover`、`folder` 或 `front` 图片优先，其次读取内嵌封面，封面缓存到应用数据目录
- [x] 同名 `.lrc` 歌词优先，其次内嵌歌词；本地歌词来源可选自动、本地或指定平台
- [x] 缺少歌词或封面时复用跨平台录音匹配补充，不改写音频标签或音乐文件
- [x] 按歌曲、歌手、专辑与文件夹分组浏览，支持本地检索
- [x] 面板内播放、播放队列与同步歌词
- [x] 按文件名、编码格式、采样率与码率近似匹配插件提供的音质档位
- [x] `.rhineignore` 或 `.foliaignore` 排除规则，支持 `*`、`?`、`**`、目录末尾 `/`、根路径前导 `/` 与 `!` 否定
- [x] 重新扫描、取消扫描；移除导入位置只删除索引，不删除磁盘文件
- [x] 离线时已导入的曲目、封面与本地歌词仍可播放

### 面板

- [x] 三维光盘盒、唱片与资料库动画
- [x] 原生全屏与窗口模式切换
- [x] Windows 主窗口按 `F11` 切换全屏。竖屏全屏时右上角常驻「退出全屏」，横屏时将鼠标移到顶部即可显示。
- [x] Windows 全屏时按 `Esc` 可退出全屏，按住不放也不会继续返回上一页。输入框、弹窗、查看器和资料库概览优先处理 `Esc`。
- [x] Windows 多屏时点击「换屏」可保留窗口模式并记住目标显示器。也可拖动全屏顶部空白处还原并移动窗口。
- [x] 按歌手或专辑分组浏览已载入结果
- [x] 多来源插件直接选择与账号、请求、缓存隔离
- [x] 播放、暂停、切歌、进度与音量控制
- [x] 播放栏歌词入口、当前歌曲歌词页面、点击歌词跳转、单曲时间校准与离线歌词缓存
- [x] 播放队列、删除待播曲目、循环与随机播放
- [x] 搜索历史、播放历史与本机偏好保存
- [x] 亮色、暗色、跟随系统与减少动效
- [x] 音质选择与试听提示
- [x] Windows 任务栏歌曲信息、专辑封面与缩略图播放控制
- [x] macOS 系统媒体按钮
- [x] macOS Apple Silicon、Linux x86_64 与 Windows x64 构建和打包
- [x] 歌曲关联 MV 自动播放（桌面端）

## 图形后端与渲染能力

| Platform     | Vulkan | Direct3D 12 | OpenGL | Metal |
| ------------ | ------ | ----------- | ------ | ----- |
| Windows      | ✅ （默认） | ✅          | ✅     | -     |
| macOS        | -      | -           | -      | ✅    |
| iOS / iPadOS | -      | -           | -      | ✅    |
| Linux        | ✅ （默认） | -           | ✅     | -     |

| API         | FXAA   | SSAA   | MSAA   | TAA     | Upscaling        | Frame Generation |
| ----------- | ------ | ------ | ------ | ------- | ---------------- | ---------------- |
| Vulkan      | ✅     | 2x MAX | 8x MAX | ✅      | EASU + RCAS      | ✅               |
| Direct3D 12 | ✅     | 2x MAX | 8x MAX | ✅      | EASU + RCAS / FSR3 | ✅               |
| OpenGL      | ✅     | 2x MAX | 8x MAX | ✅      | EASU + RCAS      | -                |
| Metal       | -      | -      | -      | MetalFX | MetalFX Temporal | MetalFX          |

## 从源码构建

### 通用前置条件

- Flutter 3.50.x / Dart 3.14.x；CI 固定 Flutter `3.50.4`
- Node.js 与 npm，先执行 `npm ci`
- Python 3、CMake 3.24+ 与 Ninja
- Android/Linux 分别使用各自的 Qt 6.12.1 kit

Android 还需要 Android SDK、NDK r28+（`libnode.so` 源码构建另需 NDK r24 与 Python 3.11）、Rust `aarch64-linux-android` 目标和 Flick/Qt/media-kit 子模块。Linux 还需要 GTK 3、GStreamer 1.x、Rust stable 与 Qt 桌面依赖；完整清单见 [docs/LINUX.md](docs/LINUX.md)。

### Android

```sh
git submodule update --init --depth 1 third_party/qt third_party/Flick third_party/media-kit
npm ci
npm run build:qt:android -- --check
# 本机没有 Qt Android kit 时先运行：npm run build:qt:android
npm run build:libnode:android
npm run build:flutter:android
# 调试包：npm run build:flutter:android -- --debug
npm run check:android-16kb -- build/app/outputs/flutter-apk/app-arm64-v8a-release.apk
```

正式 Android 产物只走 `npm run build:flutter:android`。裸 `flutter build apk` 会跳过资源、Qt staging、Flick 补丁、APK 分片、版本码与 16 KB ELF 对齐校验；Gradle 也硬性要求 Qt staging 与 `lib/android_entrypoints.dart` 双入口完整。Android 所有共享库（Qt、应用与 nodehost、Flick Rust、Flutter/Sentry/DataStore 及源码构建的 `libnode.so`）统一按 16 KB 页对齐构建并检查。环境变量、JDK 版本区间、签名和排障见 [docs/ANDROID.md](docs/ANDROID.md)。

真机核验、保数据安装、模式切换、截图/输入和性能诊断见 [Android 真机操作与调试](.agents/skills/rhine-device-debug/SKILL.md) 与 [docs/ANDROID.md](docs/ANDROID.md#17-真机操作与调试)。该 skill 由仓库维护并标记为可更新。

#### Android release 签名

release 签名材料按以下优先级读取：

1. Gradle 属性 `-PrhineSigningProperties=<文件>`
2. 环境变量 `RHINE_ANDROID_SIGNING_PROPERTIES=<文件>`
3. `android/keystore.properties`

属性文件提供 `storeFile`、`storePassword`、`keyAlias`、`keyPassword`。相对 `storeFile` 按属性文件所在目录解析。材料缺失或不完整时构建产物保持未签名；不要把密钥或口令提交到仓库。

### Linux x86_64

```sh
git submodule update --init --depth 1 third_party/Flick
npm ci
flutter pub get
npm run build:flutter:linux -- --no-pub
# 调试包：npm run build:flutter:linux -- --debug --no-pub
```

必须用 `npm run build:flutter:linux`：脚本会准备资源、在编译 Flick 前应用并还原 `patches/flick/*.patch`、暂存 Qt FullMode、Qt 播放服务与 MusicBridge，并默认生成 Debian `.deb` 与 Arch Linux pacman `.pkg.tar.zst`（`--no-package` 可跳过；已有完整 bundle 可用 `npm run package:linux` 重打包）。裸 `flutter build linux` 会得到缺少 Qt FullMode 或 Flick 补丁不匹配的 bundle。`RHINE_QT_ROOT` / `QT_ROOT` 指定 Qt kit；`RHINE_NODE_BINARY` 控制构建时随包的独立 Node，`RHINE_NODE_EXECUTABLE` 可在运行时覆盖 Node 可执行文件。

### 检查与回归

```sh
npm run lint
npm run format:check
npm run check:contract-freeze
npm run check:provider-literals
python3 scripts/check-qt-project.py
node --test scripts/test-plugin-registry.cjs scripts/test-plugin-package.cjs scripts/test-ios-bridge-plugin.cjs
node --test scripts/test-cli-terminal.cjs scripts/test-flick-patches.cjs
flutter test test/entry/platform_entry_test.dart -r expanded
```

`git diff --check` 用于检查空白错误。涉及 HUD、布局、音频或平台能力时，先核对 [docs/flutter-migration/contracts/](docs/flutter-migration/contracts/) 中对应冻结契约。

## 数据与隐私

搜索、歌曲资料、扫码与个人音乐库请求发送至已安装音乐来源插件声明的 API 与图片域名。原始认证记录由宿主与 Node 桥处理，不进入普通日志；Android 落在应用沙箱的平台凭据接口，Linux 遵循 XDG 数据目录。

会话、插件、搜索历史和播放历史保存在应用私有目录或 XDG 数据根。清除缓存不会删除主题、账号、插件安装记录、`plugin-data` 或用户显式保存的数据。Flutter 启动层的诊断初始化位于 `lib/core/diagnostics/flutter_bootstrap.dart`；启动同意门与页面模块保留在 `lib/app/consent_gate.dart`、`lib/ui/pages/consent_page.dart`，Android 诊断/缓存路径属于平台隔离契约。

iOS App Store 版使用「导入外部歌单」功能时，仅会将用户主动粘贴的公开歌单链接或分享文案直接发送至第三方公共解析服务 `playlistout-api.lengxiqwq.com`（由开源项目 [Playlist Out](https://github.com/LengxiQwQ/playlistout) 提供），不附带 Apple 凭据或源平台账号信息。

登录为可选功能。应用不读取浏览器或官方客户端的登录信息。

## Star History

<a href="https://www.star-history.com/?repos=rhine-music-database%2Frhine-music-database%2Crhine-music-database%2Frhine-music-database-flutter&type=date&legend=top-left">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=rhine-music-database/rhine-music-database,rhine-music-database/rhine-music-database-flutter&type=date&theme=dark&legend=top-left" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=rhine-music-database/rhine-music-database,rhine-music-database/rhine-music-database-flutter&type=date&legend=top-left" />
   <img alt="Star History Chart" src="https://api.star-history.com/chart?repos=rhine-music-database/rhine-music-database,rhine-music-database/rhine-music-database-flutter&type=date&legend=top-left" />
 </picture>
</a>

## 参考项目

- **[LBEILC / RhineLabUI](https://github.com/LBEILC/RhineLabUI)**：特别感谢原界面、模型与场景作者，版权声明随项目保留。
- **[LyricsX](https://github.com/MxIris-LyricsX-Project/LyricsX)**：歌词获取、解析与显示分层参考。
- **[LyricsKit](https://github.com/MxIris-LyricsX-Project/LyricsKit)**：LRC、YRC、KRC 格式解析移植，`MusicBridge/lyrics-format.cjs` 单独采用 MPL-2.0，固定版本与许可随包保留。
- **[Lyrimuse](https://github.com/Yudaotor/lyrimuse)**：统一时间轴、歌词同步与录音版本匹配思路参考。
- **[Playlist Out](https://github.com/LengxiQwQ/playlistout)**：iOS App Store 版外部歌单分享链接的公共解析服务。

## 声明与许可

本项目在开发过程中广泛使用了 AI 辅助，仍可能存在细微或不易察觉的问题。如遇到问题，欢迎通过 Issue 反馈。

本项目自有源码采用 [MIT + NO CLAUDE License (MITNC-1.0)](LICENSE)（source-available，非 OSI 开源许可）与原作者版权声明。第三方字体、Qt、Flutter、Node.js 和其他依赖分别遵循各自许可证；相关许可随分发包保留，详见 [NOTICE](NOTICE)。

《明日方舟》、莱茵生命及其名称、标志与原作视觉设计的相关权利归各自权利人所有。本项目为非官方衍生作品，项目的 MITNC-1.0 许可不代替第三方内容的授权。
