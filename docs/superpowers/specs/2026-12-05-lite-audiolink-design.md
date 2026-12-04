# Lite AudioLink 设计

## 目标
行动模式（LiteMode）获得独立音频链路与高级音频设置；完全模式（FullMode）不导入、不注册、不显示这些能力，继续使用默认 `MethodChannelBasicAudio`。

## 范围
- 三种音频引擎：`系统托管`、`低延迟`、`USB DAC`。
- EQ：总开关、前置放大、低/中/高音和图形均衡器；图示 EQ 使用 Android 设备原生频带。
- 动态：压缩器与限制器。
- FX：空间/时间控制与卷积脉冲响应接口；当前设备效果实现空间/宽度与混响相关参数，IR 加载接口预留。
- 扩展音量与防削波。
- 人工暂停/继续淡入淡出；切歌、起播、系统媒体命令不启用。收尾与开头重叠的接口保留，但不启用。
- USB 音频（UAC2）界面与后端：设备枚举、权限、连接状态、设备信息、音频格式、实验性、高级板块。
- 设置页新增“高级音频设置”，进入完整页面而非独立系统 Activity；页面保持在 Lite Flutter 导航内。

## 非目标
- 不复制 Flick 的 Rust/Oboe/UAC2 直传栈或 native 依赖。
- 不修改 Qt、FullMode 播放器、系统音量或公开播放契约。
- 不承诺物理 UAC2 设备实测；当前设备无 DAC，仅验证协议状态与错误路径。

## 架构
- `lib/lite/audio/lite_audio_models.dart`：不可变音频配置、UAC2 模型、状态与序列化。
- `lib/lite/audio/lite_audio_link.dart`：Lite AudioLink 控制器，保存设置，路由命令，应用 DSP，挂接 Android UAC2。
- `lib/lite/audio/lite_audio_ports.dart`: UAC2 与 DSP 平台端口抽象 + MethodChannel 实现。
- `lib/lite/audio/pages/lite_audio_settings_page.dart`: 高级音频设置页面，包含引擎、EQ、动态、FX、音量、防削波、淡入淡出和 UAC2 子页面入口。
- `lib/lite/audio/pages/lite_uac2_page.dart`: UAC2 设备/格式/实验性/高级界面。
- `lib/lite/audio/lite_audio_fade.dart`: 人工暂停/恢复淡入淡出。
- `lib/lite/audio/lite_audio_dsp.dart`: DSP 配置归一化与节流应用。
- `android/app/src/main/kotlin/rhine/music/database/lite/LiteAudioChannel.kt`: DSP、设备音量增益、UAC2 设备枚举与路由通道。
- FullMode `MainActivity` 与 Lite `ModeFlutterActivity` 注册保持独立；Lite 注册 LiteAudioChannel，Full 不注册。

## DSP 与设备效果
- 控制器在 `prepare`/`play` 命令后轮询/监听 `audioSessionId`，保证效果始终绑到当前会话。
- 效果按优先级重建：EQ（含前置放大/低中高/图示）、DynamicsProcessing、扩展音量增益、FX、防削波限制器。
- 防削波强制启用限制器，天花板 `0 dBFS`，释放时间与动态限制器共用；扩展音量与防削波组合时限制器最后处理。
- FX 参数映射：`balance`、`width`、`tempo/damp/filter/delay/size/mix/feedback` 保存并在支持的原生效果上尽力实现；不支持的参数保留为状态并暴露可用性说明。
- 卷积 IR 用 `bool enabled`、`String path`、`double mix` 预留接口；后端当前返回不支持。
- 淡入淡出用线性 gain ramp：
  - 手动暂停：fade-out 后 `pause`；
  - 手动继续：`play` 后 fade-in；
  - 切歌/起播/系统命令绕过 `AudioLinkController` 传输命令；
  - `CrossfadeConfig` 与 `fadeTrack(...)` 预留结尾/开头重叠，不调用。

## UAC2
- Android 系统可见 UAC2 路线：AudioDeviceInfo + USB 权限 + AudioDeviceInfo 路由。
- 输出设备列表只保留 `TYPE_USB_DEVICE`、`TYPE_USB_HEADSET`、`TYPE_USB_ACCESSORY`。
- 携带 vendor/product/manufacturer/product/serial/sampleRate/bitDepth/channels/volume/active。
- 路由优先尝试 `setPreferredDevice`；失败回退到 Android 路由，并如实暴露错误。
- 音频格式板块展示支持采样率/位深/声道；实验性板块开关 bit-perfect、原始流、高DSD 帮助；高级板块包含 buffer、timeout、自动恢复、特权/开发者诊断。
- 未接设备显示“未连接”，探测失败不伪造连接。

## 配置
键前缀 `lite-audio-*`，JSON 原子写入 shared preferences port；所有数值在控制器入口夹取。
