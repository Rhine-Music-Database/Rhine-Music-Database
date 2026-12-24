# Android media-kit 集成边界

Moriafly `media-kit` 是 LGPL-2.1-or-later 的独立 Android library，固定提交
`bcdcd1452cc1662ee57ff385fced21a2fb9c4ece`。本项目自有源码采用根目录
MIT + NO CLAUDE License (MITNC-1.0)；该组件保持子模块原样，不复制、不改写。

## 代码边界

```text
Flutter MediaKitPort
  → MethodChannel "rhine.music.database/media_kit"
  → Kotlin MediaKitChannel
  → MediaKitPlatformBridge.capabilities()
  → media-kit AudioSystem / MiPlayAudioSupport

MediaSessionHost.ensureStarted()
  → MediaKitPlatformBridge.tryStartService()
  → media-kit MediaKit

MediaPlaybackService
  → MediaKitServiceBridge
      ├─ MediaNotificationPost: 前台提升 / 通知更新 / 移除
      └─ WakeLockManager: 真实 playing 时持有 partial wake lock
```

除 `MediaKitBridge.kt` 与 `MediaPlaybackService.kt` 的适配器调用外，本项目代码不直接
引用 `com.moriafly.mediakit.*`。该边界用于缩小改动和依赖面，不代表 APK 中不存在
LGPL 组件；构建和发布须遵守 `NOTICE` 与
`third_party/media-kit/LICENSE`。

## 行为

- 服务启动改用 media-kit 的贪婪启动回退；仍由 `MediaSessionHost` 把受理结果映射为
  Flutter 的布尔结果。
- `MediaSessionHost` 继续拥有 MediaSession、音频焦点、耳机/蓝牙与动作串；media-kit
  不产生声音，也不替换 `BasicAudioChannel` 的 `MediaPlayer`。
- 前台通知保持现有产品语义：播放、暂停和待机都使用 `InForeground`。
- 播放状态变化同步到 `WakeLockManager`；暂停、停止、服务销毁和宿主关闭时释放。
- Flutter 只读取能力快照；探测失败返回不支持和 `null`，不产生平台异常。

## 验证时机

集成阶段不执行测试或构建。完成后统一执行 debug 签名构建，并至少检查：

- Gradle 能原样编译固定提交的 `media-kit-core`；
- APK 中有 `com.moriafly.mediakit.*` 和 `NOTICE`/LGPL 许可材料；
- `WAKE_LOCK` 权限、前台服务、通知更新和 Flutter capability 通道正常接线；
- 不出现第二个播放器或第二份媒体队列。
