# LiteMode（行动模式）实施计划

> **状态：LiteMode 第四轮交互与性能观测复核完成。** Lite 页面统一接入下拉刷新，底栏点击回到对应分组首选项卡，发现页标签与资料库/搜索共用卡片样式；底栏目标态和 `PageView` 已提交页由独立状态机同步，消除同步回声与陈旧页面回写造成的乱跳和延迟。调试构建增加启动、构建、加载、封面与导航性能埋点。正式包名、Full/Qt 和设备数据未修改。

## 实施任务列表

| 步骤 | 状态 | 完成条件 |
| --- | --- | --- |
| 0. 双入口实验 | 完成 | 同一 debug APK、同一测试签名的 release APK 各自冷启了 Full 和 Lite，均确认对应 Flutter 界面及 Activity。 |
| 1. 模式持久化 | 完成 | Dart 端口、原生模式值解析和双宿主接线通过；设置只写模式值并提示完全退出后从图标冷启生效。 |
| 2. 启动门与 Lite Activity | 完成 | Gate 只复用现行模式决策，不复制 Qt Consent；正式包名 AOT/debug 冷启进入 Lite，运行时未构造 Full Activity。 |
| 3. Lite 入口与导航 | 完成 | 独立 Flutter root/Activity；内容标签组固定，组内分页跟手并松手吸附，只有首尾标签越界时切换外层主页面。 |
| 4. 资料库 | 完成 | 按 provider `columns/sourceOrder` 生成页面；Siren 顺序为喜欢、我的歌单、全部歌曲、全部专辑、搜索结果，真机已显示“全部专辑 / INDEX 305”。Android 不提供 `local` provider 入口。 |
| 5. 发现 | 完成 | 内置 Siren 显示真实空态；fake descriptor 覆盖短/长标签、固定标签组、横滚、内容分页、自动续页和位置保持，真机热重载确认可用 provider 标签。 |
| 6. 搜索 | 完成 | 分类标签固定，独立表单/结果/空态/错误/IME 通过；提交留页、资料库同步、远端续页和刷新竞态通过，真机验证右滑从搜索回资料库结果栏。 |
| 7. 设置、账号与插件 | 完成 | 使用 Lite 终端卡片、值框、分段标签和自定义弹窗；“我的”、插件列表与插件详情均为设置二级页，固定返回栏和系统返回共用同一栈。 |
| 8. 播放条与播放页 | 完成 | 播放条与队列保留；Lite MV 使用持续维护的 Flutter `video_player`（BSD-3-Clause，Android 走 ExoPlayer），无关联 MV 显示真实空态，Full 播放链路不变。 |
| 9. 两套设置切换与 Launcher | 完成 | 模式设置 Widget 测试通过；正式包名仅保留门 Launcher，当前设备冷启 Lite 且最近任务未保留 Full；修改包名和清数据未用于验收。 |
| 10. 启动与页面回归 | 完成本轮目标 | `test/lite` 34/34、共享控制器/provider/设置 43/43、插件离线 31/31、ESLint、冻结契约与差异检查通过。范围静态分析仅有 5 条基线告警；仓库全量与历史失败边界见验证记录。 |
| 11. 记录与竖屏实机验收 | 完成 | `rhine.music.database` debug APK 原位覆盖并保留数据，已执行真实 Flutter 热重载；竖屏覆盖 provider 内容、封面、二级导航、缩放、固定标签、跨组手势和长值布局。历史 `.liteqa`/`.litecheck` 只作入口探针，不计入正式应用验收。 |

### 用户复核第二批（2026-12-02）

本轮只在 Lite 生效。Flutter 源码修改以真实热重载、Widget/单元测试和竖屏设备复核验证；Full/Qt 页面和既有 MV 播放链路保持不变，正式 package/applicationId 仍为 `rhine.music.database`。

| 状态 | 任务 | 完成边界 |
| --- | --- | --- |
| 完成 | 解除列表条目的界面加载上限 | 资料库远端红心、收藏专辑、远端搜索和发现列表滚动到末尾时自动续页，直到数据源明确没有更多；不把固定的 `100/30` 条作为界面终点。Widget/单元测试覆盖 250 条红心、230 张收藏专辑、40 条搜索与刷新竞态；真机 Netease 红心显示 `INDEX / 954`，收藏专辑和 Siren 305 张专辑可继续加载。 |
| 完成 | 补齐所有二级页返回入口 | 我的、插件列表和插件详情等非顶层页面都有固定可见返回栏，系统返回执行同一栈语义；设备热重载已验证。 |
| 完成 | 插件与“我的”改为设置二级页 | 删除它们作为主页面序列中的相邻页；从设置点击后打开独立详情层，返回时恢复设置滚动位置。 |
| 完成 | 同页标签固定 | 资料库、发现和搜索分类的标签组固定在内容 viewport 之外；内容切换时标签位置、宽度和选中基准不随手势平移。 |
| 完成 | 隐藏不可操作项的方向箭头 | 软件更新等纯展示设置只显示值，不画右箭头；只有存在真实点击动作的行显示跳转反馈。 |
| 完成 | 修正平台能力与页面内容 | 页面列严格来自当前 provider descriptor；Siren 保留“全部歌曲/全部专辑”，不把收藏页冒充其能力。网易云 `mv=true` 时不再误显示“当前来源不支持关联 MV”，无关联 MV 显示“此歌曲没有关联 MV”。 |
| 完成 | 统一 Lite 终端控件和页面网格 | 标签使用整宽卡片式单元、底边 amber 高亮；按钮、输入框、筛选器、设置值和弹窗共用同一终端边框、间距和交互反馈。 |
| 完成 | 修复封面加载 | 歌曲封面缓存失败时回退到网络/data URI 并保留占位；所有歌单行读取各自真实 `cover`。设备上 Netease 歌曲、收藏歌单及 Siren 封面均已复核。 |
| 完成 | 增加 Lite 界面缩放 | 设置页提供 50%–300%、25% 步进的全局显示缩放；缩放覆盖主页面、弹窗和二级页，并把值持久化到 Lite 专用偏好键。设备验证 50%、100%、150%、300%，150% 冷启后恢复。 |
| 完成 | 第二批复核与回归 | `test/lite` 34/34、共享控制器/provider/设置 43/43、插件离线 31/31、ESLint、冻结契约和 `git diff --check` 通过；范围静态分析只有 5 个基线告警。debug APK 原位安装后真实 `Reloaded 1 of 2681 libraries`，竖屏 provider 与交互复核完成。 |

本次执行按用户确认和后续纠正实施。当前目标是 Flutter Android，不沿用 Qt Consent、地区探测、本地音乐或其他 Qt 专属假设。Lite 必须读取 `CapabilityMatrix.defaultAndroid`：`localMusic=false` 时不能列出或打开 `local` provider。启动门只读模式：缺失时询问，损坏时重试/退出。模式使用独立原生存储 `rhine_mode`，唯一键为 `mode`。设置显示完全退出后从桌面图标冷启生效的提示，当前会话及最近任务保留原模式。Android 12+ 系统 splash 可随系统出现。播放条曲目区打开当前曲目详情，独立队列键打开队列。搜索提交留在搜索主页并更新资料库搜索结果。发现标签范围内的横拖仅滚动标签。资料库页面与能力完全由 descriptor 决定。Lite MV 使用成熟播放器插件，Full 不变。设备竖屏验收使用 APK 的实际运行时 provider。双入口由独立构建入口表保留，两套运行时 UI 不互相依赖。

---

## 范围与非目标

### 目标

- 缺少模式键时，在启动 Flutter 或显示应用启动动画前询问“完全模式”或“行动模式”；新安装、升级和清数据统一按键是否存在判断，不改动已有偏好或资料库数据。写入所选值后才进入对应 Activity；已保存有效值时直接进入所选模式。
- 保持完全模式现有启动及视觉状态；完全模式继续加载当前 `main` / `BasicApp`，完全模式设置中也能用同一模式值切换。
- 行动模式不显示应用自有启动动画；加载独立 Dart 入口及全 Flutter 界面，运行时不加载或实例化完全模式 Activity，不创建 Qt 3D PlatformView。
- 行动模式的所有页面、导航、设置和播放器交互由 `lib/lite/**` 独立实现。允许同一 `applicationId` 内存取同一持久化数据、账户状态、资料库、播放列表和插件状态。
- Flutter 页面按用户规格采用品牌栏、底部四项导航、播放条和安全区内边距；实施验收只测竖屏。

首次选择界面原样展示用户指定的两项说明：完全模式“和其他平台接近的界面样式和性能开销；不建议 GPU 性能低于 Snapdragon 8 Gen 5 的设备选择。”行动模式“更多动画和新功能，性能更好，但是没有 3D 功能。”本计划不额外增加 GPU 检测或自动阻止选择。

### 非目标

- 不测试横屏，不为横屏单独做布局，也不增加屏幕方向锁定。
- 不重构或一次性搬移完整的 `BasicApp`、`BasicController`、HUD、Qt 或插件树；不改造第三方来源契约或伪造塞壬唱片发现数据。
- 不把完全模式代码从 APK 物理删除；隔离目标是行动模式的运行时启动栈与 Activity 实例。
- 不扩展桌面、iOS 或新的发布 flavor。保持 Android 9（API 28）及以上、仅 `arm64-v8a`，继续走仓库正式 APK 构建脚本。范围以本计划列出的功能为限，不因模式选择文案额外新增功能或依赖。

## 只读侦察记录

- 侦察基线为 `feat/litemode` 上的 `45cd22a14`，未找到既有 LiteMode 计划。
- `android/app/build.gradle.kts` 的 `applicationId` 和 `namespace` 均为 `rhine.music.database`。`android/app/src/main/AndroidManifest.xml` 中 `.MainActivity` 持有 `MAIN/LAUNCHER`；当前完全模式宿主为 `android/app/src/main/kotlin/rhine/music/database/MainActivity.kt`。
- [`lib/main.dart`](../../lib/main.dart) 调用 `runApp`，用诊断 SDK Widget 包装 `BasicApp`。`lib/basic/basic_app.dart` 和 `lib/basic/basic_startup_view.dart` 负责现有 Flutter boot 流程：`startup-animation` 已设为开启或从未配置时可显示应用动画。
- Flutter 应用源清单与已有本地 debug/release 合并清单均以 `rhine.music.database.MainActivity` 为 Launcher，未包含 Qt `ConsentActivity`。`lib/app/consent_gate.dart` 和 `lib/ui/pages/consent_page.dart` 没有接入当前 Flutter 入口；用户已明确 Flutter 启动没有同意弹窗。因此模式 Gate 不再复制 Qt 地区探测或 Bugly 许可链。
- `MainActivity.configureFlutterEngine` 安装媒体会话、MediaKit、Android 音频、设置、插件桥接和 Qt 场景 PlatformView。行动 Activity 必须逐项选择 Lite 页面实际需要的非 3D 能力，并避免安装 Qt 场景工厂。
- `lib/basic/basic_settings_store.dart` 和 `lib/basic/basic_settings_runtime.dart` 提供设置入口与运行时；Dart 有 `SharedPreferencesBasicSettingsPort`，原生 `porting/BasicSettingsChannel.kt` 有 `rhine_basic_settings` SharedPreferences。现有 `panel/` 键空间有冻结契约，不能假定不同端口是同一文件或直接往白名单加键，详见 TODO-02。
- 正式发布脚本 `scripts/build-flutter-android.cjs` 当前只构建默认 `lib/main.dart` target。本地 Flutter 3.47.8 Android embedding 提供 Activity 选择 Dart function/library URI 的 API，但尚无单一 release APK 保留、可启动两个独立 Dart root 的构建证据，详见 TODO-08。
- 现有竖屏底栏枚举顺序是资料库、发现、搜索、设置，Lite 要求交换搜索与发现。页面排版分别见 `lib/hud/portrait/portrait_layout.dart`、`portrait_pages_library.dart`、`portrait_discover_page.dart`、`portrait_pages_search_kinds.dart` 和 `lib/basic/basic_settings_portrait.dart`；这些是完全模式渲染代码，只作规格参照，Lite 禁止导入。
- 完全模式启动和渲染位于很大的 `lib/basic/basic_app.dart` / `basic_hud.dart`，包含 Qt 场景、HUD 命令流、事件处理和控制器装配，不能仅给 `BasicApp` 加模式分支来假称 Activity 层已隔离。`lib/basic/siren_controller.dart`、`lib/domain/**`、`lib/data/**`、`lib/provider/**`、`lib/plugin/**` 含可评估共享的无页面行为；须按依赖逐项核查，不因路径名自动认定可共享。
- 竖屏 `portrait_layout.dart` 的播放条封面/曲名区派发 `player:detail`，在 `BasicApp` 打开当前曲目详情且不打断播放；独立队列键派发 `player:open`，进入 `portrait_pages_queue.dart` 对应的队列页。产品所说的“播放页面”具体指哪一页，详见 TODO-05。
- `MainActivity.onDestroy` 调用的 `BasicAudioChannel.uninstall()` 无 Activity 归属参数，会拆通道、释放真实播放器并关闭媒体会话；不能从前台媒体服务的存在推断换宿主时可无缝续播。现行职责与关闭行为见 [Android 音频链路](../audio/service-chain.md)，模式切换按 TODO-03 验证。
- 竖屏插件 UI 位于 `lib/basic/basic_plugins_portrait.dart`；插件列表与安装生命周期有 `lib/plugin/plugin_manager.dart` 及原生插件桥接作为底层入口，Lite 参照 UI、共用数据与事务。
- 字体文件在 `Assets/fonts/` 并已由 `pubspec.yaml` 的 `flutter.assets` 声明；Flutter `fonts:` 当前未声明 family，完全模式通过 `BasicHudResources` 动态注册 `RhineMiSans` 与符号字体。颜色有部分 token 嵌在 HUD/绘制代码中。必须隔离页面的完整 Lite 界面需要单独确定如何共用纯 token 与字体加载，不直接导入 HUD 资源/绘制器。
- `MusicBridge/plugins/descriptors/siren.json` 是内置塞壬唱片 provider 描述符。Gradle 未声明 `productFlavors`，未找到塞壬构建 flavor；该 provider 无登录账号、无发现页及标签。资料库必须按 descriptor 显示“喜欢的歌曲 / 我的歌单 / 全部歌曲 / 全部专辑 / 搜索结果”，不能把其他 provider 的收藏列套到 Siren。
- 本轮最后一次 `adb devices -l` 枚举到 USB 真机 `526f6b6d`；`adb shell getprop` 确认为 OPPO `OPD2511`、Android 16 / API 36、`arm64-v8a`，与[历史真机记录](../flutter-migration/evidence/device-2026-11-09.md)一致。只读取了设备属性；实施时重新确认连接及数据保留要求，塞壬“渠道”配置和发现标签用例的数据来源见 TODO-07。

以上结论只描述本次读取的仓库源码、构建产物和设备枚举；Qt 的 Consent/地区探测不是 Flutter 当前启动路径。

## 启动门、Activity 与持久化

### 启动流程与职责

启动职责如下。Flutter 当前没有启动同意门，模式选择是原生 Gate 的唯一交互：

```text
Android Launcher / 媒体通知启动
  -> ModeGateActivity（原生读取模式/首次选择，不启动 Flutter）
     -> 模式有效或首次保存成功后，显式启动一个目标并 finish 门
        -> rhine.music.database.MainActivity（完全模式：只创建现有 Flutter `main` / BasicApp）
        -> rhine.music.database.lite.MainActivity（Lite：只创建 Lite Dart 入口）
```

- **ModeGateActivity**：轻量原生路由门，是应用唯一带有 `MAIN/LAUNCHER` 的导出 Activity。不启动 FlutterEngine、不创建 `BasicApp` 或 Qt 场景，也不复制 Qt Consent/Bugly 流程。**只有 mode key 缺失时**才展示双模式选择 UI 和完整描述，写入成功后再路由。key 存在但值无效/损坏时不再次自动弹出选择，只提供重试和退出。读取/写入失败不得静默进入完全模式或误报保存成功。
- **完全模式 Activity (`rhine.music.database.MainActivity`)**：保留现有实现及完全模式功能，清单不设为 launcher 且不导出；只由门的显式 Full `ComponentName` 启动，不作为 Lite 的 fallback。
- **Lite Activity (`rhine.music.database.lite.MainActivity`)**：由 `android/app/src/main/kotlin/rhine/music/database/lite/MainActivity.kt` 中的 `MainActivity` 类提供，注册独立组件名并由门明确启动。门按持久化 mode 选择字符串形式的显式 `ComponentName`，Lite 分支只指定 Lite 组件，不直接引用、反射或实例化完全模式 Activity 类。Lite 宿主继承 FlutterActivity 或仓库确认的等效独立 Flutter 宿主，只选择 Lite Dart 入口；按 Lite 需要安装共享音频/媒体会话/设置/插件通道。不得安装 `QtSceneViewFactory`/`QtSceneChannel`，也不得调用完全模式 Activity 的实例或单例。
- **Lite Flutter 入口**：创建 `lib/lite/main.dart` 中 Lite root/`LiteApp`，按应用当前所需的 Flutter binding、日志/崩溃报告与字体规则启动 Lite；不得 import `lib/main.dart`、`BasicApp`、完全模式 HUD、启动页、Qt 场景或任何完全模式页面。
- **两种 Flutter Activity 都不执行模式判断**：避免构造完全模式 Flutter engine 后才决定改道；模式读取与选择在两种 Activity 之前结束。Activity 清单仍物理打包两种实现，不以 package visibility/动态反射作为隔离。
- **启动来源及任务栈**：从桌面图标冷启先走门。当前 `MediaPlaybackService` 通过 `getLaunchIntentForPackage` 为媒体通知生成 PendingIntent；验证它也解析到门，从通知冷启时按保存模式路由。变更前核对现有 `singleTop` / `taskAffinity`、设置变更后的旧任务、进程被系统回收后从最近任务恢复等情形（TODO-03）。若某种恢复被定义为新启动，退出旧模式时须清理会绕过门的旧任务，不能等旧 Activity 创建后再重定向。进入 Lite 后任务栈不能保留完全模式 Activity。重复点桌面图标或通知不创建重复引擎、控制器或播放器，音频及会话的恢复行为列入回归。

### Lite 启动的组件隔离验证

- `ModeGateActivity` 和 Lite Activity 不将 Full Activity 当作 Kotlin/Java 类型 import 或 `Class`/intent 常量，也不使用 `Class.forName`、反射、full singleton 或 `FlutterEngineCache` 去探测 Full；组件路由由门持有的完整名称字符串创建 Lite `ComponentName`，Full 名字只在 Full 选择分支使用。Lite host 直接指定 Lite Dart library/function 并独立装配其所需通道。
- Manifest / APK 必须仍包含 Full Activity（非本阶段目标）；运行时隔离要求是 Lite 启动不请求加载、创建或显示 Full Activity。源码/Dex 引用扫描验证没有从 Gate/Lite 指向 Full class；instrumented cold launch 注册 Activity lifecycle callbacks 记录被 create 的 Activity；ADB `activities` 与 `recents` 记录启动门完成之后的任务栈；debug class-load trace（可用 JVMTI/Class Prepare 或 Android Studio class loading profiling 时）覆盖 Full Activity 类未被解析的证据。栈和生命周期回调验证“未实例化”，不单独声称它们证明“从未加载类”。若现场工具不能可靠取得类加载证据，保留该方法限制并结合静态引用隔离及实际栈证据报告，不伪造结果。

### 同一 APK 中的两个 Flutter 入口

- 仓库正式脚本 `scripts/build-flutter-android.cjs` 当前没有传 `--target`，因此只按 Flutter 默认 `lib/main.dart` 构建。只新增 Lite Dart 文件和 Android Activity，不能据此认定 Lite AOT Dart 入口已进入该 APK。
- 仓库锁定的 Flutter 3.47.8 Android embedding 暴露 `FlutterActivity.getDartEntrypointFunctionName()` 与 `getDartEntrypointLibraryUri()`，可由 Activity 指定函数名及 library URI；但这些 API 本身不保证 Flutter release/AOT target 包含第二个入口。**单一可安装应用 APK 必须同时包含 Full 和 Lite，并可分别调用两套 Dart 入口**；建立这一构建事实是 Android 分流实施的前置门 (TODO-08)。
- 用户确认后可在临时隔离环境验证：由独立于两模式的 Android 构建入口表引用两个 Dart root，配合已核对的入口保留标记和 library URI；Full 仍进入既有 `lib/main.dart` / `BasicApp`，Lite 进入 `lib/lite/main.dart` 的最小可辨识首帧。这个方案是候选；两个页面依赖图都不得导入另一模式 UI，构建层能否同时引用两种入口由 TODO-08 确认。
- 使用正式构建脚本验证 debug 和 release。每种构建以**同一个 APK**分别冷启两个入口，记录 APK 哈希、applicationId、版本、签名证书指纹和实际 Dart 首帧。仅两个不同 APK 各自可启动、debug JIT 能运行，或能在清单中写出 metadata 均不能证明 release/AOT 双入口可用；缺少可安装的 release 产物或验证失败时，保留阻塞记录，不接入生产分流，也不改成互斥 flavors。

### 启动动画与 3D

- Lite `LiteApp` 不包含 boot 页面、`BasicStartupView`、启动幕布或完全模式用于 Flutter 的启动偏好回放；Android Native launch theme 只用于 system/Activity 初始化，不能加一段自有动画冒充 Lite 无启动动画。
- 完全模式现有启动行为保持原状，不把旧 startup 值自动迁移/重写为 Lite 值，也不改变其动画偏好效果。
- Lite 页面路由中不注册、不实例化 `rhine/qt_scene` PlatformView，不创建 `QtSceneViewFactory`、QQuickView、场景/3D 查看器或依赖这些视图的完整模式 shell。构建产物仍可包含 Qt/完全模式类库。
- Android 12（API 31）起系统 splash 可能在自家 Activity 之前呈现。是否能消除系统表现不是 app Activity 可承诺的行为。不得为声称“无应用启动动画”而禁用系统窗口或牺牲启动稳定性；按 TODO-04 用 cold-start screen recording / 快速帧采集验证，并接受系统 splash 的边界。

### 模式选择和共同持久化

- 完全模式 ID 和 Lite ID 均为可解析的稳定枚举；key 缺失是唯一首次选择状态。未知/损坏 ID 不触发启动选择，不任意回退到可能意外实例化 Qt 的 full Activity；按 TODO-02 确定可恢复的错误流程。
- Gate、行动模式设置和完全模式设置必须调用同一 `LiteModeStore` 持久化字段，写后确认结果；不得 UI 另存第二份 mode mirror 或根据用户所在 Activity 推断模式。
- 建议先为 mode key 单独建立最小的明确原生读写端口，连接 Gate 与两个 Flutter settings surface；明确后端和键名前须解决 TODO-02（Flutter `SharedPreferences` 键、BasicSettingsChannel 文件和冻结的 `panel/*` 并非目前可证明的同一文件/白名单）。新增 mode 设置不得未经契约审查就改 `settings-platform.md` 中冻结列表。
- 建议切换已运行的模式时先写同一字段，当前 Activity 继续运行并提示变更将在下次启动后生效。这样不会在 Lite Activity 内再构造 Full Activity，也不会在完整模式会话里保留第二套 UI 栈；设置如何提示、从 Android 最近任务恢复算不算“下次启动”或是否要退出后冷启，须先确认 TODO-03。
- 首次选取写入失败必须能重试；已选模式写入失败要清楚告知且保持原值。读回与物理存储在恢复首帧前一致，测试覆盖 force-stop/冷启和数据重置路径。

## Flutter 隔离、目录和共享边界

### 拟议目录

```text
android/app/src/main/AndroidManifest.xml                    # Gate 为 launcher；注册独立 Lite Activity
android/app/src/main/kotlin/rhine/music/database/
  ModeGateActivity.kt                                       # 原生启动门及首次选择 UI
  LiteModeStore.kt                                          # Gate / channel 的唯一 mode key 读写
  lite/MainActivity.kt                                      # rhine.music.database.lite.MainActivity；Lite-only 通道装配
lib/lite/main.dart                                          # lite Dart entrypoint 和 Lite MaterialApp
lib/lite/app/lite_app.dart                                  # 生命周期、共享服务装配、路由状态
lib/lite/navigation/lite_navigation.dart                    # 全局页序列、底栏状态与手势仲裁
lib/lite/pages/lite_library_page.dart                       # 五个资料库横向子页
lib/lite/pages/lite_search_page.dart                        # 搜索页与当前逻辑/结果展示
lib/lite/pages/lite_discover_page.dart                      # 发现板块分页、可滚动标签条与遮罩
lib/lite/pages/lite_settings_page.dart                      # Lite 保留设置项及模式切换
lib/lite/pages/lite_account_page.dart                       # “我的”账号信息
lib/lite/pages/lite_plugins_page.dart                       # 插件列表与详情的独立 UI
lib/lite/pages/lite_player_page.dart                        # 待 TODO-05 确认的全屏播放体验
lib/lite/widgets/lite_bottom_navigation.dart                # Lite 四项底栏
lib/lite/widgets/lite_player_bar.dart                       # Lite 播放条
lib/lite/widgets/lite_song_row.dart                         # 独立封面、标题、艺人/专辑、菜单行
lib/lite/core/                                               # Lite 装配适配器；只封装现有领域服务，不存 Full UI
lib/core/mode/                                               # 经 TODO-02 核准的共享模式类型/持久化 facade
lib/core/theme/                                              # 经 token 对照后仅抽纯颜色/字体 token
```

上述为职责清单，不代表当前仓库已有这些类型或渠道；须按每个实现步骤确认类、Channel、`FlutterActivity` 版本和初始化生命周期，再写代码。不得使用假造 API 让计划看似已有实现。

### 可以共享的实现类别

- `lib/domain/**` 的无 Widget 业务模型、播放队列/状态、搜索、账号控制和数据同步；只有在确认 Lite 生产装配可独立创建和 dispose 后才连接。
- `lib/data/**` 既有存储端口、collections、用户歌单、历史、设置及播放数据；Lite 与完全模式以相同 app uid/Android 私有数据目录访问，并验证读/写后重启可恢复。
- `lib/provider/**` 描述符、来源能力、provider/gateway；`lib/plugin/**` 插件 registry/manager 和已安装、启用数据，以及其已有安装事务与访问规则。
- `lib/basic/siren_controller.dart`、`basic_models.dart`、`platform_playback.dart` 等实际无页面依赖的底层代码可逐个经依赖方向检查后复用，暂留原处也可。只有拆除一条明确的 UI→domain 反向依赖确有必要时，才按单一功能迁入 `lib/core/**` 或现有 `lib/domain/**`。
- `Assets/fonts/**` 字体文件及 `misans-glyphs.json` 等纯数据按已有 asset 声明共用。若 Lite 需动态注册字族，抽出字体名/asset 常量和无 Widget 的注册逻辑；不得 import `BasicHudResources` 或整份 HUD 模块来间接加载。
- 只有纯 Dart 值对象和颜色/字体设计 token 可共同拥有。当前嵌在绘图逻辑里的值必须先显式识别与逐项比对，不能把 painter 或完整模式 Widget 重命名为“token”。

### 禁止共享的活动层

- `lib/lite/**` 不能 import `lib/basic/basic_app.dart`、`basic_hud.dart`、`basic_startup_view.dart`、`basic_settings_portrait.dart`、`basic_plugins_portrait.dart`，不能 import/嵌入 `lib/hud/portrait/**`、`lib/hud/pages/**` 或其他完整模式页面/Widget/绘制实现。
- Lite 不复用完全模式 HUD canvas/painter、导航、手势/滚动容器、设置页/插件详情/账号 Widget、Qt viewer/场景占位、启动动画；Lite 的每个 UI 即使外观和逻辑相同，也单独实现 Flutter Widget。
- 完全模式 (`lib/main.dart`、`MainActivity`、现有完整模式 Flutter/Qt UI) 不 import `lib/lite/**` 页面、root、shell、导航或 Activity。
- 两边只在明确列出的服务和资源接口相交；不在完全模式页面内按 `mode` 分支复用 UI。静态检查两边的直接和传递 `import` / `export`，包括 core 是否反向引入任一模式页面；共用构建入口是否允许引用两个 root 单独按 TODO-08 确认。Activity 栈用设备验收。
- 对照 [HUD 协议](../flutter-migration/contracts/hud-protocol.md)、[布局](../flutter-migration/contracts/layout.md)、[文字与颜色](../flutter-migration/contracts/text-color.md)、[存储](../flutter-migration/contracts/storage.md)及[插件系统](../插件系统.md)核对回归边界；Lite 用 Flutter 实现自己的布局和手势，不改完全模式命令流、平台通道、诊断或缓存路径。

### 双向注释规则

- 对每个真实的共享模型/存储/播放器/service，以及每组语义保持对应的完全模式与 Lite 页面，在两侧代码顶端或对应类声明处分别加入相互指名的短注释，说明所有权/行为的另一侧路径。
- Lite 文件逐个指向当前完全模式 counterpart；完全模式文件逐个指向 Lite counterpart；共享 core 文件同时列出两套 consumer。改任一侧时检查另一侧规格、主题和交互，并在提交/评审记录中写明“保持一致 / 有意分叉及原因”。
- 不用一个入口总注释代替逐组关联标记；注释只是审阅提醒，不构成 UI 解耦或边界许可，import 禁止规则依然生效。

## 导航、页面与手势

### 主页面序列和手势仲裁提案

用户明确给出了底栏顺序、`搜索结果 --左滑--> 搜索 --左滑--> 发现` 与发现内部左右切板。其余顺序以下为提案，由 TODO-06 确认。统一约定：手指**左滑前往序列的下一页**，手指**右滑返回上一页**；整个序列无环回。

```text
主 PageView（左滑前进、右滑后退）：
  资料库 / descriptor.sourceOrder[0]
  -> ... -> 资料库 / descriptor.sourceOrder[n]
  -> 搜索主页
  -> 发现 / 板块 1 -> ... -> 发现 / 板块 N（无板块时保留一个发现空态页）
  -> 设置主页 -> 设置 / 我的（账号信息） -> 设置 / 插件管理

对象详情（经现有业务动作打开，不改变上面的主序列）：
  设置 / 插件管理列表项 -> 所选插件详情
  Lite 播放条曲目区 -> 当前曲目详情或 TODO-05 确认的全屏播放页
  Lite 播放条队列键 -> 播放队列
  资料库、发现、搜索结果中的真实媒体条目 -> 对应歌曲/歌单/专辑详情
```

- 所有页面使用同一个横向导航协调器。`资料库 / 搜索结果` 左滑进搜索主页，搜索主页左滑进发现首板块（塞壬为发现空态）；发现各板块连续分页，首板块右滑回搜索，末板块左滑进设置。账号和插件列表归设置组，既可横滑到达，也保留设置内的点击入口。
- 详情路由记录打开它的主页面和对象 ID。暂定右滑或系统返回关闭当前详情，回到上一层详情或来源页；左滑关闭详情分支，前往来源页在主序列中的下一页，没有下一页则只显示边界阻尼。点底栏关闭详情分支并跳到对应主页面。以此保证回到“搜索结果”页后左滑仍直接到搜索主页。详情是否应支持其他横滑行为、是否延续主布局的播放条与底栏，见 TODO-06。
- 底栏始终位于主布局底部，顺序固定为 **资料库、搜索、发现、设置**；点击分别直达红心歌曲、搜索主页、上次选中或首个发现板块、设置主页。高亮随横滑更新；离开页面后保留查询、筛选和列表滚动位置。
- 一个手势最多翻一页；资料库、搜索和发现板块共用一个标准 `PageView`，中间页面跟手滑动并在松手后吸附到相邻页，不在拖动阈值处提前跳页。从标签条区域开始的横拖只滚动标签，点标签可直达对应页。
- 垂直列表优先处理纵拖；发现标签条、播放进度拖杆和文本选择先处理各自区域内的手势，Android 系统边缘返回不拦截。按起手区域、拖动方向和移动阈值仲裁，认领后不在拖动中途转交；底栏点击直接跳页。
- 主序列首/末端使用 `BouncingScrollPhysics` 提供 Flutter 阻尼；所有垂直列表到顶/到底时只停止滚动，统一关闭 Android glow/stretch。
- 搜索 keyboard/IME 显示时横滑优先作用于搜索内容或收键盘，不能在输入法提交、选择文字或横向输入时越过搜索 root；系统返回先收起 IME，再恢复页面路由，须沿用 Lite Activity 独立确认后的返回语义。

### 全局外观

- 全 Lite 文字使用 RhineMiSans 字族、现有字重和字形/符号资源，与完全模式一致。使用完整 Flutter Widget 实现，不用 Qt painter、HUD canvas、画面贴图或任何移植兼容层。
- 所有主页面左上角保持 **RHINE LAB / MUSIC ARCHIVE / 音乐资料库**，右上角 **AUDIO TERMINAL / RL-004**；品牌栏在主 tab 切换时位置、大小及字样不变。保留现有颜色 token/亮暗设定；实际 token 对照见共享边界。
- Lite 底栏字型、色值、分隔/选中指示、各单元尺寸及层级与当前竖屏完全模式一致，四项按规定新顺序独立 Flutter 绘制；触控范围不得随当前标签文字改变。
- 垂直堆叠顺序为页面内容、条件播放条、底栏；内容 viewport 在 footer 顶边结束，另考虑系统 gesture inset。将 footer/play-bar 所占空间只扣减一次，不能双重添加 padding。屏幕内所有滚动、文本、空态和最后一条记录都必须在安全内容带可见。

### 资料库

- 页面/标签严格按当前 descriptor 的 `sourceOrder` 排列，名称取 `columns`。Siren 为 **喜欢的歌曲 → 我的歌单 → 全部歌曲 → 全部专辑 → 搜索结果**；其他 provider 可有收藏歌单/收藏专辑等不同列。不能硬编码 Siren 顺序或把空列伪装成其他能力。
- 各 lane 共用 Lite 自己实现的横向切换器和统一列表样式。歌曲行显示封面、标题、副标题 `艺术家 - 专辑名` 和右侧菜单；非歌曲页只展示该类型确实存在的副标题，不能捏造艺人/专辑或封面数据。列表状态按 lane 独立记忆。
- 页头移除横向标签下方的当前 lane 大字标题，保留品牌与标签。标题控件尺寸、长歌名显示、封面缺省与菜单入口纳入 Widget tests。
- 五个顶层 lane 都是水平页；内容纵向拖动滚行；左滑进入下一 lane，右滑回前一 lane；红心 lane 是序列首项，向右拖显示高阻尼边界，不显示系统提示。资料库末页向左进入搜索主页。

### 发现

- 沿用当前 provider/descriptor 与完整模式相同的数据真值和加载/空态语义；不复制完全模式 painter/页面，也不向 descriptor 添加伪 tabs。Siren descriptor 明确表示没有发现页及标签，若发布运行时 provider 为 Siren，须如当前完整模式一样显示 truthful empty/unsupported state。
- 完全删除当前发现页顶部整块大字“发现音乐”标题；保留主页面品牌条。
- 板块标签合并在一条单行横向滚动 strip 中，每个宽度由 label 文本及水平内边距自适应，文字居中；整条最小宽等于可用屏幕宽，内容超出后横向滚动，不把一个标签折成多行。
- 左右两端各以 fade 遮罩表达还有可见范围外的标签；scroll position/maximum extent 改变时更新边缘 opacity。遮罩内侧留空，确保首/末标签在 scroll 为零/最大时完整显示、不被 fade 罩住；没有超出范围时隐藏对应方向的遮罩。
- 横向主内容按标签切换，恢复各板块自己的垂直滚动位置；如运行时没有任何发现标签（当前 Siren 情况），不绘制假横幅或假遮罩，并显示现有逻辑对应空态。通过 injected descriptor/fake 数据在 widget tests 单独验可滚动 strip 与渐变。

### 搜索

- 外观与交互基准取现有完全模式竖屏搜索表单、分类/筛选、历史和结果项：输入框、提交、错误/加载/空态、结果种类、打开歌曲/专辑等调用相同 domain/provider 逻辑。
- Lite 重新实现表单、分类条、历史/结果列表和所有状态 Widget；不可 import `portrait_pages_search_kinds.dart`、`search_modal.dart` 或完全模式 result/page Widget。共享 query/repository/搜索结果模型不等于共享展示层。
- 底栏顺序为资料库、搜索、发现、设置；搜索主页左滑进入发现。资料库“搜索结果”页保留其指定位置/页内筛选，并左滑进入搜索主页；TODO-06 核实 search 提交时两个搜索状态如何与相邻 root 协调、何时进入“搜索结果”页。

### 设置与账号

- Lite 设置仅展示平台卡、界面配色、音质设置、软件更新、插件管理，加唯一 mode key 的“模式切换”。所有这几项行为/值与完全模式一致；隐藏其他设置分区和试验性选项，不删除或重写已经持久化的其他设置。
- 把现有右上“我的”按钮改成平台卡内部的“我的”可操作条目并指向独立 Lite Account page；不用原按钮作入口。平台卡保留当前 provider、账号登录态及其已有操作，能力由 descriptor 决定，不为 Siren 编造账号功能。
- Account page 显示当前 provider 的真实账号名/标识、登录/未登录/恢复中状态和 descriptor 支持的账号动作；Siren（账号和 login capability 为 false）应明确表示无账号/登录功能，不显示会失败的登录按钮。不扩大成新的账户后端或账号注册功能。
- Lite 插件管理与详情页重画并连接原 `PluginManager`、`PluginBridge`、descriptor、市场信息、已安装清单、启用状态、进度、错误/撤销/卸载等事务数据。UI、列表和详情均在 Lite 文件中独立实现；插件模型、安装文件与权限策略沿用现有共享来源。
- 两个设置面板都读写同一 mode store；点击选择时当前运行模式的体验由 TODO-03 的决定约束。设置 profile 与冷启一致性可自动化核查。

### 播放条与播放页

- Lite 播放条用 Flutter Widget 独立实现，视觉与操作应和完全模式现有播放条一致，包括当前曲目、封面、艺人、进度/播放态和控制键。播放队列**不为空**才显示播放条；真正的当前播放歌曲为空但 queue 非空时根据共享播放器的实际状态显示其真实字段，不能虚构曲目。queue 为空则播放条连同其占位高度隐藏。
- 共用播放器实现、播放队列模型与持久化恢复路径、原生音频宿主和 MediaSession。每个会话仅有一个在用引擎和播放器所有者；两模式读回同一份队列、曲目、播放位置和播放模式。若路由可让新旧宿主交错销毁，先验证或补上通道所有权校验，避免旧 Activity 拆掉新 Activity 的音频通道。是否要求跨宿主不间断播放按 TODO-03 确认；当前实现并不保证此行为。
- 独立 Lite player UI 应保留现有的队列、seek、transport、收藏及可用歌词等真实操作；用户称“播放页面和完全模式一致”但现有 Android 完全模式命中行为区分队列和当前曲目详情，无法确定是否要额外全屏 Now Playing 页面。此结构/进入点为 TODO-05，未确认前计划不将 song detail 或 queue 偷换成全屏播放页。
- 所有 root、lane、搜索结果、发现块、设置、我的、插件、曲目/播放相关页面都把自己的滚动内容裁到统一 footer 顶边；footer 显示时为播放条和底栏留下实际高度，隐藏时底栏仍避让系统 gesture inset，底部最后一行需能滚动到完全可见。

## 分步实施与提交计划

> 用户已确认实施方案。每步独立评审、仅暂存本步文件、运行本步要求的最小验证，并用一行 `类型(模块): 简述` 单独提交；不 amend/rebase，不 `git add .`，不带无关格式化、依赖升级或其他已有工作。任何失败需修复并重新验证后才提交，不能留下坏状态。下列路径为计划职责范围，不代替实施前 TODO 解除。

| 步骤/计划提交标题 | 主要路径和完成边界 |
| --- | --- |
| 0. 双入口可行性验证，不提交生产改动 | 用户确认 TODO-08 的构建入口依赖边界后，用临时隔离的最小 Lite root 与候选 AOT 入口保留方案测试仓库锁定 Flutter、Android embedding、debug/release 产物。验证同一个 `applicationId` APK 通过显式 Lite Activity 可运行 Lite root、默认 Full Activity 仍运行 BasicApp，且无跨模式页面 import；记录命令与 APK/root 证据。未通过则停止，不写生产 Gate 或切换 Launcher，返回确认构建架构。仅为此验证生成的代码、产物不作为实施改动提交。 |
| 1. `feat(core): 添加模式持久化` | `lib/core/mode/**`、`android/app/src/main/kotlin/rhine/music/database/LiteModeStore.kt`、模式 adapter/channel 及 `test/core/mode/**`。步骤 0 通过且依 TODO-02 选定唯一后端后，覆盖 missing/full/lite/invalid、同步读写和读回失败；保持 Full Launcher 不变。不迁移其他设置。 |
| 2. `feat(android): 添加启动门与 Lite Activity` | `android/app/src/main/AndroidManifest.xml`、`ModeGateActivity.kt`、`lite/MainActivity.kt`、最小可辨识的 `lib/lite/main.dart`、已验证的双入口构建配置和 Kotlin/Gate 测试。Gate 只读模式并显式路由到 Full 或 Lite，Lite 不装 Qt scene。两种业务 Activity 不导出。 |
| 3. `feat(lite): 建立独立入口与全局导航` | `lib/lite/main.dart`、`lib/lite/app/lite_app.dart`、`lib/lite/navigation/**`、`lib/lite/core/**`、`test/lite/navigation/**`。把最小 Lite 入口接到独立 Flutter shell，建立品牌栏、底栏、分页、手势仲裁、页脚和空态；验证两入口仍可启动，暂不切换 Launcher。 |
| 4. `feat(lite): 实现资料库五个横向页面` | `lite/pages/lite_library_page.dart`、`lite/widgets/lite_song_row.dart`、`test/lite/pages/lite_library_page_test.dart`。在不改 shared provider/lane 语义的前提下，用独立 UI 映射五个 lane、列表/空态/菜单与红心边界阻尼。 |
| 5. `feat(lite): 实现独立发现页面` | `lite/pages/lite_discover_page.dart`、只放 discovery UI 专属的 `lite/widgets/**`、`test/lite/pages/lite_discover_page_test.dart`。验证单行 tabs、文字宽度、左右切换、滚动位置、两端留白与逐边 mask 显隐；用明确的 fake descriptor 覆盖可用发现数据，不改 Siren 真实能力。 |
| 6. `feat(lite): 实现独立搜索页面` | `lite/pages/lite_search_page.dart`、`test/lite/pages/lite_search_page_test.dart` 与键盘路由测试。沿用 query/repository 行为而重做全部 UI，覆盖输入、提交、错误/空态、结果类别、点击行为及 search result/right-left root 转场。 |
| 7. `feat(lite): 实现设置与账号页面` | `lite/pages/lite_settings_page.dart`、`lite/pages/lite_account_page.dart`、`lite/pages/lite_plugins_page.dart`、`test/lite/pages/**settings*` / `*account*` / `*plugins*`。只渲染规定分区；共用插件管理器、真实账号数据；按 provider 能力显示账号状态；独立插件列表/详情。 |
| 8. `feat(lite): 实现独立播放条与播放页` | `lite/widgets/lite_player_bar.dart`、`lite/pages/lite_player_page.dart`、Lite queue/detail routes、`test/lite/player/**`。依 TODO-05 指定的现有 Full 页面实现独立 Lite UI；播放条跟随共同队列，队列非空时显示、为空时连底栏上方占位一并隐藏。验证真实曲目状态、播放控制、系统媒体控制和 Activity/engine 生命周期。 |
| 9. `feat(settings): 接入双模式切换` | `lib/basic/basic_settings_portrait.dart`、完全模式设置接线、相关 Dart/Android 测试与 `AndroidManifest.xml`。完全模式新增切换条目而保留原页面和启动动画。唯一 Launcher 是 Gate，两种目标 Activity 均不导出。用同一 APK 冷启两模式，验证设置读回、首次询问时机和任务栈。 |
| 10. `test(lite): 修复启动与页面回归` | Lite/Main widget 与 unit tests、Android manifest/Activity/instrumentation tests 及受影响的完全模式测试。只处理本次实现实际导致的失败，修复后重跑对应最小验证；不清理既有失败或用宽泛改写遮盖回归。 |
| 11. `docs(lite): 补齐关联注释与验收记录` | 在语义对应的 Lite/Full 页面和共享服务两侧逐组补相互指向注释，不以注释替代活动层隔离；完成 import boundary review。跑最终受影响测试、正式 APK 验证和竖屏设备验收，记录真实结果；横屏不测。只暂存本步骤注释和验收文档。 |

每步至少运行：相应 Dart unit/widget test 与 `dart analyze <本步变更 Dart paths>`，Kotlin/manifest 步运行对应 Android unit/instrumentation test；任何源改动完成时 `git diff --check`。涉及插件契约只在真实修改 descriptor/manifest/operation 时同步 schema/type/implement/test，并运行 `node scripts/check-contract-freeze.cjs --write`（仅有意变更契约时）和 `npm run check:contract-freeze`。任何 Android debug/release APK 仍只经 `npm run build:flutter:android -- --debug` / `npm run build:flutter:android` 出包，不跑裸 `flutter build apk`。每提交仅暂存表中该步骤相关路径。

## 测试与设备计划

### 自动化

- **ModeStore / 原生 gate 单测**：全新偏好是 absent，不被当作完全模式；选择只写一次共同 key；写入成功后 mode 可立即读回；有效 mode 下冷启不再询问；无效 key、Channel 不可用和 commit 失败不静默路由、不误报成功、可恢复重试。
- **Activity/Android manifest 验证**：门是唯一 Launcher；完全模式 `rhine.music.database.MainActivity` 与 Lite `rhine.music.database.lite.MainActivity` 组件名、导出/可启动属性正确；intent 显式选择目标且 finish gate；设备返回键无 loop。instrumentation 测 Lite 路径启动后当前应用 task 仅含 gate（选择期间）和 Lite Activity，finish 之后只含 Lite Activity，不创建完全模式 `MainActivity`。
- **入口边界测试**：检查 Lite entry 可独立启动，`lib/lite/**` 无导入完全模式页面/widget/HUD/启动 root；检查两个 Activity 指向各自目标 Dart function/library URI。对正式同包 Android release/AOT APK 分别冷启 gate 两分支；核对入口目标、tree shaking/R8 后入口存在、实际可创建 Lite root、Flutter 注册插件与各自启动成功。不以两个 APK、JIT 或静态分析代替同一 release APK 的运行验证。
- **Widget/golden/geometry 测试**：Lite UI widget test 固定 393-unit viewport 并覆盖小屏高度；检查页面名、tab 顺序、标签完整可见、Discover fade/offset、红心阻尼及 page state、IME、插件空态/安装状态、账号 capability、播放条高度与 queue 边界。取色/字型 token 回归独立与 token 实际接线同批测。
- **滚动和手势回归**：覆盖资料库五页、搜索结果左滑到搜索、搜索左滑到发现、发现内部连续翻页与末板块左滑到设置，以及设置、我的、插件管理间的翻页和最后一页的阻尼；按 TODO-06 的决定验证详情向两侧滑动和系统返回。纵向列表滚动不分页；发现标签条横滑不误切主页面且渐变不遮住首/末标签；无 Android 原生 glow/stretch；跨底栏翻页和直接点击都能正确更新选中项。
- **完全模式非回归**：各步骤运行被触及的现有入口/设置/插件/播放/资料库/搜索测试；验证设置页只新增 mode row，现有完全模式首启、boot 动画和已有偏好 restore 不因路由或共享 service 变更回归。保持相同 mode-store roundtrip 的双方测试，并从同一 release APK 验证 Full gate 路由依然进入原 `BasicApp`。

### 竖屏安装验收

- 实施时用 `adb devices -l` 和 `getprop` 重新确认真机连接、序列号、机型、API 和 ABI；计划阶段识别到 `526f6b6d` / `OPD2511` / Android 16（API 36）/ `arm64-v8a`，尚无该机上的 LiteMode 运行或性能数据。
- 查明 Android 文档所称“塞壬唱片渠道”实际对应的分发 APK 和运行时 provider 后，用仓库正式 Flutter build 命令构建及安装；当前没有 Gradle 塞壬 flavor，不能猜测 `--flavor siren`。若用 `siren` provider，按 TODO-07 确认的不支持/收藏专辑数据语义展示真实状态；不能拿“全部歌曲 / 全部专辑”冒充收藏，不能因描述符中的 operation 位产生假数据。
- 使用 Flutter 调试、热重载和设备导航验证内容交互；首次模式/Activity/Dart 入口隔离需至少 force-stop 冷启真实 APK。真机已有正式包，首次安装和清数据用例在独立应用 ID 的验收包上执行。运行前保存证据、记录模式选择和条件。
- `adb shell dumpsys activity activities` / `adb shell dumpsys activity recents` 与 logcat 采集 Gate、`MainActivity`、Lite Activity 的完整组件名及栈变化；证明 Lite 稳定态没有 `rhine.music.database.MainActivity`，不能只依单元测试或 Dart Widget test。
- Android 12/API 31 及以上单独 cold start 录屏/首帧检查 OS splash、native mode chooser 与应用自有画面时序，保留 TODO-04 的边界说明。
- 只测竖屏，不轮换横屏、不增加横屏专属布局，也不以横屏结果阻塞实现。按此目标还必须防止 runtime 横屏重建破坏播放器/Activity 隔离；不要求产出横屏体验验收。

## 用户已确认的决定与验证边界

下表记录用户对原 TODO 的答复。确认方案不代表验收通过；运行证据单独记在后文。

| 原标记 | 已确认的决定 | 验证边界 |
| --- | --- | --- |
| TODO-01 | 用户纠正后确定：Flutter Android 没有启动同意弹窗；原生 Gate 只读模式并启动对应 Flutter root。 | 观察 Gate、模式弹窗与业务 Activity 顺序；不得再出现 Qt 地区探测或 Bugly 许可链。 |
| TODO-02 | 用独立原生 `rhine_mode` 文件和唯一 `mode` 键；仅缺失时询问。损坏只显示重试和退出。 | 缺失、损坏与读回用隔离验收包验证，保留生产安装的数据。 |
| TODO-03 | 设置只写值并提示完全退出后从图标冷启生效；最近任务继续旧模式。 | 两方向都验证同一物理键、冷启和最近任务；不要求换宿主无缝续播。 |
| TODO-04 | 接受 Android 12+ 的系统 splash；Lite 不展示应用自己的启动动画。 | 用冷启时序和截图区分系统窗口、原生 Gate、Flutter 首帧。 |
| TODO-05 | 按页面建议，播放条曲目区打开曲目详情，独立键打开队列。 | 分别验证入口及真实播放和队列动作。 |
| TODO-06 | 按计划的页面序列和手势执行；搜索提交留在搜索主页并更新资料库结果，发现标签条横拖只滚动标签。 | Widget 测试覆盖嵌套手势与导航；竖屏真机验证可用路径。 |
| TODO-07 | 按设备实际 provider 验收；不伪造 Siren 发现或收藏数据。可用标签用 fake descriptor 验证；卸载前先盘点设备数据。 | 显示实际能力或空态；记录哪些业务路径具有真实数据。 |
| TODO-08 | 独立构建入口表保留同 APK 的 Full/Lite roots，两套运行时 UI 保持独立。 | 探针已验证 debug / AOT；最终包需以正式页面复测同包双入口。 |

## 实施前验收清单

以下清单保留原始设计覆盖面，不代表当前完成状态；最终执行结果以上方实施任务表、第二轮复核表和本轮验证记录为准。

### 启动与持久化

- [ ] 全新安装或清除 app data 后 mode key 缺失；选择提示在应用 Flutter boot 前完成。
- [ ] 全模式或 Lite 选择成功只写入一个 mode key；通过物理存储读回断言提交成功。
- [ ] 连续 force-stop 和冷启有效 key 不再询问，直接进入对应 Activity / Flutter root。
- [ ] 缺失 key 下写失败时不给虚假的已保存 UI；允许修复后重试，恢复默认路径不实例化错误 Activity。
- [ ] Lite 不显示任何 app 自有开屏/boot animation。
- [ ] Android 12+ 记录 OS system splash 是否仍有以及实际首帧；按 TODO-04 明确接受边界。
- [ ] Lite 退出 Gate 后 stack/recents 中只存在 Lite `rhine.music.database.lite.MainActivity`；已启动时完全不创建 `rhine.music.database.MainActivity`。也验证 full 只创建完全模式 Activity；没有从 APK 移除组件的验收要求。
- [ ] 双向模式切换均命中同一 storage readback/key；按 TODO-03 验证立即/延后生效语义。

### 独立 Flutter 页面

- [ ] `lib/lite/**` 运行时入口与完全模式使用不同 Activity、Dart 入口和页面 Widget；静态 import 扫描无禁用依赖。
- [ ] Lite 不创建 Qt Activity/Qt PlatformView/3D viewer，不显示完全模式 boot 层；Full 原有 3D 和启动逻辑正常。
- [ ] 左上 `RHINE LAB / MUSIC ARCHIVE / 音乐资料库` 和右上 `AUDIO TERMINAL / RL-004` 可见且与完全模式字型一致；Lite 底栏视觉一致、顺序为资料库、搜索、发现、设置。
- [ ] 资料库 lane 严格按当前 provider descriptor 的 `columns` / `sourceOrder` 生成；Siren 必须显示喜欢、我的歌单、全部歌曲、全部专辑、搜索结果，不得把“收藏专辑”或“收藏歌单”冒充 Siren 能力。每个条目显示已有封面、标题、已知艺人/专辑信息及右侧菜单。
- [ ] Lane 子页左右切换；红心首屏向右滑只有高阻尼边界，不跳入隐含页也不显示系统 overscroll；列表内上下拖不会换 lane/root。
- [ ] 搜索结果左滑进入搜索，搜索左滑进入发现；搜索逻辑、历史、结果类型、空态、错误、IME 与完全模式服务保持一致，Lite Widget 单独实现。
- [ ] 发现取消顶部“发现音乐”大标题；标签条单行、文本居中、自适应长度、条宽至少等于屏幕宽。长标签可滚动，两端 mask 正确表达剩余范围而不遮住首/末标签；发现板块分页与纵向列表滚动正确竞争手势。
- [ ] 发现真实数据等于选中 provider 数据；Siren 显示当前无发现页/空态，不造数据。使用 fake descriptor 明确验真正可用标签/渐变和内容切换。
- [ ] Lite 设置只显示平台卡、界面配色、音质、软件更新、插件管理、模式切换；插件管理/详情用独立 Lite 页面但读取同一 registry 和安装数据。
- [ ] 平台卡中的“我的”打开独立账号页；有账号时显示共享 controller 中真实账号信息，无账号或 Siren 时能力和文案准确。
- [ ] 播放列表为空时 Lite 播放条及保留高度隐藏；队列非空时栏显，播放/暂停/进度/下一首等共享真实播放状态。播放条和播放页交互按 TODO-05 实际批准的契约验收。
- [ ] 主页、五个 lane、搜索与发现内容、设置、账号、插件、歌曲/播放页面都留出实际播放条/底栏/手势 inset 空间；显示/隐藏播放条不遮挡末条，footer 高度不重复计算。
- [ ] 所有垂直区域和全局 pager 都不显示 Android 原生到顶/到底示意；中间页面跟手滑动并松手吸附，仅第一页和最后一页越界时显示 Flutter 阻尼。
- [ ] 页面标签、设置值框、按钮、弹窗和图标使用 Lite 自绘终端组件；Material 图标字体缺失时不得出现方框，标签组必须撑满可用宽度并用底部 amber 线表示选中。
- [ ] Lite MV 仅使用持续维护、与 MIT 兼容的播放器插件；Full 原有 MV/播放链路保持不变。
- [ ] 改动完成后运行所有受影响单测、静态分析、契约冻结检查（如适用）、安卓 debug 构建；使用确定的 Siren debug 产物在实际连上的竖屏设备完成冷启动、手势、设置、账号、插件与播放实机验收。横屏不测试、不单独适配，也不阻止竖屏验收。
- [ ] 每一步的独立提交只含该步骤文件且 commit title 仅一行符合 `类型(模块): 简述`；最终提交本计划本身按 `docs(lite): 新增行动模式实施计划`。

## 计划阶段验证记录

- 只读侦察完成；没有运行测试、分析、构建、安装应用或修改业务逻辑。
- `adb devices -l` 与 `getprop` 只确认了真机连接和设备属性；未控制应用或运行验收用例。
- `git diff --check`、计划约束检查、文档单文件提交是计划落盘时的检查；它们不会替代以上实施和设备验收。

## 实施验证记录

### 2026-12-02 自动检查与 APK 探测

| 检查 | 结果与范围 |
| --- | --- |
| `flutter test --no-pub test/core/mode test/lite -r expanded` | 19 项通过，覆盖 Dart root 边界、模式通道及设置、导航、资料库、发现、搜索和播放条。 |
| `flutter test --no-pub test/core/mode test/lite test/basic test/app/android_host_contract_test.dart -r expanded` | 881 通过、9 失败（`output/lite-flutter-final.log`）；逐项与 `8eeb7baae` 对照，9 个同名失败均复现（`output/lite-baseline-regressions.log`），涉及 HUD 文字、手势、列号及 Android API 分支源码断言。 |
| 受影响 Dart 文件 `dart analyze` | 退出码 2，报告 11 项 warning/info，均位于 `basic_app.dart` 和 `siren_controller.dart`；用 `8eeb7baae` 对照验证为既有问题。无 error，不计作全量分析通过。 |
| `./gradlew :app:testDebugUnitTest --console=plain`（从 `android/` 运行） | `BUILD SUCCESSFUL`，22 项 JVM 测试无失败或跳过。未覆盖真机 Activity 恢复、实际偏好文件和诊断初始化时序。 |
| `npm run check:contract-freeze` / `npm run check:provider-literals` | 契约冻结检查通过；字面量检查命令成功，但报告没有可扫描的插件 manifest。 |
| 插件离线回归 | `node --test scripts/test-plugin-registry.cjs scripts/test-plugin-package.cjs scripts/test-ios-bridge-plugin.cjs`，31 项通过。 |

双入口探测在 `output/lite-probe.OqJXJFzy/` 的隔离源码副本使用正式脚本出包。`aapt2` 确认两份 APK 均为 `rhine.music.database`、`versionCode=799825`、`minSdk=28`、仅 `arm64-v8a`，仍以完全模式 Activity 为 Launcher。该探测副本不包含当前工作树的启动门与 Lite 页面接线。

| 探测产物 | APK SHA-256 | 签名 |
| --- | --- | --- |
| `app-arm64-v8a-debug.apk` | `1932d62de3ceece505038aade06cf54c6eb448e6666bfce5c7c8df7eb4c3ba68` | `apksigner` 验证通过；Android Debug 证书 SHA-256 `7c514fe8cf95411117b6a4d1cba78768c1cda1d665c42f4828398d8587239dd4`。 |
| `app-arm64-v8a-release.apk` | `bd662c589140ddbdd29eb01393db1624d840836346f34063b29a3d428f94cf53` | 未配置发布签名；`apksigner verify` 未通过。 |

真机 `OPD2511`（Android 16 / API 36、`arm64-v8a`）上先备份原包及应用私有 `files`、`shared_prefs`，然后用 `adb install -r` 覆盖安装 debug 探针和测试签名的 release 探针，未卸载或清除应用数据。签名副本使用与设备原包一致的调试证书，`apksigner verify` 通过，APK SHA-256 为 `9f45501757442d8084bec5709f345f63577e3c3d248f7d1334c47e23df807004`。

每次用 `am force-stop` 后 `am start -W` 分别显式冷启 `.MainActivity` 与 `.lite.MainActivity`。debug 分别用时 4356 / 2106 ms，release 分别为 392 / 681 ms（`am start -W` 的 `TotalTime`，不是 Flutter 首帧计时）。截图确认 Full 渲染原有界面，Lite 渲染 `RHINE LITE AOT PROBE`；release 两次冷启的 Activity 历史各只有对应宿主。Lite 启动观察到系统 splash。截图和原包备份见本机 `/tmp/rhine-lite-device.6RXzF8sI/`。探针通过显式 Activity 启动，只验证入口，不覆盖正式 Gate、Lite 页面或 Qt 3D 交互。

### 2026-12-02 正式 Debug 启动门（旧产物，许可流程已废止）

使用 `RHINE_BUILD_JOBS=2 npm run build:flutter:android -- --debug` 构建（APK SHA-256 `b120d038ffdf94a6c07549753749885c44969227e275f501bb7cb20e996eb5d8`）。`apksigner verify --print-certs` 显示签名有效，与设备原包同证书；`apkanalyzer manifest print` 确认 `.ModeGateActivity` 是唯一 Launcher，两个业务 Activity 均未导出。测试使用覆盖安装，未卸载、未清数据。

在同一台 OPPO OPD2511 上以 `MAIN/LAUNCHER` 冷启，`am start -W` 返回 `Status: ok` / `TotalTime: 1526`，当时错误地进入了复制自 Qt 的许可弹窗（`output/lite-device-qa/gate-first.png`）。点击「退出」后返回桌面。用户随后明确 Flutter Android 没有该同意弹窗；该路径已从 Gate 删除，本节只保留历史证据，不再是现行契约。

### 2026-12-02 隔离 AOT 安装与入口检查

用 `adb install` 安装测试签名的 `rhine.music.database.litecheck`；ADB 返回 `Success`。包列表和 `pm path` 确认隔离包与正式包并存，未卸载或清数据。安装时 OPPO 曾显示系统安装引导；本次只确认 ADB 安装成功。产物 SHA-256 为 `2e49cfad85b14d3725e3be08ac8b8c8c406dab2c988c56073cb26fac0bb8f38a`，`apksigner` 验签通过（Android Debug 证书）；`versionCode=799825`、`minSdk=28`、仅 `arm64-v8a`，唯一 Launcher 为 `ModeGateActivity`。后续观察到该隔离包已进入 Lite 资料库首屏，任务栈只有 `rhine.music.database.lite.MainActivity`；未记录是谁完成模式选择，因此不把它写成完整许可或首次选择验收。

更新共享偏好适配后，`flutter test --no-pub test/lite test/core/mode test/basic/app_entry_test.dart -r expanded` 共 23 项通过。主树开发中 Debug 亦已出包（SHA-256 `18d435eb68412e6d06f5481e9fc819e1906c530e55e76db4ab08613caaafc367`），未安装到正式应用上。

### 2026-12-02 用户复核后的界面与能力修正

真机设置页截图确认了用户指出的问题：Material 图标字体未打包，`person/chevron/refresh/music` 等显示为方框；设置页使用 `ListTile/Card/SwitchListTile/AlertDialog` 默认 Material 外观；资料库顶部使用 `ChoiceChip`；全局横滑采用“拖动超过阈值后松手跳页”的自定义层，而不是标准整页滑动。资料库列还硬编码为“红心歌曲 / 我的歌单 / 收藏歌单 / 收藏专辑 / 搜索结果”，把 Siren descriptor 的“全部歌曲 / 全部专辑”替换成不适用的收藏页。

修正后的实现：

- `LiteLibraryPage` 读取 `state.laneColumns`、`laneItems` 和 descriptor `sourceOrder`。Siren 显示“喜欢的歌曲、我的歌单、全部歌曲、全部专辑、搜索结果”；其他 provider 使用自己的列名和能力。搜索结果列仍连接共享搜索状态。
- 新增 `LiteSegmentedTabs`、值框、卡片、按钮和 `showLiteDialog`，移除 Lite 页面中的 `ChoiceChip`、`ListTile`、`Card`、`SwitchListTile`、`PopupMenuButton` 和 Material 图标调用。
- 新增 `LiteIcon` 线绘字形，避免缺少 Material Icons 字体时出现方框。标签组由等宽单元撑满屏幕，以底部 amber 线表示选中。
- 全局主序列改为标准 `PageView` 跟手滑动并吸附；只有第一页和最后一页越界时由 `BouncingScrollPhysics` 提供阻尼。
- Lite MV 使用 Flutter 官方维护的 `video_player` 2.14.1（BSD-3-Clause，与 MIT 兼容，Android 使用 ExoPlayer）；Lite 只实现终端外壳和音画同步，Full MV 代码不变。

本轮验证：

| 检查 | 结果 |
| --- | --- |
| `flutter test --no-pub test/lite test/basic/provider_wiring_test.dart -r expanded` | 24 项通过，覆盖动态列、整页滑动、平台能力过滤、终端筛选器、设置/账号/插件导航、搜索、播放条和不支持 MV 的状态页。 |
| `flutter test --no-pub test/lite/pages/lite_settings_page_test.dart -r expanded` | 1 项通过，确认设置页使用终端卡片和值框，不出现 `Card`、`ListTile`、`Switch` 或 Material `Icon`。 |
| `dart analyze lib/lite lib/core/mode lib/android_entrypoints.dart test/lite` | `No issues found!` |
| `git diff --check` | 通过。 |

正式包名 AOT 包已通过 `adb install -r` 覆盖安装并完成第一轮冷启、平台选择、Siren 动态资料库、设置页和发现筛选器复核。

### 2026-12-02 `.liteqa` Release 构建与安装

`RHINE_BUILD_JOBS=2 ORG_GRADLE_PROJECT_rhineLiteAcceptance=true npm run build:flutter:android` 成功。产物使用正式构建脚本、AOT Release、`rhine.music.database.liteqa`、`versionCode=799825`、`minSdk=28`、仅 `arm64-v8a`；Gate 是唯一 Launcher，Full/Lite 两个业务 Activity 均为 `exported=false`。

| 产物 | SHA-256 | 签名 |
| --- | --- | --- |
| `build/app/outputs/flutter-apk/app-arm64-v8a-release.apk` | `4e48cbfe71d9bb7fcc018826c7fadc3687b89fc58e941c81d3d598c11f71634c` | 正式脚本未配置发布签名，原始产物未签名。 |
| `output/lite-device-qa/liteqa-release-test-signed.apk` | `d83402501bfcd561896da379cb9748db2e25a987ad899e7b186b4a9ac7bb094f` | Android Debug 证书 SHA-256 `7c514fe8cf95411117b6a4d1cba78768c1cda1d665c42f4828398d8587239dd4`，仅用于隔离验收。 |

该包使用了临时 `.liteqa` application ID，触发了系统对另一应用的安装确认并索取锁屏密码。用户确认未授权修改包名，因此这条安装路径废止；后续只使用正式 `rhine.music.database` 包和 `adb install -r`。历史 `.liteqa`/`.litecheck` 数据不参与正式应用验收。

### 2026-12-02 正式包名 AOT 构建与竖屏复核

`RHINE_BUILD_JOBS=2 npm run build:flutter:android` 成功。正式脚本产出 AOT Release，`applicationId` / merged manifest package 均为 `rhine.music.database`，`versionCode=799825`、`minSdk=28`、`targetSdk=36`、仅 `arm64-v8a`。Gate 是唯一带 `MAIN/LAUNCHER` 的组件，Full/Lite 两个业务 Activity 均为 `exported=false`。

| 产物 | SHA-256 | 签名 |
| --- | --- | --- |
| `build/app/outputs/flutter-apk/app-arm64-v8a-release.apk` | `cf6393e86c06a41dda164ac6bd9154139e3fcd308f83a0c162bc17bd5d2a0d44` | 正式脚本未配置发布签名，原始产物未签名。 |
| `output/lite-device-qa/rhine-music-database-release-final.apk` | `58050eae23cc24a37bff3a1d1cd31ae3b0869042de1d9d6e8fd4064f03c8916f` | `apksigner` 验签通过；v3 Android Debug 证书 SHA-256 `7c514fe8cf95411117b6a4d1cba78768c1cda1d665c42f4828398d8587239dd4`，与设备原正式应用一致。 |

在 `526f6b6d`（OPPO OPD2511 / Android 16 API 36 / arm64-v8a）竖屏执行 `adb install -r`，4.671 秒返回 `Success`，未出现系统安装器或锁屏密码确认。随后 `am force-stop` 并从 `ModeGateActivity` 冷启：

- 没有启动同意弹窗；已保存的行动模式直接路由到 `rhine.music.database/.lite.MainActivity`，`am start -W` 冷启 `TotalTime=872 ms`。
- Activity 历史只有 Lite Activity，没有创建 `rhine.music.database/.MainActivity`；包列表只有正式 `rhine.music.database`。
- 平台选择器不再列出 Flutter Android 上不可用的“本地音乐”。
- 切到 Siren 后，资料库标签为“喜欢的歌曲 / 我的歌单 / 全部歌曲 / 全部专辑 / 搜索结果”，全部专辑显示 `INDEX / 305`，未出现“收藏歌单 / 收藏专辑”冒充。
- 设置页为终端卡片、值框与自绘图标，没有 Material `Card` / `ListTile` / `Switch` / `Icon` 或缺字方框。
- 网易云“分类歌单”不再显示 Material 下拉箭头方框；改为自绘终端选择器与弹窗。短标签组在可用宽度内铺开，超出时仍横向滚动。
- 中间页左滑一次只前进一页；首尾边界、纵向滚动与标签条横向手势由 Lite Widget 回归覆盖。横屏仍未测试。

截图保存在 `output/lite-device-qa/formal-package-mode-gate.png`、`final-lite-launch.png`、`final-siren-albums.png`、`final-settings.png`、`final-discovery-filters.png` 和 `final-discovery-filter-dialog.png`。本轮未验证真实 MV、播放控制/MediaSession、账号或插件安装事务，不能据此标记全计划完成。

### 2026-12-02 第二轮最终复核

正式构建中的 Lite 源码已通过 debug APK 原位安装和真实 Flutter 热重载继续迭代，不需要以 Qt rebuild 或修改包名验证。最终自动检查结果：

| 检查 | 结果 |
| --- | --- |
| `flutter test --no-pub test/lite -r compact` | 34/34 通过，覆盖入口隔离、分页续页、固定标签、边界手势、封面回退、设置缩放、MV 能力文案和二级导航。 |
| 共享控制器、provider 与设置定向回归 | 43/43 通过，包括刷新/续页竞态、Android provider 能力过滤和设置持久化。 |
| 插件离线回归 | 31/31 通过。 |
| `npm run lint`、`npm run check:contract-freeze`、`npm run check:provider-literals`、`git diff --check` | 全部通过；provider 字面量检查成功但没有可扫描的插件 manifest。 |
| `flutter analyze lib/lite test/lite lib/basic/siren_controller.dart` | 无 error；保留 5 条实施基线已有的 3 个 warning 和 2 个 info。仓库级 `format:check` 仍受大量既有非本轮文件影响，不作为本轮回归。 |

同一台 OPPO `OPD2511` 竖屏设备上，debug APK 使用正式包名 `rhine.music.database`、单 `arm64-v8a`、versionCode `799825`，通过 `adb install -r` 覆盖安装且 `flutter run --use-application-binary` 成功执行 `Reloaded 1 of 2681 libraries`。设备复核覆盖：

- Netease 红心显示 `INDEX / 954`，歌曲封面正常；收藏歌单 23 条均有真实封面；收藏专辑可继续超过首屏 100 条。
- Siren 资料库为“全部歌曲 / 全部专辑”，分别显示 938 首和 305 张，未显示不适用的本地音乐或收藏冒充页面。
- 资料库、搜索、发现标签固定；资料库末栏左滑进入搜索，搜索右滑返回资料库结果栏，首栏右滑保持边界；发现标签固定并可横向滚动，内容左右分页。
- “我的”、插件列表和插件详情均为设置二级页；固定返回栏和系统返回有效，插件详情长功能值不再溢出。
- 网易云无关联 MV 显示“此歌曲没有关联 MV”，不再误报当前来源不支持 MV。
- 界面缩放 50%、100%、150%、300% 生效，150% 冷启后恢复。

本轮完成了用户第二轮反馈的 UI、内容、封面、手势、导航和缩放验收；真实 MV 媒体播放、跨模式媒体会话以及账号/插件安装事务仍属于原计划的端到端运行边界，本次没有新的设备证据，不能据此扩大声明。

### 2026-12-02 第三轮播放与搜索复核

| 状态 | 任务 | 结果 |
| --- | --- | --- |
| 完成 | 搜索结果分类纳入滑动序列 | “歌曲 / 歌手 / 专辑 / 歌单”在固定标签下各自成为内层页面；滑动切换分类，首/末端越过阈值后再接力到资料库或搜索主页。标签点击直接跳分类；内层通知停止向资料库外层重复传播。 |
| 完成 | 播放中滑动性能 | 资料库和搜索结果只在非播放内容变化时重建；`searchGroups()` 按源身份缓存；队列 `SirenSong` 投影按 `PlaybackQueue.revision` 缓存。现有全量资料库索引仍由 `BasicLibraryIndexPool` 的 isolate worker 构建，封面网络/磁盘读取保持异步。 |
| 完成 | 删除顶部返回条 | `LiteShell` 不再绘制统一返回栏，详情页直接占用内容区；系统返回和 `PopScope` 继续执行同一详情栈。 |
| 完成 | 精简 Lite 注释 | `lib/lite/**` 原有多行英文/重复说明改为短中文注释和 `[scale]`、`[gesture]`、`[results]` 等 ASCII 检索锚点。 |

性能证据使用同一台 OPPO `OPD2511`、同一 debug APK 和播放状态，采集 20 秒 Simpleperf 并执行水平翻页、纵向滚动和回滑：

| 指标 | 修改前 | 修改后 |
| --- | --- | --- |
| Simpleperf 样本数 | 82,057 | 50,866 |
| Flutter UI 线程最新栈占比 | 9.68% | 7.71% |
| DartWorker 最高样本链占比 | 5.83% | 7.19% |

采样不是帧时间线，百分比只作同一流程的方向性对比；样本总数下降和主线程份额下降均表明播放状态整理负担减少，部分工作已由缓存或 DartWorker 承担。真机热重载后播放中左滑确认“歌曲 → 歌手”在固定标签下直接切换，播放条保持运行；详情页截图确认顶部返回条消失，Android 系统返回可回到资料库。

第三轮自动检查：`test/lite` 35/35 通过；播放队列、共享控制器/provider/设置 57/57 通过；ESLint、冻结契约和 `git diff --check` 通过。范围静态分析无 error，仅保留同前 5 条 `siren_controller` 基线告警。

### 2026-12-02 第四轮刷新、导航与性能观测

| 状态 | 任务 | 结果 |
| --- | --- | --- |
| 完成 | 删除独立刷新键 | 主页面、账号、插件、曲目、队列、MV 和目录详情统一使用下拉刷新；插件与 MV 的独立刷新图标已移除，所有可刷新列表使用可触发空态刷新的 physics。 |
| 完成 | Debug 性能埋点 | 新增仅在 debug 生效的 `LitePerfMonitor`，采样帧时间、启动阶段、页面重建、封面回退、发现/目录加载、导航变化和整次刷新耗时；release 不安装定时器或持续收集。 |
| 完成 | 点击底栏回到首选项卡 | 资料库复位首 lane，搜索复位首分类和分组，发现用 generation 回到首标签；底栏点击不再恢复上次发现标签。 |
| 完成 | 统一发现页标签样式 | 短标签组直接复用 `LiteCardTabCell`，固定 43px 高、整宽卡片单元和底边 amber 选中线；长标签继续横向滚动。 |
| 完成 | 撤销独立工作树 | `feat/litemode-review` 工作树确认无改动后移除，后续实现和文档均直接写入主工作区 `feat/litemode`。 |
| 完成 | 精简行动模式注释 | 新增注释使用短 ASCII 区块锚点，只保留协议、所有权和状态机必要说明。 |
| 完成 | 同步底栏与横滑切换 | 导航保存目标页、Shell 保存已提交物理页，程序化跳页用目标索引抑制陈旧回调；手势先认领物理页再通知导航。资料库和发现内层到达边界后在松手时直接交接外层，不再等待回弹结束。 |
| 本轮验证边界 | 自动回归 | `test/lite` 40/40 通过；`dart analyze lib/lite test/lite` 无问题；ESLint、契约冻结、Dart 格式和 `git diff --check` 通过。 |
| 设备证据边界 | 已装构建性能观测 | 现有 debug 安装包未暴露 Flutter VM service，本次未重新构建或安装，因此新源码未热重载到设备。对已装构建重复底栏与横滑操作时复现了“搜索已高亮但内容仍是上一分组”的状态分离；采集了 `/tmp/rhine-lite-switch.perfetto-trace`，但离线 `trace_processor` 需临时下载且网络重置，`gfxinfo` 对 Flutter SurfaceView 返回 0 帧，故不把该次采样膨胀为修改前后的性能结论。 |

### 2026-12-02 多操作性能复核

在 OPPO `OPD2511` 上连续执行四次底栏切换、重复底栏点击、左右横滑、纵向滚动、下拉刷新和回滑，并采集 22 秒 `wm/gfx/view/sched/am` Perfetto trace。设备侧发现：

- `clarity_flutter` 对封面图层反复尝试抓取，日志中连续出现 `Failed to fetch image`；该管线会提取图像哈希和编码字节，属于滑动期可移除的遥测负担。
- `dumpsys meminfo` 显示约 629 MB PSS，其中 2 张 native bitmap 约占 62.5 MB；单个空闲 `top -H` 样本中主线程约占 10.7%。
- 现有安装包没有暴露 Flutter VM service，无法把源码热重载到设备；因此未把已装构建的 CPU 数字作为本次改动后的收益结论。

对应优化为：

- 封面内容由 `ClarityMask` 遮罩。会话回放仍保留布局和文本，但 SDK 不再抓取、编码或上传封面图像，消除日志中观察到的失败重试路径。
- Lite 图像缓存限制为 300 张、64 MB；缩略图按 DPR 解码并使用低质量滤波，详情大图保留中等质量。
- 播放条封面、标题和操作区增加 `RepaintBoundary`，播放进度的 100 ms 更新不会连带重绘静态区域。
- `[lite.perf]` 汇总增加当前图像缓存字节、容量、图像数量，便于后续真机热重载直接对比。

完整 Lite 回归 40/40 通过，`dart analyze lib/lite test/lite`、Dart 格式、ESLint 和 `git diff --check` 通过。设备侧原始 trace 保存在 `/tmp/rhine-lite-multiaction.perfetto-trace`；由于官方 `trace_processor_shell` 下载连接超时，本轮不能给出合法的 SQL 帧级归因。

### 2026-12-02 性能埋点监控复核与发现页优化

| 状态 | 任务 | 结果 |
| --- | --- | --- |
| 完成 | Flutter-only 调试入口 | `scripts/build-flutter-android.cjs` 新增 `--flutter-only`：复用已校验的 Qt staging，只重打 Dart/Android 层；正式构建默认仍完整准备资源、编译 Qt、跑 `androiddeployqt`。 |
| 完成 | 可分解的性能汇总 | Debug `[lite.perf] summary` 增加 build/raster p50/p95；耗时项由只报最大值改为 `名称=最大ms/次数`，避免把偶发慢请求误读为持续开销。 |
| 完成 | 发现页切换收窄 | 发现标签切换只通知标签条和边缘手势层；稳定的 `PageView` child 不再随高亮重建。回归测试确认列表 `ScrollableState` 和 `PageView` widget 均复用。插件网关合并相同 tab、游标和筛选的并发发现请求，响应结束即释放，失败后仍可重试。 |
| 完成 | 真实设备采样 | OPPO OPD2511 / Android 16 / API 36 / 120 Hz，debug APK，执行 4 次底栏切换、纵滚回滑、横滑往返、发现与资料库往返；以 `[lite.perf]` 和 26.6 MB Perfetto trace 取证。 |
| 完成 | 热重载与热重启 | 通过 `adb forward` + 显式 VM Service URL + `--no-dds` 接入；热重载 1.3 s 成功。热重启初次失败是 attach 默认入口 `lib/main.dart` 不匹配，改用 `-t lib/android_entrypoints.dart` 后 3.4–5.1 s 成功。Flutter-only 重打包仅用于验证安装包，不是热重载失败后的自动回退。 |
| 完成 | 封面链路收束 | 有 `BasicArtCache` 时，缓存 miss/失败不再回落到无界的 `Image.network`；封面 worker 对同一失败 URL 增加 30 s 退避。测试确认被挤出队列的预取仍可重新排队。 |
| 环境边界 | Flutter SDK / Gradle | 原 Flutter SDK、`~/.gradle`、`~/.pub-cache` 为只读；使用工作区内临时可写 SDK/Gradle/Pub 缓存完成构建。Maven 首次 TLS 握手失败后由 Flutter 自动重试成功，不作为应用结论。 |

设备埋点分为操作期和空闲期读取，操作窗口如下（同一台设备、同一竖屏流程，单次运行，不把短窗口绝对 p95 当稳定 SLA）：

| 窗口 | 帧数 | >16.7 ms | p50 ms | p95 ms | 主要计数 |
| --- | ---: | ---: | ---: | ---: | --- |
| 新包冷启首 5 s | 11 | 7 | 51.5 | 204.1 | `library_page_build=7`, `player_bar_build=8` |
| 启动后稳定窗口 | 273 | 27 | 3.6 | 27.0 | `cover_network_fallback=55` |
| 操作前基线：底栏四切 | 241 | 20 | 4.9 | 50.0 | `discover_load=514ms` |
| 操作前基线：横滑/纵滚 | 505 | 4 | 4.5 | 8.6 | `cover_cache=24` |
| 优化后：底栏四切（中间轮） | 169 | 12 | 4.5 | 35.2 | `discover_load=551ms/2`, `nav_change=4` |
| 优化后：横滑/纵滚 | 382 | 21 | 4.9 | 17.6 | `cover_cache=31` |
| 优化后：回退与稳定 | 191 | 4 | 4.4 | 11.5 | `discover_page_build=2` |
| 最终探针：操作窗口 | 126 | 12 | 4.4 | 84.8 | `discover_load=489ms/2`; build95=26.0 ms, raster95=4.6 ms |
| 最终探针：横滑/纵滚 | 421 | 9 | 4.4 | 12.8 | build95=6.1 ms, raster95=2.9 ms |
| 最终探针：回退稳定 | 215 | 6 | 4.4 | 10.1 | build95=2.9 ms, raster95=2.9 ms |
| 最终 APK 冷启首 5 s | 9 | 7 | 102.8 | 369.9 | `library_page_build=8`, `player_bar_build=9`; build95=222.0 ms, raster95=105.7 ms |
| 最终 APK 稳定窗口 | 258 | 27 | 5.5 | 37.6 | 仅 `library_page_build` / `player_bar_build` 更新；build95=32.0 ms |
| 最终 APK 首次发现 | 142 | 17 | 5.9 | 53.7 | `discover_page_build=5`, `cover_cache=85`; `discover_load=460ms/6` |
| 最终 APK 往返稳定 R1 | 359 | 7 | 4.7 | 12.0 | `cover_network_fallback` 未出现；build95=7.9 ms |
| 最终 APK 往返稳定 R2 | 374 | 4 | 4.5 | 11.4 | `discover_load` 未新增；build95=6.6 ms |
| 最终 APK 往返稳定 R3 | 332 | 7 | 4.4 | 10.3 | `discover_load` 未新增；build95=6.3 ms |

结论边界：

- 帧率不是全程 120 fps 目标；首屏与切页窗口仍受 debug JIT、网络封面和发现接口冷加载影响，不能把单次 p95 下降写成稳定收益。
- 发现页优化的可验证收益是结构性的：切标签时 `discover_page_build` 从 20 降到 5，相同发现请求并发进入只走一次桥；稳定三轮没有再产生 `discover_load`。首次进入仍需约 0.46 s 完成六个可见标签的插件请求，这是冷加载延迟，不应写成 Flutter 布局收益。
- 最终分项探针把操作窗口的 build95（26.0 ms）与 raster95（4.6 ms）分开，说明首次进入的 UI 构建尖峰比持续 raster 更值得先查；但短窗口 p95 受偶发 300 ms 构建帧放大，需要后续多轮或 release/profile 复核。
- Perfetto 线程归因显示滑动期 `1.raster` 的 `eglSwapBuffers` / `queueBuffer`（495 次，CPU 约 430.9 / 342.9 ms）；`RenderThread` 同类提交合计约 1176.8 ms，主线程 `View#onTouchEvent` 241 次约 38.2 ms。trace 的 789 次 `Choreographer#doFrame` 平均 3.33 ms、最大 47.14 ms；同 trace 有 2 次后台 full GC，合计 372.4 ms。GC 只是待查线索，不能归为滑动根因。
- `gfxinfo` 对 Flutter SurfaceView 仍返回 0 帧，帧级结论以 `[lite.perf]` 的 `FrameTiming` 为准；`dumpsys meminfo` 后测约 608 MB PSS、native heap 约 99 MB，native 内存仍是后续独立调查项。

新增优化建议（按证据排序）：

1. 已加入同 tab in-flight 去重与页面保活；下一步为发现页响应增加短时内存缓存，目标是跨“页面被逐出”后复用响应，同时保留刷新手势强制重取。
2. 已移除有缓存时的无界 `Image.network` 回落，并给失败封面加 worker 退避；下一步对当前可见行优先解码做 A/B，不能靠新增 isolate 掩盖主 isolate 的图片解码成本。
3. 滑动期 GPU 提交仍是应用可控制的剩余大头。Impeller 当前因 Adreno 丢设备问题关闭，不得直接切换；先在隔离实验分支做 Vulkan/Impeller 设备稳定性与帧时间 A/B，未通过 30 分钟压力与崩溃阈值就不上线。
4. 对 native heap 做 30 分钟循环与 heapprofd 复核；当前最终包约 630 MB PSS、98.9 MB native heap，只代表一次稳定态，不足以证明泄漏。

中间轮 APK：`build/app/outputs/flutter-apk/app-arm64-v8a-debug.apk`，SHA-256 `ba4942e9d43e1e44d713e4a6d2ae03307637ebdd2061aca2261b133fe8aa3c8c`；原始 trace `/tmp/rhine-perf-run/rhine-lite-monitor.pftrace`，SHA-256 `60aae182f4ff75f9fd4470131f1c5332bbda38c231dafb6d080e6e6f2f480bdd`。最终探针 APK 为 `5984799d263a26859840e1c62820cc51cb8e1a50878b96d9c809d8f3c1bb50b0`，设备日志 `/tmp/rhine-perf-run/final-flow-2.logcat`。最终提交工作树 APK 为 `241ad634809aabe0a98005c5a2b7b26f70e66dee9158014fddf1b47e8f76b370`；以上均仅 `arm64-v8a`、versionCode `799825`。
