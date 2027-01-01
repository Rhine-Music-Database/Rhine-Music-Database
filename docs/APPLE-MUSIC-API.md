# Apple Music 开发与回归

界面和资料库通过 `MusicApi` 调用 `Host`。同一个业务操作在原生版使用 `/native/apple/{operation}`，在 Windows 和 macOS 社区版使用 `/native/apple.web/{operation}`。新增业务先看 [公共 C++ 层](../Qt/apple-music/CMakeLists.txt) 和 [来源能力表](../Qt/apple-music/AppleSource.cpp)。登录、播放器和平台权限由对应适配器负责。

| 发行方式 | 调用路径 | 保留的平台职责 |
| --- | --- | --- |
| iOS、iPadOS 和 macOS App Store | [AppleMusic.cpp](../Qt/appstore/MusicKit/AppleMusic.cpp) → [Bridge.swift](../Qt/appstore/MusicKit/Bridge.swift) → 原生 MusicKit | 系统授权、订阅、MusicKit 对象、系统队列与中断、系统翻译 |
| Windows 社区版 | 后台播放服务 → [WebMusic](../Qt/community/MusicKitJS/WebMusic.cpp) → [WebView2 宿主](../Qt/community/MusicKitJS/WindowsHost.cpp) → [MusicKit JS](../Qt/community/MusicKitJS/web/bridge.mjs) | 官方登录窗口、独立用户数据目录、令牌更新和 WebView2 播放 |
| macOS 社区版 | 后台播放服务 → [WebMusic](../Qt/community/MusicKitJS/WebMusic.cpp) → WebKit 宿主 → [MusicKit JS](../Qt/community/MusicKitJS/web/bridge.mjs) | 官方登录窗口、站点数据、令牌更新、WebKit 播放。译文取自歌词源 |

两版分别持有会话和缓存。社区版不编译 Swift，商店版不打包网页、WebKit 辅助进程或社区版文案。关闭 `RHINE_ENABLE_MUSICKIT_JS` 的社区版、未启用 Apple Music 的平台和独立的 Siren 测试渠道不会装配该来源。社区版的连接、断开和音频诊断见 [MusicKit JS](../Qt/community/MusicKitJS/README.md)。

## 修改时应保持的契约

- **目录和详情**　适配器输出允许的 SDK 字段。[Catalog](../Qt/apple-music/Catalog.cpp) 统一生成来源、键、喜爱歌单标识、详情曲目和 ID。专辑跳转依赖 `albumID`。详情保留重复项及曲序。[分页和喜爱歌单规则](../Qt/apple-music/CatalogRules.h) 由原生请求和 Qt 目录层直接共用。分页按服务端原始行数 `rawCount` 推进。原生优先使用服务端游标，只有总数时按原始条数补齐。社区版推荐页按组计数。个人资料库、后台索引和导入各自保留首批给出的总数，只在游标连续时沿用。过滤后的条数不能用作下一页偏移。
- **歌词、百科、评论**　[SongInfo](../Qt/apple-music/SongInfo.cpp) 复用 [录音匹配](../Qt/apple-music/Recording.cpp) 和 [歌词解析](../Qt/apple-music/Lyrics.cpp)。自动模式依次请求 AMLL、LRCLIB、网易云，手选只请求指定来源。只向第三方传必要的公开歌曲字段。取消旧歌词时，评论或百科仍需要的搜索可以继续。
- **缓存**　[ResponseStore](../Qt/apple-music/ResponseStore.h) 管理准入、有效期及内存预算。[原生](../Qt/src/AppleResponseCache.h) 和 [社区](../Qt/community/MusicKitJS/WebResponseCache.cpp) 各自管理并发请求、账号代次及失效。保留旧键、作用域和版本。歌词按来源隔离 24 小时，普通详情 5 分钟，资料库歌单有修改时间时 5 分钟、无修改时间时 30 秒。读取资料库歌单缓存前要在当前会话确认列表。个人列表、搜索、评论及百科不落盘。
- **收藏和歌单**　[Mutation](../Qt/apple-music/Mutation.cpp) 验证操作并调用 SDK。已受理的收藏只读回确认，超时或状态未知不能重放写操作。iOS 原生移除和排序由 [PlaylistEdit](../Qt/apple-music/PlaylistEdit.cpp) 对照服务端及系统快照，Swift 保留实际的 `Playlist.Entry`。冲突、缺项或无法区分重复曲目时不提交编辑。
- **导入**　[ImportSession](../Qt/src/AppleImportSession.cpp) 绑定当前音源和账号。[PlaylistImport](../Qt/apple-music/PlaylistImport.cpp) 在工作线程解析分享数据、匹配和去重。用户提交的分享文案会发送给 [Playlist Out](../Qt/apple-music/PlaylistOut.cpp)。适配器只接收限定的读写命令。取消不能撤回已提交的写入，迟到的收据不得继续处理下一首。401 和 403 都会停止当前任务。开发者凭证到期和单项访问被拒都不会主动清除用户会话。
- **播放**　Qt 维护用户队列。原生 `ApplicationMusicPlayer` 和社区版 MusicKit JS 各自负责受保护音频与状态回报。不得将目录最高音质作为实测输出格式。UI、诊断和修改能力按实际后端判断。

## 离线验收

在同一台 Mac 的仓库根目录准备两种发行版。普通桌面回归、来源专项测试和签名审计均使用实际构建产物。

```sh
npm run build
npm test
RHINE_DISTRIBUTION=appstore npm run build
node scripts/check-distribution.cjs output/appstore/mac-build "output/appstore/Track 0.app"
python3 scripts/testing/apple-music.py
```

[专项脚本](../scripts/testing/apple-music.py) 从 Ninja 导出社区版、商店版和 Mock 主程序的实际依赖，检查两套 SDK、导入和写入的构建隔离。脚本在 `output/test-results/apple-music` 保存合成契约、原始采样、缓存检查结果、HUD 图片和 JUnit。重构前把报告复制到另一个目录，重构后以 `--compare` 指向保留的 `baseline.json`。该选项要求环境匹配，检查截图、缓存有效期、项目完整性和同机 P95 增幅。超过 5% 时保留原始结果，控制负载复测。共享 CI 执行器使用独立的绝对上限。

`normalize` 计时只覆盖 SDK 字段投影。`catalog_page_ns` 单独测量 Qt 解码 50 首并构建详情。两项都不包含网络、设备出声时间或 DRM。HUD 图片覆盖明暗主题的歌曲与专辑页，原生 Mock 不提供评论。离线测试使用合成数据、模拟宿主及临时存储，不得弹出真实授权或访问个人资料库。

正式提交前仍需用授权设备核验真实登录、恢复、订阅整曲播放、打断与跨设备同步。真实账号新增测试只使用塞壬唱片-MSR、HOYO-MiX、铁痕电台-MSR。写入测试须有授权、可清理的临时对象和明确的清理步骤。
