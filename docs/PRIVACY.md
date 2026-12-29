# Rhine Music Database 隐私政策

[English version below](#rhine-music-database-privacy-policy)

最后更新：2026-12-29。适用范围：App Store 上的 Rhine Music Database（iPhone 与 iPad）。

## 简要说明

开发者不运营账号系统或数据服务器，不收集你的个人信息，不做广告、跟踪、统计分析或崩溃上报。应用为显示歌词、歌曲分类和评论，会把歌曲信息发给几个独立的第三方公开服务，范围见第 3 节。

## 1. 开发者与联系方式

- 开发者：Rhine Music Database 项目维护者（[GitHub 项目](https://github.com/Rhine-Music-Database/Rhine-Music-Database)）。
- 联系邮箱：2656511946@qq.com。隐私问题、数据请求和投诉都可以发到这里。

## 2. 在你的设备上处理的数据

### 2.1 媒体权限与 Apple Music

连接 Apple Music 时，iOS 会询问“媒体与 Apple Music”权限。授权后，应用通过 Apple 的 MusicKit 完成这些操作：

- 搜索 Apple Music 曲库，播放歌曲。
- 读取你的资料库、歌单、收藏、最近播放和订阅状态。
- 在你主动操作时写入资料库：喜欢歌曲，添加专辑、歌单或艺人，创建或重命名歌单，增删歌单中的歌曲。写入需要开启“同步资料库”。

这些请求由 iOS 和 Apple 的服务器处理，适用 [Apple 隐私政策](https://www.apple.com/legal/privacy/)，开发者看不到内容。应用不保存你的 Apple ID、密码或用户令牌，应用内没有 Apple 开发者密钥。

### 2.2 本机保存的数据

以下数据只保存在你的设备上，不会上传：

- 搜索历史和播放历史（“本机历史”）。
- 界面与播放设置。
- 可重建的缓存：结构化数据、图片和歌词。

### 2.3 清除数据

- 清除缓存：设置 → 存储 → 清除缓存。
- 清除历史：设置 → 存储 → 清除历史。
- 断开 Apple Music：设置 → 音源 → 断开 Apple Music。播放会停止，本机当前账号的界面状态会被清除。系统里的媒体账号不会退出。
- 撤销系统权限：iOS 设置 → 隐私与安全性 → 媒体与 Apple Music → 关闭 Rhine Music Database。
- 删除应用会同时删除全部本机数据。

## 3. 发往第三方服务的数据

下面几项是应用唯一会把信息发给开发者与 Apple 之外的服务的情况。这些服务由独立的第三方运营，开发者无法访问它们的日志。

### 3.1 歌词、歌曲分类和评论

播放 Apple Music 歌曲时，自动模式依次查询以下歌词来源。为单曲指定来源后，歌词只从所选服务查询。

1. 把歌曲的 Apple Music 目录 ID（一串数字）放进网址，依次请求 AMLL TTML DB 的三个社区镜像和 GitHub 上的原仓库。有一个返回歌词就停止，后面的不再请求。
2. 以上都没有歌词时，把歌名和歌手发给 LRCLIB 搜索。
3. 以上仍未命中时，把歌名和歌手发给网易云音乐搜索，并用匹配到的歌曲 ID 获取歌词与翻译。

歌曲档案也会独立使用歌名和歌手匹配网易云歌曲，读取分类信息和热门评论预览。浏览评论和回复时还会发送网易云评论 ID、排序和分页参数。这些请求与歌词来源选择相互独立。

| 服务 | 域名 | 发送内容 |
| --- | --- | --- |
| AMLL 社区镜像 | amlldb.bikonoo.com | 歌曲目录 ID |
| AMLL 社区镜像 | amll.mirror.dimeta.top | 歌曲目录 ID |
| AMLL 社区镜像 | amll-ttml-db.gbclstudio.cn | 歌曲目录 ID |
| GitHub 原仓库 | raw.githubusercontent.com | 歌曲目录 ID |
| LRCLIB | lrclib.net | 歌名、歌手 |
| 网易云音乐 | music.163.com | 歌名、歌手、网易云歌曲及评论 ID、排序和分页参数 |

请求里还有应用名称与版本（`RhineMusicDatabase/1.0`）。给 LRCLIB 的请求另带应用的公开注册标识。请求不带 Apple 凭据、账号、设备标识或广告标识，也不把 Cookie 写入磁盘，不跟随重定向。

对方服务器在处理连接时必然看到你的 IP 地址、请求时间和请求内容。它们的日志保存期限、用途和服务器所在地由各自运营者决定，开发者无法查看或删除。截至本页更新日期，开发者没有找到三个社区镜像公布的保存期限。LRCLIB 通过 Cloudflare 提供服务，并按 IP 地址限流。GitHub 的处理方式见 [GitHub 隐私声明](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement)。这些服务可能位于你所在国家或地区之外。

目前应用没有单独关闭歌词查询的开关。要避免向上述服务发送信息，可在断网状态下使用。

### 3.2 歌词翻译

翻译使用 iOS 自带的翻译功能，在设备上完成，歌词文本不会上传。只有系统已经安装对应语言包时才会翻译，应用不会触发语言包下载。

### 3.3 均衡器耳机配置

在均衡器里选择某款耳机的预设时，应用从 GitHub（raw.githubusercontent.com，AutoEq 项目的固定版本）下载该型号的参数文件。网址里包含耳机型号名称。GitHub 会看到你的 IP 地址。

### 3.4 封面

专辑封面通过 Apple 返回的图片地址加载，请求发往 Apple 的服务器。

## 4. 应用不做的事

- 不含广告，不做跟踪，不使用统计分析或崩溃上报工具。App Store 版本没有自动更新、插件和应用内购买。
- 不读取位置、联系人、照片、麦克风或摄像头。应用只申请“媒体与 Apple Music”这一项权限。
- 不出售或出租任何信息。

## 5. 保存期限、你的权利与儿童

- 本机数据保存到你清除或删除应用为止。
- 开发者不持有可识别你的个人数据，没有服务器账号可供删除。第 3 节中第三方服务器上的记录，需要向对应服务运营者提出请求。
- 如果你认为开发者持有你的信息，请发邮件到上面的地址，说明情况。
- 应用不面向儿童收集信息，也不向任何人收集信息。

## 6. 政策变更

政策变化时，开发者会修改本页并更新日期。历史版本可在 GitHub 的提交记录中查看。

---

# Rhine Music Database Privacy Policy

Last updated: 2026-12-29. Applies to Rhine Music Database on the App Store (iPhone and iPad).

## Summary

The developer runs no account system or data server. The developer does not collect your personal information, and the app has no advertising, tracking, analytics or crash reporting. To show lyrics, song categories and comments, the app sends song information to a few independent third-party public services. Section 3 lists them.

## 1. Developer and contact

- Developer: the maintainer of the Rhine Music Database project ([GitHub project](https://github.com/Rhine-Music-Database/Rhine-Music-Database)).
- Contact: 2656511946@qq.com. Send privacy questions, data requests and complaints here.

## 2. Data handled on your device

### 2.1 Media permission and Apple Music

When you connect Apple Music, iOS asks for the "Media & Apple Music" permission. After you allow it, the app uses Apple's MusicKit to:

- Search the Apple Music catalog and play songs.
- Read your library, playlists, favorites, recently played items and subscription status.
- Write to your library only when you ask: like a song, add an album, playlist or artist, create or rename a playlist, add or remove songs in a playlist. Writing needs Sync Library to be on.

iOS and Apple's servers handle these requests under the [Apple Privacy Policy](https://www.apple.com/legal/privacy/). The developer cannot see them. The app does not store your Apple ID, password or user token, and it contains no Apple developer key.

### 2.2 Data stored on your device

This data stays on your device and is never uploaded:

- Search history and play history ("local history").
- Interface and playback settings.
- Rebuildable caches: structured data, images and lyrics.

### 2.3 Clearing data

- Clear caches: Settings → Storage → Clear Cache.
- Clear history: Settings → Storage → Clear History.
- Disconnect Apple Music: Settings → Sources → Disconnect Apple Music. Playback stops and the app clears the interface state of the current account. Your system media account stays signed in.
- Revoke the system permission: iOS Settings → Privacy & Security → Media & Apple Music → turn off Rhine Music Database.
- Deleting the app deletes all data stored on the device.

## 3. Data sent to third-party services

These are the only cases where the app sends information to a service other than the developer and Apple. Independent third parties run these services, and the developer cannot access their logs.

### 3.1 Lyrics, song categories and comments

Automatic mode checks the following lyric sources in order. Selecting a source for a song limits lyric requests to that service.

1. It puts the song's Apple Music catalog ID (a string of digits) in the URL and asks three AMLL TTML DB community mirrors and then the upstream GitHub repository. It stops at the first one that returns lyrics.
2. If none has lyrics, it sends the song title and artist to LRCLIB for a search.
3. If neither matches, it sends the song title and artist to NetEase Cloud Music for a search and fetches lyrics and translations by the matched song ID.

Song details independently use the title and artist to match a NetEase song and load categories and a preview of popular comments. Browsing comments and replies also sends NetEase comment IDs, sort order and pagination parameters. The lyric source selection does not affect these requests.

| Service | Domain | Data sent |
| --- | --- | --- |
| AMLL community mirror | amlldb.bikonoo.com | Song catalog ID |
| AMLL community mirror | amll.mirror.dimeta.top | Song catalog ID |
| AMLL community mirror | amll-ttml-db.gbclstudio.cn | Song catalog ID |
| GitHub upstream repository | raw.githubusercontent.com | Song catalog ID |
| LRCLIB | lrclib.net | Song title, artist |
| NetEase Cloud Music | music.163.com | Song title, artist, NetEase song and comment IDs, sort order and pagination parameters |

Requests also carry the app name and version (`RhineMusicDatabase/1.0`). Requests to LRCLIB also carry the app's public registration ID. Requests carry no Apple credentials, account, device identifier or advertising identifier. The app writes no cookies to disk and follows no redirects.

When a server handles a connection it necessarily sees your IP address, the request time and the request content. Each operator decides how long it keeps logs, what it uses them for and where its servers are. The developer cannot view or delete them. As of the update date above, the developer found no retention period published by the three community mirrors. LRCLIB is served through Cloudflare and rate-limits by IP address. See the [GitHub Privacy Statement](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement) for GitHub. These services may be outside your country or region.

The app has no separate switch to turn lyrics lookup off. To avoid these requests, use the app offline.

### 3.2 Lyrics translation

Translation uses the translation feature built into iOS and runs on your device. Lyrics text is not uploaded. The app translates only when the language pack is already installed on your system, and it never triggers a language pack download.

### 3.3 Equalizer headphone presets

When you pick a headphone preset in the equalizer, the app downloads that model's parameter file from GitHub (raw.githubusercontent.com, a pinned version of the AutoEq project). The URL contains the headphone model name. GitHub sees your IP address.

### 3.4 Artwork

Album artwork loads from image addresses that Apple returns. Those requests go to Apple's servers.

## 4. What the app does not do

- No ads and no tracking. No analytics or crash-reporting tools. The App Store version has no auto-update, plugins or in-app purchases.
- It does not read location, contacts, photos, the microphone or the camera. The only permission it asks for is "Media & Apple Music".
- It does not sell or rent any information.

## 5. Retention, your rights and children

- Data on your device stays until you clear it or delete the app.
- The developer holds no data that identifies you and has no server accounts to delete. For records on the third-party servers in Section 3, send your request to the operator of that service.
- If you think the developer holds information about you, email the address above and explain.
- The app is not directed at children and collects information from no one.

## 6. Changes

When this policy changes, the developer edits this page and updates the date. Earlier versions are in the GitHub commit history.
