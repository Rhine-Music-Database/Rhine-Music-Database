# Android Apple Music 接入设计

> 状态：阶段 A/B 已落地（开关默认 OFF）。当前 `feat/fullmode` 的默认 Android 构建**不包含** Apple Music；
> 真实 `.aar` 与 Developer Token 不入库，需在构建机外部提供。

## 1. 结论与边界

- Apple 官方提供 **MusicKit for Android**（登录库 `MusicKitAuth` + 播放库 `MediaPlayback`，以 `.aar` 分发），
  所以 Android 平台本身支持 Apple Music。
- 本仓库当前只接入了 **Apple 平台原生 Swift MusicKit**（`Qt/appstore/MusicKit`），
  Android 没有任何 MusicKit 代码、`.aar`、Gradle 依赖或 Manifest 组件。
- 现有 `RHINE_MUSICKIT` 抽象层（`Qt/appstore/MusicKit/AppleMusic.h` 的 C ABI）对上层是平台无关的，
  Android 可以新增一个同接口的 Kotlin/JNI 后端，而不改 Host / MusicPlayer / MusicLibrary 的业务分支。

## 2. 当前构建约束（改动前必须知道）

| 位置 | 约束 |
| --- | --- |
| `cmake/distributions/appstore.cmake` | 仅允许 `iOS` / `macOS`，Android 走 appstore 会直接 `FATAL_ERROR` |
| `cmake/platforms/Android.cmake` | 平台特性只有 `SQL_CACHE`，不含 DSP / Sentry / FidelityFX |
| `CMakeLists.txt` | 只有 `RHINE_DISTRIBUTION=appstore` 才 `include(Qt/MusicKit.cmake)` |
| `Qt/MusicKit.cmake` | 启用 Swift、定义 `RHINE_MUSICKIT=1`、链接 `MusicKit`/`AVFAudio`/`SwiftUI` |
| `Qt/src/PlatformFeatures.h` | `RHINE_APP_STORE` 下关闭 `ExternalPlugins` / `OfficialPlayback` / `LocalMusic` |
| `Qt/src/ProviderRegistry.cpp` | `RHINE_APP_STORE` 下只注册内置 `siren`（或 `apple`，取决于 `RHINE_MUSICKIT`） |
| `scripts/check-qt-project.py` | 仅允许 `Qt/appstore/MusicKit` 与 `Qt/tests/MusicKitChecks.swift` 出现 Swift |
| `scripts/build-flutter-android.cjs` | 唯一 Android 出包入口；开关 ON 时 Gradle 从 `vendor/apple-musickit-android/*.aar` 注入依赖 |

Android 构建入口必须保持 `npm run build:flutter:android`，不能新增纯 Qt APK 路径。

## 3. 分阶段实现

### 阶段 A：结构落地（不需要 Apple `.aar`，不改变默认构建产物）

1. `Qt/src/PlatformFeatures.h`：增加 Android 可用的 `RHINE_MUSICKIT` 分支（与 iOS 对齐，
   但 `requestMusicAuthorization` 只在 iOS 声明）。
2. 新增 `Qt/src/AppleMusicAndroid.cpp`：实现 `AppleMusic.h` 声明的全部 C ABI 符号
   （`rhineMusicRequest` / `State` / `Queue` / `Control` / `Authorized` / `Reset` / `Observe` /
   `StartImport` / `CancelImport`），通过 `QJniObject` 调 `rhine/music/database/AppleMusicBridge`。
3. 新增 `android/app/src/main/kotlin/rhine/music/database/AppleMusicBridge.kt`：
   在 `.aar` 未提供时以“未授权/未接入”状态响应，保证 APK 可编译可安装。
4. `Qt/Android.cmake`：当启用 `RHINE_ENABLE_ANDROID_APPLE_MUSIC=ON` 时把上述 C++ 文件编入
   `RhineCore`，并把 `.aar` 加入 Gradle 依赖。
5. 新增独立开关 `RHINE_ENABLE_ANDROID_APPLE_MUSIC`（默认 OFF），避免影响现有 community 包。

验收：默认 Android 构建与回归保持全绿；开启开关且缺少 `.aar` 时构建给出明确错误。

### 阶段 B：官方 SDK 集成

已完成（构建接线）：

- `.gitignore` 忽略 `vendor/apple-musickit-android/`（受 Apple 许可约束，不入库）。
- `android/app/build.gradle.kts`：读取 `rhineAndroidAppleMusic`（由构建脚本经
  `--android-project-arg` 传入）；开关 ON 时收集该目录下 `*.aar` 并 `implementation(...)`，
  缺 `.aar` 时在配置阶段抛出明确错误；开关 OFF 时完全不引入。
- `scripts/build-flutter-android.cjs`：把 `RHINE_ENABLE_ANDROID_APPLE_MUSIC` 透传给 Gradle。
- `android/app/src/main/kotlin/rhine/music/database/AppleMusicBridge.kt`：改为通过反射调用
  Apple 官方 Android MusicKit SDK（`AuthenticationFactory` / `MediaPlayerControllerFactory`），
  无 `.aar` 时自动降级为未接入；提供状态 JSON、播放控制、队列与导入降级路径。
- `android/app/src/main/AndroidManifest.xml`：声明 `<queries><package android:name="com.apple.android.music" />`
  以满足 Android 11+ 包可见性（避免 SDK 误判 Apple Music 未安装），并声明
  `com.apple.android.sdk.authentication.SDKUriHandlerActivity`（Android 12+ 显式 `exported`）。
- `android/app/build.gradle.kts`：启用 `buildConfig`，从 Gradle 属性
  `-PrhineAppleMusicDeveloperToken=...` 或环境变量 `RHINE_APPLE_MUSIC_DEVELOPER_TOKEN` 注入
  `BuildConfig.APPLE_MUSIC_DEVELOPER_TOKEN`（默认空，不入库）。
- `AppleMusicBridge.kt`：新增 `beginAuthorization(activity, token)`、
  `handleAuthResult(activity, requestCode, data)` 与 `handleAuthIntent(activity, intent)`，
  通过反射调用 `AuthenticationFactory` 与 `handleTokenResult`；加载 `appleMusicSDK` 原生库，
  持久化 Music User Token，并使用 `CatalogPlaybackQueueItemProvider` + `prepare()` 播放。
- `MainActivity.kt`：覆写 `onActivityResult` 与 `onNewIntent` 转发授权结果。
- `AppleMusicBridge.login()`：`loginBegin` 在有 Developer Token 且上下文为 Activity 时发起
  `beginAuthorization`，返回 `{"authorizing":true}`。
- `MusicAccount.cpp`：`loginBegin` 返回 `authorizing` 时把 `loginPhase` 置为 `waiting`，
  不立即 `confirmLogin`；`MusicLibrary.cpp` 监听 `Host::mediaChanged`，授权完成后继续
  `confirmLogin`。

以下仍需实现：

1. 从 Apple Developer 下载 `MusicKitAuth` 与 `MediaPlayback` 的 `.aar`，放在仓库外或
   gitignored 的 `vendor/apple-musickit-android/`，通过 Gradle `implementation(files(...))` 引入。
2. 接入 Music User Token 刷新/失效处理（当前只做本地持久化与失效清理）。
3. 验证授权取消/失败路径与超时兜底（`loginPhase == "waiting"` 目前无超时）。
4. 完善 `MediaPlayerController` 的进度/回调同步、系统媒体通知、后台播放与音频焦点。
5. 配置 Apple Developer 侧媒体标识符、私钥、Token 服务与隐私合规文案。

### 阶段 C：业务与发行档接入

1. `ProviderRegistry`：Android 开启开关时注册 `apple` provider 与 `AppleMusic::descriptor()`。
2. `Host`：`/native/apple/<operation>` 路由复用现有 `AppleMusic::request` 与 `AppleResponseCache`。
3. `MusicPlayer`：复用现有 `RHINE_MUSICKIT` 播放分支（不把 Apple 曲目交给 Flick/FFmpeg）。
4. 发行档：放开 `appstore.cmake` 对 Android 的限制，或新增 Android 专用发行档；
   同步 `scripts/test-distribution.cjs` 与 `scripts/check-distribution.cjs` 断言。
5. 设置页 / 引导页：复用现有 Apple Music 授权与订阅检测 UI。

## 4. 风险与待确认

- `MusicKitAuth` 的登录流程依赖设备安装 Apple Music 应用；不满足时的降级路径需要产品决策。
- 官方 Android SDK 的 `MediaPlayerController.setVolume` 在部分版本缺失，音量需走系统流。
- Apple Developer Token 不能硬编码进客户端；需要一个受控的签发/刷新方案。
- `.aar` 受 Apple 许可约束，不能由第三方库转发，也不能提交到本仓库。
- Android 上 `RHINE_APP_STORE` 还会改变 `PlatformFeatures`（关闭插件市场、本地音乐等），
  接入时需决定是复用 appstore 档还是仅新增 Apple Music 能力。

## 5. 验证清单

- 默认（开关 OFF）Android 构建、`scripts/test-distribution.cjs`、`check-qt-project.py` 全绿。
- 开启开关后：登录/登出、订阅检测、目录搜索、资料库、播放/暂停/切歌/进度、
  后台播放与通知、无订阅降级、无 Apple Music 应用降级。
- 真机：Android 9+ arm64-v8a，至少一台已安装 Apple Music 与一台未安装设备。
