# macOS 社区版内置 Apple Music

这个目录实现社区版的 MusicKit JS v3 后端，使用现有 Qt 账号、资料库、收藏和播放队列。Apple Music 随应用构建，用户无需从市场安装插件。没有独立的 Windows 商店渠道。当前仅为 macOS 社区版构建 WebKit 宿主。App Store 版继续使用原生 MusicKit。

## 运行和连接

1. 完整退出其他社区版及其托盘播放服务，避免新界面连接到未包含此来源的旧进程。预览包沿用社区版应用标识及用户设置。
2. 新用户在引导的音乐平台列表选择 Apple Music。已有用户打开「设置 → 音乐来源 → 音乐平台」，选择 Apple Music 并点「连接 Apple Music」。切源会停止当前播放。
3. 点一次「连接 Apple Music」后，直接在 Apple 官方窗口完成登录和验证。关闭窗口就能取消。授权后会核验个人商店地区，成功后才会出现账号和个人资料库。
4. 在原来的搜索、我的音乐、发现和播放栏操作。资料库歌曲与喜爱歌曲分别维护。在播放设置中可以选择是否在喜爱或追加歌单时额外添加到资料库，两项默认关闭。
5. 歌词面板支持自动、AMLL、LRCLIB 和网易云音乐四种选择。同步歌词按源提供的时间逐行或逐字高亮，只显示来源自带的译文。歌曲详情显示网易云的百科、热门或最新评论和楼层回复。
6. F10 的音频诊断显示 `MusicKit JS → WKWebView → macOS 系统输出`、播放状态和进度。SDK 不提供实际设备格式，界面不会推测采样率。Apple Music 隐藏声学调音、自动过渡和外部播放器窗口设置，切回原音源会恢复适用的入口并保留原设置。
7. 「断开 Apple Music」清除社区版本机绑定和该音源的播放历史，并请求 SDK 退出。其他音源的历史保留。切换来源只停止宿主，切回时会尝试核验原会话。独立实验工具、社区版和 App Store 版不共享这份授权。

## 构建

沿用项目的 macOS Qt 6.12、Node 和 Python 环境，先按项目说明装好依赖。macOS 社区版默认包含内置 Apple Music。常规构建和测试均使用 `output/qt-build`，用户原有的音乐来源和登录偏好不变。

```sh
npm run build
```

可用 `RHINE_ENABLE_MUSICKIT_JS=OFF npm run build` 关闭一次，下次常规 npm 构建恢复默认。直接使用 CMake 时可传 `-DRHINE_ENABLE_MUSICKIT_JS=OFF`。已缓存旧值的构建目录可用 `-URHINE_ENABLE_MUSICKIT_JS` 恢复默认。使用项目现有部署流程组装 Qt 框架、资源、后台服务和宿主，嵌套签名后再签主应用。预览不需要本地 .p8。部署端见 [EdgeOne v5](../../../tools/musickit-js-lab/EDGEONE.md)。

## 代码与边界

- [CMakeLists.txt](CMakeLists.txt) 只注册 macOS 社区版目标。商店版继续使用原生库，未选择此来源时不会为其启动 WebKit 宿主。
- [WebMusicProvider.cpp](WebMusicProvider.cpp) 声明内置来源 `apple.web`。Qt 的 `Host` 在插件分发前处理它。引导和设置共用登录入口，歌单操作、喜爱动画、取消喜爱等待和队列推进沿用现有控制器。
- [WebMusic.cpp](WebMusic.cpp) 由后台播放服务持有，通过私有管道启动相邻的 `RhineMusicWebHost.app`。只接受列出的操作。切源、超时、用户取消以及旧代状态分别处理。目标程序不存在或中断时直接报错。
- [WebMusicHost.mm](WebMusicHost.mm) 在 WKWebView 中加载随包页面。基准来源固定为 `http://127.0.0.1:18769/` 以匹配当前签发配置，不启动回环服务器。框架、来源、弹窗导航和桥接消息都要检查。
- [bridge.mjs](web/bridge.mjs) 从 `https://musickit.mikequ.top/api/musickit/token` 取 Developer Token。仅在用户点击应用内连接入口后调用 `authorize()`，宿主页保持隐藏，每次连接最多创建一个 Apple 授权窗口。Music User Token 留在 WebKit。匿名浏览采用临时存储，明确授权后保留系统 WebKit 存储对应的随机 UUID。Qt 保留本机账号绑定、列表和会话，不传输 Apple 账号密码或两类令牌。
- [catalog.mjs](web/catalog.mjs) 归一化公开和个人数据。写入动作只在用户发起时执行，遇到部分成功或同步待确认时先刷新核对。程序不会自动重复提交。
- [WebResponseCache.cpp](WebResponseCache.cpp) 只处理 `apple.web`。歌词按歌曲和来源保存 24 小时，搜索和个人列表保存 30 秒，曲目、艺人和专辑详情保存 5 分钟。歌单详情有修改时间时保存 5 分钟，否则为 30 秒。内存预算为歌词 4 MiB、其余 12 MiB。已核验账号使用独立的 SQLite 命名空间，资料库歌单仅在本次列表确认后允许从磁盘恢复。搜索、个人列表、评论和百科只保留内存副本。手动刷新绕过缓存，修改资料库后作废目录，明确撤权或退出后清理两个专用命名空间。
- 网易云录音匹配未找到时保留 60 秒，网络错误不会写入负缓存。百科保存 5 分钟，评论和回复按排序和分页参数保存 30 秒。相同请求合并，切歌和停止中止过期歌词任务，保留百科或评论仍需要的搜索。每个播放服务最多同时发出 3 个网易云 API 请求，每个滚动秒最多启动 12 个，遇到 405、406、429 冷却 60 秒。以上是本应用的本地策略。
- [WebSongInfo.cpp](WebSongInfo.cpp) 通过 Qt 独立请求公开元数据。AMLL 只接收公开目录编号，LRCLIB 和网易云按歌名、艺人等公开信息检索。自动选择按 AMLL、LRCLIB、网易云顺序回退，手动选择只请求指定歌词来源。百科和评论使用网易云录音匹配。请求不带 Apple 令牌、资料库编号或账号 Cookie，不启动 Node 服务。社区版没有 Swift 系统翻译。
- [WebMusicDiagnostics.h](WebMusicDiagnostics.h) 只映射宿主回报的状态和时间。切换音源时按各自的后端生成诊断快照。
- [player.mjs](web/player.mjs) 每次只安装一首可核对的目录歌曲，Qt 持有队列。没有目录映射时报告不可播。若 SDK 需要用户手势，会打开继续播放按钮。到期前五分钟在空闲或曲目边界重新配置，保持原网站数据存储。

## 复验

以下命令从仓库根目录执行。最后一项需要给出包含宿主的 .app 路径，仅联网检查公开元数据和匿名拒绝行为，不登录、不写资料库、不请求音频。

```sh
node --test Qt/community/MusicKitJS/tests/*.test.mjs
ctest --test-dir output/qt-build --output-on-failure -R '^(community_musickit_js|qt_community_web_music|community_web_song_info)$'
node Qt/community/MusicKitJS/tests/check-public.mjs output/qt-build/RhineMusicDatabase.app
```

Qt 集成回归在临时目录启动独立的播放服务，使用真实本地 IPC，Apple 一端为同协议模拟宿主，单独生成在测试目录。JS 用例使用模拟 SDK 和时钟。歌词、录音匹配、评论及百科用合成数据回归。另实测了网易云的公开百科、热门和最新评论、翻页和回复。另在 Mac 上以空白档案验证了打包宿主直接打开一个 Apple 官方登录窗口，关闭后正确返回取消。真实 Apple 登录与两次手动换新已在[独立工具](../../../tools/musickit-js-lab/README.md)中验证。社区版预览仍需在实际账号上验收登录、重启恢复、到期换新、个人数据、写入和订阅整曲播放。

当前没有 Windows 宿主、系统订阅管理、歌单改名或移除、外部歌单导入、Apple 官方歌词、系统补译、离线音频、DSP 或无损规格保证。专辑、歌单和艺人支持发起添加喜爱，尚未实现取消。歌曲取消喜爱以 Apple 返回的喜爱标志为准，服务端未确认时不会报告同步完成。
