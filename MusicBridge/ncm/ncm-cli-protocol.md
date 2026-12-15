# ncm-cli 0.1.7 服务协议备忘

> 来源：桌面端（Linux）用真实账号 + 假 mpv 抓包；本文只记录**形状**，不记录任何凭证或签名 URL。

## 进程模型

| 角色 | 启动方式 | 说明 |
| --- | --- | --- |
| daemon | `node <ncm-cli>` + `NCM_DAEMON=1` | 监听 `~/.config/ncm-cli/player-daemon.sock` |
| controller | `node <ncm-cli> play --song … --bitrate 128 --player mpv` | 解析 URL、维护队列/下一步 |
| mpv | `mpv --no-video --really-quiet --input-ipc-server=~/.config/ncm-cli/mpv.sock --input-conf=~/.config/ncm-cli/mpv-input.conf --idle` | 播放器 |

`play` 在 daemon 已存在时**不会**重启 daemon，只会把 `playSong` 交给现有 controller。

## player-daemon.sock（行 JSON）

请求：`{"command":"<op>", ...}`；应答：`{"ok":true,...}` 或事件。

| 命令 | 应答/事件 |
| --- | --- |
| `getControllerInfo` | `{"ok":true,"hasController":true,"controllerType":"service"/"tui"}` |
| `subscribe` | controller 注册（role=controller） |
| `playSong {encryptedId,title?}` | `controllerCommand {command:{command:"playSong",...}, replyId}` |
| `play {url,title,coverImgUrl}` | controller 把解析出的 URL 发回 daemon |
| `getState` | `{"ok":true,"state":{"isPlaying":...,"isPaused":...,"timePos":...,"duration":...,"title":...,"hasSubscriber":...}}` |
| `pause`/`resume`/`stop` | `{"ok":true}`（stop 实际走 pause） |
| `seek {pos}` | `{"ok":true}` |
| `setVolume {vol}` | `{"ok":true}` |
| `next`/`prev` | `{"ok":true,"song":{"encryptedId":...,"title":...}}` |
| `getQueue` | controller 应答 `{"items":[...],"currentIndex":N}` |

controller 侧应答必须带 `replyId`：`{"replyId":"rN","ok":true,...}`。

## mpv IPC

只用到这些命令：

- `observe_property`：`time-pos`、`pause`、`duration`、`core-idle`、`user-data/ncm-control`
- `loadfile <url> replace`
- `set_property media-title/pause/volume/external-files`
- `seek <sec> absolute`
- `quit`

`mpv-input.conf` 只有两行：`NEXT/PREV set user-data/ncm-control next/prev`。

## 已观察到的 openapi

- `GET /openapi/music/basic/song/detail/get/v2`（`songId`、`withUrl`、`bitrate`、`trialScene`）
- `GET /openapi/music/basic/recommend/songlist/get/v2`（`limit`、`trialScene`）
- `POST /openapi/music/basic/play/data/record`（startplay/play）
- `GET /openapi/music/basic/song/lyric/get/v2`

## 兼容层目标

`MusicBridge/ncm/module.cjs` 把上面的形状收敛成 `/native/ncm/<operation>`：

| operation | 语义 |
| --- | --- |
| `status` | 版本/配置/登录态（不回传凭证） |
| `configure [appId, privateKey]` | 转发给 `ncm-cli config set` |
| `loginBegin/loginPoll/loginCancel` | 解析 `ncm-cli login` 输出里的二维码 |
| `logout` | `ncm-cli logout` |
| `console [cmd]` | 在已运行的兼容层 daemon 上执行真实 ncm-cli 子命令（输出经 parentPort 回传） |
