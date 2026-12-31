# Track 0 隐私政策

[English version below](#track-0-privacy-policy)

更新于 2026-12-30，适用于 iPhone、iPad 和 Mac 的 App Store 版本。

Track 0 由 Rhine Music Database 项目维护者开发。隐私问题、数据请求或投诉请联系
[2656511946@qq.com](mailto:2656511946@qq.com)。

开发者不运营用户账号或数据接收服务器，不出售个人信息，不使用广告、跨应用跟踪、分析或第三方崩溃上报工具。
**播放和查看歌曲时，应用可能自动向独立的第三方服务发送歌曲信息。** 即使没有打开评论页，歌曲档案也可能请求热门评论。

## Apple Music 与系统权限

授权后，应用通过 MusicKit 检查订阅，搜索和播放歌曲，读取资料库、最近播放、歌单和收藏。
你主动操作时，应用可修改收藏和资料库、创建或管理歌单、增删曲目。更改可能同步至其他设备。
Apple 处理账号授权、音乐服务和封面请求，详见 [Apple 隐私政策](https://www.apple.com/legal/privacy/)。
应用不要求输入 Apple ID 或密码。

可在系统设置的“隐私与安全性”中撤销媒体与 Apple Music 权限。在应用的音源设置中断开连接会停止播放，
不会退出系统账号、撤销系统权限或撤回已同步的修改。iOS 和 iPadOS 媒体组件含相机接口，
因此安装包包含相机用途说明。应用不请求相机访问，不拍照或录像。拒绝相机权限不影响播放。

## 网络请求

| 功能 | 第三方网络来源和发送的数据 |
| --- | --- |
| 歌词和已有译文 | 自动模式先用 Apple Music 歌曲目录 ID 查询歌词数据库及其镜像。未找到时，依次向其他歌词服务发送歌名、歌手或歌曲别名进行匹配，按需使用匹配后的歌曲 ID 获取歌词和译文。部分服务还会收到应用公开注册标识。 |
| 歌曲百科、评论和回复 | 应用向提供歌曲资料和评论的网络来源发送歌名、歌手或别名以匹配歌曲。后续请求包含匹配后的歌曲 ID，按需包含评论 ID、排序和分页参数。 |
| 外部歌单导入 | 点击开始导入后，应用会把去除首尾空白的完整分享文案或链接作为网址查询参数发给第三方歌单解析服务 Playlist Out，同时发送应用标识、版本和平台标记。 |

手动指定歌词来源后，应用只向该来源查询歌词。百科和评论仍会独立查询。
应用没有单独关闭全部在线查询的选项。补充翻译使用设备已安装的系统语言包，不向外部翻译服务发送歌词。

导入时请只粘贴公开链接，勿包含个人信息、口令或访问令牌。解析后的曲目信息用于搜索 Apple Music，
再按你选择的目标写入歌单或收藏。应用不会主动向上述第三方附加 Apple 账号凭据。

服务商能看到 IP 地址、请求时间、请求内容和客户端标识，可能在境外处理并保留日志。
其留存期限和用途由各服务商决定，开发者不能查看或删除其记录。访问隐私政策和项目链接也会连接相应网站。
参见 [GitHub 隐私声明](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement)。

## 本机数据与删除

本机保存偏好设置、搜索和播放历史，以及歌曲资料、封面、歌词和译文等缓存。缓存会过期或被替换，
历史和偏好可持续保留至你清除相应数据为止。可在“设置 → 存储”分别清除缓存和历史。
清除本机数据不删除 Apple Music 资料库或第三方服务日志。如需处理这些记录，请联系对应服务商。
本应用不面向儿童。政策变更会在此页公布并更新日期。

---

# Track 0 Privacy Policy

Updated December 30, 2026. Applies to the App Store versions for iPhone, iPad and Mac.

Track 0 is developed by the maintainer of the Rhine Music Database project. For privacy questions,
requests or complaints, contact [2656511946@qq.com](mailto:2656511946@qq.com).

The developer runs no user account or data collection server, sells no personal data and uses no ads,
cross-app tracking, analytics or third-party crash reporting. **Playing or viewing a song can automatically
send song information to independent services.** Song details may load popular comments before you open comments.

## Apple Music and permissions

With permission, Track 0 uses MusicKit to check subscriptions, search and play music, and read your library,
recent plays, playlists and favorites. At your request it can change library items and favorites, create or
manage playlists and add or remove tracks. Changes may sync to other devices. Apple handles authorization,
music services and artwork requests under the [Apple Privacy Policy](https://www.apple.com/legal/privacy/).
Track 0 does not ask you to enter your Apple ID or password.

Revoke Media & Apple Music access in system Privacy & Security settings. Disconnecting in the app stops playback.
It leaves your system account, permissions and synced changes intact. The iOS and iPadOS media component
includes camera interfaces, so the bundle includes a camera usage description. The app does not request camera
access or capture photos or video. Denying camera access does not affect playback.

## Network requests

| Feature | Third-party services and data sent |
| --- | --- |
| Lyrics and existing translations | Automatic mode first queries a lyrics database and its mirrors using the Apple Music catalog song ID. If no lyrics are found, the app tries other lyric services in sequence using the title, artist or alternate title. It may use the matched song ID to retrieve lyrics and translations. Some requests include a public app registration ID. |
| Song facts, comments and replies | The app sends the title, artist or alternate title to a third-party music information and comment service to match the song. Subsequent requests include the matched song ID and, as needed, comment IDs, sorting and pagination parameters. |
| External playlist import | When you start an import, the app sends the full pasted text or link with surrounding whitespace trimmed as a URL query parameter to the third-party playlist parser Playlist Out, together with the app ID, version and platform labels. |

Selecting a lyric source limits lyric queries to that source. Song facts and comment requests remain independent.
There is no separate switch for all online lookups.
Supplemental translation uses installed system language packs without sending lyrics to an external translator.

Paste only public links. Exclude personal information, passwords and access tokens. Imported track information
is used to search Apple Music and write to your chosen playlist or favorites. The app does not attach Apple
account credentials to these third-party requests.

Providers can see your IP address, request time, request contents and client identifiers. They may process
requests abroad and retain logs. Each provider determines its retention and use. The developer cannot access
or delete those logs. Opening this policy or project links also contacts the respective sites.
See the [GitHub Privacy Statement](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement).

## Local storage and deletion

The device stores preferences, search and playback history, and caches including song metadata, artwork,
lyrics and translations. Caches expire or are replaced. Preferences and history may remain until cleared.
Use Settings → Storage to clear caches and history separately. Clearing local data leaves the Apple Music
library and third-party logs intact. Contact the relevant provider about those records. The app is not
directed at children. Changes to this policy will appear here with a new date.
