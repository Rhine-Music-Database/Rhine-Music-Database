# 音源、播放与系统媒体链路

本文描述 merge 后 Android 与 Linux 两条实际运行路径。音源获取、插件分派与统一模型见 [插件系统](../插件系统.md) 和 [MusicBridge 插件 SDK](../../MusicBridge/plugins/sdk/README.md)；LiteMode 细节见 [Lite AudioLink 设计](../superpowers/specs/2026-12-05-lite-audiolink-design.md)。

## 1. 总览

| 模式 / 平台 | UI 与状态权威 | 音频权威 | 系统媒体控制 |
| --- | --- | --- | --- |
| Android 驻派模式 FullMode | 独立 Qt Activity / Qt Host | `MusicPlayer → AudioPlayer → QMediaPlayer`（Qt Multimedia Android 后端） | `AndroidMediaSession → RhineMediaService` |
| Linux 驻派模式 FullMode | Qt GUI + 独立 `RhinePlaybackService` | 播放服务内 `MusicPlayer → AudioPlayer → QMediaPlayer`（FFmpeg） | Qt `Platform` 的 MPRIS 服务 |
| Android 行动模式 LiteMode | Flutter `LiteApp` | Flick Rust/Oboe；USB DAC 走 `FlickUac2Backend` | `MediaSessionAdapter → MediaSessionHost → MediaPlaybackService` |
| Linux 行动模式 LiteMode | Flutter `LiteApp` | Flick Rust/CPAL | Flutter `LinuxMpris` |

`lib/basic/` 与 `MethodChannelBasicAudio` / `BasicAudioChannel` 路径仍保留在源码和回归测试中，用于既有内嵌宿主契约；当前生产入口不通过它播放 FullMode 或 LiteMode 音频。

## 2. 音源获取（各模式共用前段）

```text
当前来源 descriptor
    → ProviderGateway.playback(trackId, quality, alternative)
    → PluginGateway / 内置 Siren / 本地来源
    → MusicBridge Worker 或内置分派
    → HTTP(S) URL、content:// 或本地文件路径
```

- `quality` 为空时使用 descriptor 的 `quality.default`。
- 插件返回值从 `url`、`src`、`source` 归一为播放地址；插件不支持 `playback` 或返回空地址时显示真实失败，不伪造 URL。
- 第三方来源按 `manifest.operations.playback` 放行；内置 Siren 走 `MusicBridge/client/dispatch.mjs` 的 `native/siren/playback`。
- 登录凭据与账号作用域由 Host / Node Worker 管理，不进入 UI 页面或普通日志。

调用入口主要位于 `lib/provider/plugin_gateway.dart`、`lib/provider/provider_gateway.dart`、`Qt/src/MusicApi.cpp` 与 `MusicBridge/client/dispatch.mjs`。

## 3. 驻派模式（Qt FullMode）

### 3.1 播放与缓存

Qt 的权威对象是 `Host`、`MusicPlayer` 和 `AudioPlayer`。`AudioPlayer` 持有 `QMediaPlayer`，负责解码、音量、淡入淡出、输出策略、曲目过渡与错误分类。

```text
Qt MusicPlayer / PlaybackService
    → AudioPlayer
    → QMediaPlayer
    → 平台 Qt Multimedia 后端
```

- **Android：** 使用 Qt Multimedia 的 Android 后端（系统 `MediaPlayer`）。其 `setMedia` 不接受自定义 `QIODevice`，因此 Android 不启用 `HttpAudioStream` 预下载，直接把受限播放地址交给系统播放器流式播放，Range 与 seek 由系统处理。
- **Linux：** GUI 通过本地 IPC 将播放命令交给 `RhinePlaybackService`，服务持有权威队列、`AudioPlayer` 与播放缓存。默认使用 FFmpeg 媒体后端；远程音频可通过 `AudioCacheSession` / `AudioCacheDevice` 边下边播并原子落盘。
- **Android FullMode 不使用** Flutter 的 `BasicAudioChannel`、Flick 引擎、`QAudioSink` 或独立 FFmpeg。GPU 场景和 HUD 也不经过 Flutter PlatformView。

曲目失败分为来源解析失败、访问失败、解码/格式失败与输出设备失败；UI 消费结构化失败原因，不把任何错误伪装成播放中。

### 3.2 Android 系统媒体控件

```text
Host 播放状态
    → AndroidMediaSession（JNI）
    → RhineMediaService.java
    → MediaSession / MediaStyle 通知 / 音频焦点
```

- 通知栏和锁屏显示曲名、歌手、封面与控制按钮；`Host` 将封面缓存到应用私有路径后交给服务。
- 播放/暂停、上下曲、耳机与蓝牙按键经 JNI 回到 `Host::mediaAction`，与桌面快捷键和 iOS 遥控使用同一动作词汇。
- `AndroidMediaSession` 依据真实播放状态更新；耳机拔出或其他应用抢占焦点时回到既有暂停/恢复入口。
- `POST_NOTIFICATIONS` 在 Android 13+ 仅影响通知可见性，不阻断音频会话。

### 3.3 Linux 系统媒体控件

Qt `Platform` 注册 `org.mpris.MediaPlayer2.rhine`，支持播放、暂停、切歌、循环/随机、速率、`Seek`、`SetPosition`、`Stop`、`Raise` 与 `Quit`。MPRIS 属性只转发真实播放状态，不维护第二份播放器。

## 4. 行动模式（Flutter LiteMode）

### 4.1 Flick 音频链路

```text
Flutter LiteApp / 播放控制器
    → ProviderGateway.playback
    → LiteAudioLink
    → Flick Rust 音频 API
    → Android: Oboe / AAudio / UAC2
    → Linux: CPAL
```

- **Android：** `LiteFlickRuntime` 在 Lite 入口初始化 Rust/Oboe 引擎；`LiteFlickAudioPort` 接受本地与 HTTP 音源，`content://` 先经 `LiteAudioChannel` 暂存为本地文件。USB DAC 直传由 `FlickUac2Backend` 枚举、申请权限、声明接口并把 FD/接口 ID 交给 Rust 层。
- **Android 输出策略：** 系统托管（Oboe shared）、低延迟（AAudio）与 USB DAC 直传。格式策略、原生 DSD、bit-perfect、原始流、硬件音量与热插拔均由 UAC2 后端和设备能力决定；未验证或失败事务会回滚，不伪装成功。
- **Linux：** 通过 Flick Rust/CPAL 输出，不使用 Android USB 桥；UAC2 设备列表为空，硬件路由显示未连接，但软件 DSP 仍可应用。
- **DSP 顺序：** EQ/前置放大 → 压缩器 → 空间与时间 FX → 卷积 IR → 末端限制器 → 主音量/源级增益。AutoEQ 生成真实双二阶频段并清除手动图形增益；bit-perfect/原始流旁路软件 DSP。
- **人工淡入淡出：** 只用于人工暂停/继续，不用于切歌、首次起播或系统媒体命令；首尾重叠接口保留但当前不启用。

### 4.2 系统媒体控件

- **Android：** `BasicMediaSessionAdapter` 把真实曲目、封面路径、`playing/position/duration` 投给 `MediaSessionHost`。`MediaPlaybackService` 基于 media-kit 维护前台通知与播放期 `PARTIAL_WAKE_LOCK`；动作回到同一个 Lite 播放控制器。
- **Linux：** `LinuxMediaSessionPort` 注册 `org.mpris.MediaPlayer2.rhine`，支持播放、暂停、切歌、`Seek`、`Stop`、`Raise` 与 `Quit`。没有会话总线时退化为无系统媒体控件，不阻断播放。

### 4.3 听歌时长上报

`BasicPlaybackReporter` 读取 Lite 的真实 `BasicAudioState`：

- 真实播放累计 3 秒后发送一次 `start`；
- 开始后约每 30 秒发送 `progress`；
- 播放/暂停/缓冲/错误变化发送 `state`；
- 自然结束、切歌、切换来源、停止或销毁发送一次 `finish`。

暂停与缓冲不计入听歌时长。只有声明 `operations.playbackReport`、非本地来源、非试听且已登录的插件才会收到上报。网络或插件失败只结束本次上报，不改变播放状态，也不显示成播放失败。日志前缀为 `[playback-report]`，不记录账号、Cookie、token、完整曲目或签名 URL。

## 5. 保留的 Basic / 内嵌音频契约

`lib/basic/platform_playback.dart`、`android/app/src/main/kotlin/rhine/music/database/basic/BasicAudioChannel.kt` 与相关测试仍定义一套完整的内嵌播放契约：

- Dart 通过 MethodChannel `rhine.music.database/basic_audio` 发送 `prepare/play/pause/seekTo/setVolume/stop/dispose/getState`。
- Kotlin 是唯一 `android.media.MediaPlayer` 权威，经 EventChannel `rhine.music.database/basic_audio_state` 回报真实 `playing/buffering/completed/positionMs/durationMs/generation/error`，不做位置外推。
- Dart `generation` 丢弃旧跨语言命令与状态事件；Kotlin 内部 `epoch` 拦截旧 `MediaPlayer` 回调。新 Flutter engine 接管时客户端命名空间重新归零。
- prepare 完成前到达的 play/seek 暂存到 `onPrepared`；seek 在两端夹到 `[0, durationMs]`，未知时长时只夹下界。
- 页面销毁先调用 `dispose()`；Activity 进入后台不释放正在播放的实例。宿主完整销毁时同时卸载音频、媒体控制器和通知服务。

这套契约不得被新增页面绕过或复制出第二个播放器。即使当前生产入口已改走 Flick，修改 `lib/basic/` 或 `BasicAudioChannel.kt` 时仍必须维持上述不变量。

## 6. 验证入口

```sh
flutter test \
  test/lite/audio/lite_audio_link_test.dart \
  test/lite/audio/lite_flick_audio_port_test.dart \
  test/lite/audio/lite_flick_dsp_port_test.dart \
  test/basic/platform_playback_test.dart \
  test/basic/basic_media_146_test.dart \
  test/basic/playback_reporter_test.dart \
  test/platform/linux_mpris_test.dart \
  -r expanded

npm run build:flutter:android -- --debug
npm run build:flutter:linux -- --debug --no-pub
```

完整 Android 集成还需真机验证系统媒体控件、UAC2 权限/热插拔与后台唤醒锁；Linux 还需验证 PipeWire/PulseAudio/ALSA 实际设备、MPRIS 客户端状态与 GStreamer MV 链路。构建成功不能替代硬件音频验收。

## 7. 关键文件

| 路径 | 职责 |
| --- | --- |
| `Qt/src/AudioPlayer.cpp` / `Qt/src/MusicPlayer.cpp` | FullMode 解码、队列、过渡、输出策略与错误分类 |
| `Qt/src/PlaybackService.cpp` / `Qt/src/PlaybackConnection.cpp` | Linux 桌面播放服务与 IPC |
| `Qt/src/AndroidMediaSession.cpp` | Android FullMode JNI 媒体会话桥 |
| `Qt/android/src/rhine/music/database/RhineMediaService.java` | FullMode MediaSession、通知与音频焦点 |
| `lib/lite/audio/lite_audio_link.dart` | Lite 路由、配置、恢复与淡入淡出编排 |
| `lib/lite/audio/flick/*` | Flick 后端、DSP 端口与状态轮询 |
| `android/app/src/main/kotlin/rhine/music/database/lite/FlickUac2Backend.kt` | Android UAC2 枚举、权限、直传与硬件音量 |
| `lib/basic/playback_reporter.dart` | Lite 听歌生命周期上报 |
| `lib/basic/platform_playback.dart` | 保留的 Basic 音频契约与 Method/EventChannel 端口 |
