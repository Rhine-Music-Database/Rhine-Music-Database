# Rhine Music Lab

独立的 macOS MusicKit JS v3 验证工具。它用 WKWebView 运行一份可在浏览器对照的网页，无需启动 Rhine 主程序、Qt、MusicBridge、Node 服务器或本机 Music.app。主程序的构建和测试见[社区版 Apple Music](../../Qt/community/MusicKitJS/README.md)。

## 直接运行

在仓库根目录打开本机已构建的应用。

```sh
open "output/music-lab/Rhine Music Lab.app"
```

如果是新检出或使用另一台 Mac，先执行以下命令。需要 macOS 14.4 或更高版本、包含 macOS SDK 和 Clang 的 Xcode 或 Command Line Tools。默认按本机架构构建，使用本机临时签名，产物放在已忽略的 `output/music-lab/` 中。没有 Developer ID 签名或公证。

```sh
tools/musickit-js-lab/build-mac.zsh
open "output/music-lab/Rhine Music Lab.app"
```

正常打开时，工具从本机页面向 `https://musickit.mikequ.top/api/musickit/token` 发送不带凭据的空 POST，取得 Developer Token 后自动加载官方 SDK 并初始化。页面显示到期时间后可搜索或点 **登录 Apple Music**。失败时可点 **重新连接**，或查阅 [EdgeOne 部署说明](EDGEONE.md)。

点 **检查官方 SDK** 会联网加载 [Apple 托管的 MusicKit JS v3](https://js-cdn.music.apple.com/musickit/v3/docs/index.html?path=/story/get-started--page)，无需账号和令牌。看到“已加载”仅证明脚本和初始化事件可用。侧栏“加密媒体接口”检查 `navigator.requestMediaKeySystemAccess` 是否存在，不请求媒体许可。

自动取得的令牌在 v6 服务上有效 72 小时，旧服务签发的令牌有效一小时。到期前五分钟，若无队列、播放或未完成操作，工具会在同一临时数据存储中重载页面并重新取令牌。已有队列时推迟到停止并清空后，也可在空闲时点 **更新开发者令牌**。重载会清空当前列表，不主动撤销 Apple 授权。长队列有可能跨过到期时间，不能保证连续播放。手动令牌不参与自动续期。

## 已登录时复验签发和授权

保持当前验证窗口打开。使用 Node.js 20 或更高版本在仓库根目录执行以下命令，可独立检查线上签发和 Apple 验签。命令不接触窗口中的账号，也不会重载页面。

```sh
node tools/musickit-js-lab/check-signer.mjs
```

在窗口中确认已授权。空闲时记录令牌到期时间，跨过一分钟后点 **更新开发者令牌**。检查到期时间推进、已授权状态恢复、没有弹出登录窗口。若有队列，更新会被推迟。停止会清空当前临时队列。仅在愿意丢弃队列时使用停止按钮。

本次登录验证副本还在每次恢复后检查了 [Apple 的用户地区接口](https://developer.apple.com/documentation/applemusicapi/get-a-user%27s-storefront)。普通版本不会自动查询个人接口。若希望在普通版自行复核个人访问权限，可在授权后主动点 **我的歌单**。不要用 ⌘R 测试换新，它会重建临时网站存储。

## 带账号测试

### 1. 自动获取失败时可选用手动令牌

已有适用的开发者 JWT 时可以直接使用。若设置了 `origin`，必须包含 `http://127.0.0.1:18769`，不要改成 localhost、其他端口或多加尾部斜杠。

没有令牌时，由具备权限的开发者在 Apple Developer 中[创建 Media ID 与启用 MusicKit 的 Media Services 密钥](https://developer.apple.com/help/account/capabilities/create-a-media-identifier-and-private-key/)，按 [Apple 开发者令牌说明](https://developer.apple.com/documentation/applemusicapi/generating-developer-tokens)签发。商店版的证书、provisioning profile 和普通的 App Store Connect API 密钥不能代替该密钥。

可选的 [token.mjs](token.mjs) 只使用 Node 内置模块，建议 Node 22 或更新版本。把下面的示例 Team ID、Key ID 和私钥路径换成自己的值，私钥保留在仓库外。命令不会上传私钥。

```sh
node tools/musickit-js-lab/token.mjs TEAMID1234 "/path/AuthKey_ABC123DE45.p8" | pbcopy
```

文件名为 `AuthKey_…` 或 `musickit_AuthKey_…` 时会自动识别 Key ID。文件改过名时，可把 Key ID 作为最后一个参数。

```sh
node tools/musickit-js-lab/token.mjs TEAMID1234 "/path/my-media-key.p8" ABC123DE45 | pbcopy
```

签发的 JWT 只绑定上述来源，一小时后到期。命令拒绝将 JWT 直接打印到交互式终端。`pbcopy` 会覆盖系统剪贴板，请留意剪贴板历史和跨设备同步，使用完后覆盖令牌。**不要把私钥、密码、验证码或用户令牌粘贴到工具、聊天或日志里。**

### 2. 验证目录和个人权限

1. 已自动连接时直接继续。手动模式下展开 **手动使用开发者令牌**，粘贴 Developer Token，点 **初始化**。输入框随即清空，Apple 负责验证签名。
2. 搜索一个歌名。可以单独验证开发者令牌、地区替换和目录 API。未授权时工具禁止开始播放。[SDK 未指定地区时默认使用美国区](https://js-cdn.music.apple.com/musickit/v3/docs/index.html?path=/story/reference-javascript-api--page)。授权后如果商店地区发生变化，工具清空旧结果并保留搜索词，请重新搜索。
3. 点 **登录 Apple Music**，在 Apple 的授权窗口完成操作。登录前核对弹窗标题中显示的 Apple 域名。可以先取消一次，再点按钮重试。
4. 依次试 **资料库歌曲**、**我的歌单 → 查看歌曲**。只读每项查询的前 12 条，过滤不支持的媒体类型。没有明确目录关联的曲目不能起播。本工具不创建、修改或删除歌单，不修改收藏。

### 3. 确认实际播放

选两首以上可播的长歌曲，在第一首旁点 **从此播放**。SDK 最多收到所选歌曲和其后 3 首不同的目录歌曲。如果 SDK 过滤了所选项，工具拒绝自动改播别的歌曲。需要用户手势时，直接点页面播放按钮。

- 核对耳朵听到的内容、标题、播放器时长和目录时长。选择时长超过 3 分钟的歌，先自然播放超过 90 秒，再定位到 2 分钟之后继续听，最后等它自然切歌。
- 分别试暂停、继续、拖动、上下首、音量和停止。测试后台时注意实际声音和恢复后的时间，隐藏窗口可能使事件采样变稀。
- “最长连续推进”同时受播放位置与单调时钟约束，跳转、暂停、长时间丢样会中断计数。当前歌曲和最近一首有至少一秒证据的歌曲分开记录。它只提供辅助证据，无法代替听感、自然切换或订阅核验。
- 点 **复制脱敏诊断**。导出宿主、接口状态、授权布尔值、播放状态、时长、连续进度和最近 50 条事件的时间、代码及操作耗时。没有 JWT、原始异常、URL、搜索词、歌单 ID、曲名和账号。复制失败时可手动复制文本框内容。
- Apple 可能把实际播放计入收听历史或推荐。请在测试结束后停止播放，按需点 **断开授权**。[unauthorize](https://js-cdn.music.apple.com/musickit/v3/docs/index.html?path=/story/user-authorization--page) 会使当前 Music User Token 失效。

## 宿主对照和恢复

| 操作 | 实际效果 |
| --- | --- |
| 页面 **重置页面** | 重新载入页面，自动请求新的开发者令牌。同一网站数据存储内仍可能恢复已有授权 |
| 菜单 **重置临时会话** ⌘R | 关闭弹窗，重建 WKWebView 和非持久网站数据存储。清除本机临时状态，不代替主动撤销 |
| 菜单 **在默认浏览器中对照** ⌘B | 确认后仅打开同一 URL，不带凭据。也可在 Safari 无痕窗口手动打开 `http://127.0.0.1:18769/`。保持 Mac 工具运行，等待自动连接并在浏览器单独授权。先停止另一个客户端，避免设备冲突 |
| 退出 ⌘Q | 关闭宿主和本机回环服务。外部浏览器有独立的存储和播放状态，须另行停止、撤销授权并关页 |

应用只在 `127.0.0.1:18769` 响应四个静态文件，校验 Host 和请求方法，不提供令牌端点。WKWebView 使用临时会话，原生消息桥只接收主页面的一条 `ping` 检查。浏览器可能持久保存该来源的凭据，优先使用无痕窗口，退出工具后不要重新访问这个端口或在来历不明的同源页面输入令牌。加载官方 SDK 后，Apple 的脚本会按其服务需要与 Apple 通信。

| 现象 | 优先检查 |
| --- | --- |
| 端口被占用 | 退出旧实例。可运行 `lsof -nP -iTCP:18769 -sTCP:LISTEN` 查看监听者。工具不会改端口或载入别的进程返回的页面 |
| SDK 未加载、CSP 拦截 | 检查到 Apple CDN 的连接。记录脱敏指令名，在浏览器对照。不要关闭浏览器安全策略 |
| `EDGE_*` | 核对[部署版本、服务变量和跨域配置](EDGEONE.md#发布后检查)。可以单独检查 SDK 或使用手动令牌排查 |
| `TOKEN_*`、401 | 核对 Team ID、Key ID、Media Services 密钥、时钟、精确来源和过期时间。用户授权过期请重新授权 |
| 403、取消或无弹窗 | 主动点击授权，核对账号资料库权限、地区、曲目限制和浏览器弹窗设置。必要时重置临时会话 |
| 只有试听、DRM 或媒体错误 | 同一账号、同一来源、同一曲目分别测 Safari 和 WKWebView，核对订阅、设备冲突、输出设备。保留脱敏错误码和系统版本 |
| 操作超时 | 为防止迟到回调污染下一轮，页面暂停新操作。先停止或断开，再重置临时会话 |

## 自动复验

先退出图形界面，让测试独占端口。在仓库根目录按顺序执行。`--probe` 和 `--probe-edge` 会联网，后者需要已部署的签发服务。其余检查使用本机资源。以下命令均不登录账号或播放媒体。

```sh
node --test tools/musickit-js-lab/tests/*.test.mjs
tools/musickit-js-lab/build-mac.zsh
lab="output/music-lab/Rhine Music Lab.app/Contents/MacOS/RhineMusicLab"
"$lab" --self-test
"$lab" --self-test --dark --narrow
tools/musickit-js-lab/tests/mac-ui.zsh
"$lab" --probe
"$lab" --probe-edge
```

- `--self-test` 在真实 WKWebView 中检查页面、主 frame 桥、布局和安全上下文。离线时 `sdk=no` 属于预期。`--probe` 还加载 Apple 官方脚本，成功时 `sdk=yes`。两者都单独显示 EME 接口是否存在。
- `--probe-edge` 以真实客户端请求 EdgeOne，配置 SDK，再访问 [Apple 公开地区接口](https://developer.apple.com/documentation/applemusicapi/get-a-storefront)。依次检查 `edge=yes`、`configured=yes` 和 `appleApi=yes`，无需访问个人数据。
- 三种自检命令均可加 `--snapshot /absolute/path/unused-name.png`，仅保存无账号的页面。目标目录须存在，已有文件不会被覆盖。
- [页面交互测试](tests/mac-ui.zsh) 拷贝已构建应用到临时目录，只在副本注入模拟 SDK，用真实 WebKit 触发页面按钮并断言 UI 状态。用例包括签发失败重试、延迟续期、取消授权、受限条目、切歌、暂停、定位、请求中停止、授权失效、过期响应、清理失败和脱敏。正式实验包不包含测试模块与签发脚本。
- 本机自检只证明本工具在所测 Mac 上的基础行为。真实账号、Safari 对照、受保护整曲播放和 Windows WebView2 需要各自留下独立证据。

## 界面取舍

用系统字体、标签和状态文本，运行环境与播放操作分区，窄窗将主要操作移到前面。浅色、深色跟随系统，按 [Apple HIG 的外观建议](https://developer.apple.com/design/human-interface-guidelines/dark-mode) 检查两种模式（`dark-mode.md › Best practices`，原文 “Ensure that your app looks good in both appearance modes.”）。密钥帮助默认折叠，遵循 [Apple HIG 的视觉层级建议](https://developer.apple.com/design/human-interface-guidelines/layout)（`layout.md › Visual hierarchy`，原文 “Use progressive disclosure to make layouts cleaner and easier to interact with.”）。
