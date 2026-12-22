# 架构、模块与发行配置

本文描述 merge 后工作树里的实际入口、宿主边界和 Qt 原生层组合。当前主发布目标是 Android；Linux Flutter bundle 是同一工作树内的第二条可构建路径。Qt 原生桌面/iOS 目标保留在共享 CMake 与平台配置中，但不属于当前 Android 发布链路。

## 1. 交付面与入口所有权

```mermaid
flowchart TB
    ENTRY["Flutter 入口<br/>lib/main.dart · lib/android_entrypoints.dart"]
    ANDROID["Android EntryActivity"]
    LINUX["PlatformEntryApp → LinuxModeHost"]
    LITE["行动模式 LiteMode<br/>Flutter LiteApp + Flick 音频"]
    FULL_A["Android Qt FullMode<br/>MainActivity : QtActivityBase"]
    FULL_L["Linux Qt FullMode<br/>bundle/bin/rhine-fullmode"]
    QTSVC["RhineMusicDatabase + RhinePlaybackService"]
    NODE["Node MusicBridge<br/>业务 Worker + 控制 Worker"]

    ENTRY --> ANDROID
    ENTRY --> LINUX
    ANDROID -->|选择 Full| FULL_A
    ANDROID -->|选择 Lite| LITE
    LINUX -->|选择 Full| FULL_L
    LINUX -->|选择 Lite| LITE
    FULL_L --> QTSVC
    FULL_A -. libnode.so .-> NODE
    LITE -. Android libnode / Linux Node .-> NODE
```

- **Android：** `EntryActivity` 是唯一 Launcher。模式选择写入本机存储后，`MainActivity : QtActivityBase` 与 `lite.MainActivity` 各自独占对应模式的窗口；它们共享同一应用进程、应用沙箱、插件目录、凭据和缓存契约。FullMode 不创建 Flutter Engine，LiteMode 不初始化 Qt FullMode。
- **Linux x86_64：** `PlatformEntryApp` 根据 `TargetPlatform.linux` 进入 `LinuxModeHost`。LiteMode 留在 Flutter；FullMode 调用 GTK runner 启动 bundle 内 `bin/rhine-fullmode`，随后退出 Flutter。`rhine-fullmode` 以 `bin/RhineMusicDatabase` 为主程序，配套 `bin/RhinePlaybackService`、Qt 插件、QML 模块、资源和 MusicBridge。
- **保留的内嵌路径：** `lib/basic/`、`lib/platform/qt_platform_view.dart`、`QtPlatformViewHost.kt`、MethodChannel 与相关测试继续保留，用于既有进程内边界和嵌入式契约。当前生产模式选择不把 FullMode 挂进 Flutter PlatformView。
- **平台选择：** UI 与设置只消费平台能力表，不在页面内猜测设备名。移动端关闭本地音乐、官方客户端交付与应用内音量；桌面目标按各自能力表启用。详见 `Qt/src/PlatformFeatures.h` 与 `lib/platform/capability_matrix.dart`。

## 2. Qt 原生层组合

```mermaid
flowchart TB
    HOST["Host<br/>业务协调与组合"]
    HOST --> PROVIDER["音乐服务接口"]
    HOST --> PLAYBACK["播放服务"]
    HOST --> STORAGE["存储服务"]
    HOST --> ACCOUNT["账号服务"]
    HOST --> PLATFORM["平台服务"]
    PROVIDER --> LOCAL["本地音乐"]
    PROVIDER --> BUILTIN["内置音乐来源"]
    PROVIDER -.可选.-> PLUGIN["第三方插件"]
    PROVIDER -.未来.-> MUSIC["MusicKit 等原生来源"]
    PLUGIN --> RUNTIME["Node Runtime"]
    PLUGIN --> INSTALL["插件安装器"]
    INSTALL --> MARKET["插件市场"]
    style HOST fill:#2471a3,color:#fff
    style PROVIDER fill:#2471a3,color:#fff
    style PLUGIN fill:#208754,color:#fff
    style RUNTIME fill:#208754,color:#fff
    style INSTALL fill:#208754,color:#fff
    style MARKET fill:#208754,color:#fff
    style MUSIC fill:#777,color:#fff
```

### 2.1 Host 与业务所有权

- 每个 Host 持有一个 [MusicProviders](../Qt/src/MusicProviders.h)，保留请求合并、缓存、账号代数和现有 UI / IPC 入口。排队时只传递请求标识，启动后重新获取凭据；关闭时先断开进程回调，再结束运行时。
- MusicProviders 用 ProviderRegistry 组合 local、siren 及验证通过的来源，持有 [ThirdPartyPlugins](../Qt/src/PluginService.h)。安装会话借用 Host 的网络和图像缓存，先于它们析构；安装完成通过信号请求 Host 协调重载。
- [AccountService](../Qt/src/AccountService.h) 处理凭据迁移、认证、分来源读写和退出。Host 保留会话与平台持久化。
- 播放、存储和平台分别沿用 PlaybackConnection / AudioPlayer、AppStorage / CacheManager 和 Platform 系列接口。
- 内置 Siren、本地歌词解析与注音通过同一个 [Worker](../MusicBridge/worker.cjs) 执行；本地文件索引由本地资料库负责。当前应用仍编译插件系统与 Node 支持。

### 2.2 实际编译目标

根 [CMakeLists.txt](../CMakeLists.txt) 显式列出核心源码组。Android 由 `Qt/Android.cmake` 在 `RHINE_FLUTTER_HOST_ONLY=ON` 下只产 `libRhineMusicDatabase_arm64-v8a.so` 与 `androiddeployqt --aux-mode` staging；纯 Qt APK/AAB 目标在 CMake 与脚本两层 fail-closed。Linux Flutter 构建由 `scripts/linux-qt-runtime.cjs` 编出 `RhineMusicDatabase` 与 `RhinePlaybackService`，再与 Flutter bundle 合并。

```mermaid
flowchart TD
    App["RhineMusicDatabase<br/>main / Engine / QML / RHI"] --> Core["RhineCore<br/>NativeApplication / HUD / Scene / MusicLibrary"]
    App --> GPU["平台呈现、着色器、可用的 FidelityFX 后端"]
    App -. 本地 IPC .-> Service["RhinePlaybackService（Linux 桌面）"]
    Core --> Local["本地资料库、TagLib、渲染缓存"]
    Core --> Playback["共享播放源码"]
    Service --> Playback
    Playback --> Business["Host / MusicApi / MusicPlayer / 队列 / 歌词 / 公共数据"]
    Playback --> Audio["AudioPlayer / RhineAudioOutput / 音频缓存"]
    Playback --> Platform["平台实现、AppIdentity、AppStorage"]
    Audio --> Backend["Qt 输出 / Apple 原生 / Windows 过渡"]
    Backend -. 可选 .-> DSP["RhineDsp · Rust 静态库 / C ABI"]
    Business --> Account["AccountService"]
    Business --> Music["MusicProviders"]
    Music --> Registry["ProviderRegistry · local / siren / 验证通过的来源"]
    Account --> Registry
    Music --> Plugins["ThirdPartyPlugins · PluginCatalog / BridgeProcess"]
    Plugins --> Providers["PluginInstallSession"]
    Providers --> Source["PluginMarketSource / PluginMarketRelease"]
    Providers --> Installer["PluginInstaller · 提交与恢复"]
    Source --> Package["PluginPackage · 包约束"]
    Installer --> Package
    Plugins -. 桌面 QProcess / 移动端 Node .-> Worker["Worker / 插件 SDK"]
```

- **界面与渲染：** Engine 驱动状态和帧，NativeHud 生成绘制命令与命中区，RhiScene 消费场景数据。Qt Quick、呈现窗口、FSR 和 FG 实现留在应用目标。播放服务不链接 HUD、QML 或渲染资源。详见 [渲染架构](RENDER-ARCHITECTURE.md)。
- **播放与存储：** Linux 桌面的 GUI 通过 PlaybackConnection 向 `RhinePlaybackService` 发送命令并持有快照，服务持有权威队列、播放设备及缓存。Android FullMode 与 iOS 在进程内组合。Android 与 Linux LiteMode 不经过 Qt 播放服务，分别使用 [音频链路](audio/service-chain.md) 中的 Flick 路径。
- **提供者与安装：** MusicApi 经 Host 到 Worker，Qt 的 ProviderRegistry 投影插件描述。PluginInstallSession 持有市场请求、下载进度和安装确认状态；PluginMarketSource 按刷新时固定的来源解析索引和发布附件；PluginControl 调用独立控制程序。预装清单、插件执行、安装与市场是不同能力。详见 [插件系统](插件系统.md)。
- **CLI 平台：** LiteMode 内置 `cli` descriptor、`lib/cli/` 页面/端口与 `MusicBridge/cli/` 终端环境，复用现有 Node Worker 的 `/native/cli/<operation>` 路由。它不依赖 Qt FullMode，详见 [CLI 终端平台](CLI.md)。
- **共享 HUD 组件与主题：** [HudTheme.h](../Qt/src/hud/HudTheme.h) 提供卡片/动作栏/标签页/列表行共用接口，布局与命中共用舞台坐标；主题只通过 `Canvas` 与 `Palette` 访问绘制能力，不读取播放器或宿主窗口。[RhineTheme.cpp](../Qt/src/hud/themes/rhine/RhineTheme.cpp) 与 [GlassTheme.cpp](../Qt/src/hud/themes/glass/GlassTheme.cpp) 分别实现普通与透明主题，`NativeHud`、歌曲详情、设置、队列和搜索卡片复用同一组件语义，避免各页分叉主题逻辑。
- **首次启动引导：** [NativeHudOnboarding.cpp](../Qt/src/NativeHudOnboarding.cpp) 与 [Onboarding.qml](../Qt/qml/Onboarding.qml) 管理欢迎、平台安装/登录、预设与隐私页；`onboarding` 偏好持久化，引导期间登录成功会延迟资料库初始化直到引导结束。
- **身份、更新与诊断：** AppIdentity 提供版本和提交标题；更新器随 NativeHud 构造和销毁；Android Flutter 启动层通过 `lib/core/diagnostics/flutter_bootstrap.dart` 初始化诊断桥。启动同意门与 Android 诊断/缓存隔离模块保留在 Dart/Kotlin/C++ 中，修改入口时不得绕过相应平台边界。
- **品牌和资源：** 应用 ID、BuildIdentity、图标和平台 plist 由 CMake 与模板提供。QML 在 [Qt/CMakeLists.txt](../Qt/CMakeLists.txt) 注册；Android 资源由 `Qt/Android.cmake` 编入 qrc；Linux bundle 由 `scripts/linux-qt-runtime.cjs` 收集 Qt 插件、QML 与运行库。

## 3. 配置与能力

[Distribution.cmake](../cmake/Distribution.cmake) 在查找依赖前按目标系统加载 Qt 原生层配置，默认使用 `community`。这些开关供 Qt FullMode 与保留的桌面/iOS 构建树使用；Android Flutter LiteMode 的 Flick DSP 与 UAC2 能力由其自身端口控制。

| 目标平台 | 更新器 | Sentry | SQL 缓存 | D3D12 | FidelityFX SDK | 专属资源 |
| --- | --- | --- | --- | --- | --- | --- |
| [macOS](../cmake/platforms/macOS.cmake) | 开 | 开 | 开 | 关 | 关 | Metal 时域与呈现、菜单栏图标 |
| [iOS / iPadOS](../cmake/platforms/iOS.cmake) | 开 | 开 | 开 | 关 | 关 | Metal 时域与呈现 |
| [Windows](../cmake/platforms/Windows.cmake) | 开 | 开 | 开 | 开 | 开 | ScenePostProcess 和 FSR1 |
| [Linux](../cmake/platforms/Linux.cmake) | 开 | 关 | 开 | 关 | 开 | ScenePostProcess、FSR1 和重投影探针 |

| 选项 | community 默认 | 控制范围 |
| --- | --- | --- |
| RHINE_ENABLE_UPDATER | ON | 更新实现、MOC、定时器、偏好、设置与动作、更新回归目标 |
| RHINE_ENABLE_SENTRY | Apple 和 Windows 开启，Linux 无 SDK | SDK、遥测实现、失败详情、诊断入口、桌面 helper 和许可证、iOS framework 与配套资源 |
| RHINE_ENABLE_DSP | Apple 和 Windows 开启，Linux 关闭 | RhineDsp 静态库、平台适配、声学调音入口、AutoEQ 资源和 DSP 回归 |
| RHINE_ENABLE_SQL_CACHE | ON | Qt Sql 与 SQLite 驱动探测，实际结果为 RHINE_SQL_CACHE |
| RHINE_ENABLE_D3D12_BACKEND | Windows 开启 | D3D12 后端和链接条件 |
| RHINE_ENABLE_FIDELITYFX | Windows 和 Linux 开启 | SDK 构建请求，实际后端还取决于子模块和平台 |

`scripts/distribution.cjs` 只向 Qt 原生配置传递渠道与功能选项；未提供的环境变量会清除上次 npm 构建的缓存覆盖。`rhine-distribution.json` 写入构建目录，打包读取有效值，应用启动不读取该清单。

`cmake/distributions/appstore.cmake` 仍保留为 iOS 原生层的裁剪配置：禁用更新器与 Sentry，只保留 DSP 与 SQL 缓存，不打包 MusicBridge/NodeMobile 或插件。它不是当前 Android/Linux Flutter bundle 的发布入口。

[PlaybackCapabilities](../Qt/src/PlaybackCapabilities.h) 描述启动时选择的输出路径。Qt 默认及 FFmpeg 路径支持受控 PCM 输出，其他 Qt 路径保守关闭相关选项。Apple 原生路径支持自动过渡，Windows FFmpeg 路径具备自动过渡和独占输出选项；能否同时工作仍受输出路由约束。Android Qt FullMode 使用 Qt Multimedia 的 Android 后端。

## 4. 变更与验收

1. 先确定所有者。公共模型和业务不得反向依赖 HUD。新增源码进入对应清单，平台或可选实现用 `target_sources` 加到实际目标。跨目标影响类布局的定义必须传播到所有使用方。
2. 每个可选模块使用同一条件控制依赖获取、源文件及 MOC、链接、入口和回归目标。涉及 QML 时在 `qt_add_qml_module` 前筛选文件，同时检查资源与创建路径。涉及权限时同步平台 manifest/plist。外置程序须同步处理暂存、签名、许可证及增量包残留。
3. Android 产物只走 `npm run build:flutter:android`；Linux bundle 与默认的 `.deb`/pacman 包只走 `npm run build:flutter:linux`。两者都会校验关键产物，不能靠裸 Flutter 命令或旧 `npm run build` / `npm run build:ios` 替代。
4. 修改 Qt 原生模块后用独立目录对照默认与裁剪配置，检查编译图、二进制、界面、资源和依赖。桌面对应 `node --test scripts/test-distribution.cjs`、[成品检查](../scripts/check-distribution.cjs) 与离线自测；Android 通过 `scripts/audit-android.py` 与实机验证。静态扫描不能替代真实链接、设备或音频输出验收。
5. CI 当前包含 Android arm64 与 Linux x64 两条 job：前者调用 `npm run build:flutter:android` 并上传未签名 APK；后者调用 `npm run build:flutter:linux`，校验 bundle 同时含 Flutter、Flick、Qt FullMode、Qt 播放服务、平台插件与资源，并上传默认生成的 Debian `.deb`、pacman `.pkg.tar.zst` 及 bundle 压缩包。

## 5. 后续阶段

1. **提供者与安装边界。** 先分离 Worker 的内置路由与插件装载，给本地歌词和 Siren 建立独立执行路径。保留现有安装锁、回滚和账号隔离，验证没有安装器时文件打开、设置、命令和 Worker 控制通道全部不可达。随后才能成组选择 Node、预装插件、plist 类型声明及权限。
2. **播放能力协商。** 从播放服务发布带版本的能力快照，覆盖重连、旧服务和切曲；Android FullMode 与 Linux PlaybackService 共用语义。拆分 WindowsTransitionPlayer 与 AudioPlayer 的双向依赖前，需验证生命周期、回压、设备切换、缓存 pin 和无缝交接。
3. **呈现与品牌。** 将资源集合、图标和权限模板按真实发行差异组合。继续隔离 Engine、场景快照和呈现时，先建立同机帧时间、内存、图像差异和真实 GPU 基线。保留单一渲染实现，避免只为目录分层复制资源或增加帧内调用。
