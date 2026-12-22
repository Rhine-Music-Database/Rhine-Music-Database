# CLI Agent 终端平台

`cli` 是行动模式（LiteMode）内置的终端型平台，不是第三方 `.rhineplugin`。它同时提供两类能力：一个受限于应用私有目录的 Node/npm 终端环境，以及通过 `ncm-cli` 兼容后端向现有资料库与播放入口提供数据的选项。

CLI 平台当前只在 Flutter LiteMode 中出现，Android 与 Linux 共用同一套 Dart 端口和 Node 实现；Qt FullMode 不加载该 descriptor。

## 1. 入口与组成

| 层 | 文件 | 职责 |
| --- | --- | --- |
| descriptor | [MusicBridge/lite/descriptors/cli.json](../MusicBridge/lite/descriptors/cli.json) | `cli` 能力表、栏目、默认音质与终端文案 |
| Dart 端口 | [lib/cli/cli_port.dart](../lib/cli/cli_port.dart) | 定义命令启动、轮询、输入、中断和兼容后端调用 |
| Dart 桥接 | [lib/cli/cli_bridge.dart](../lib/cli/cli_bridge.dart) | 经现有插件桥调用 `/native/cli/<operation>` |
| 兼容网关 | [lib/cli/cli_gateway.dart](../lib/cli/cli_gateway.dart) | 把 CLI 后端数据适配成现有 `ProviderGateway` |
| 界面 | [lite_cli_account_panel.dart](../lib/cli/lite_cli_account_panel.dart)、[lite_cli_terminal_page.dart](../lib/cli/lite_cli_terminal_page.dart) | 连接器说明、终端入口、ANSI 输出、输入与取消 |
| Node 实现 | [MusicBridge/cli/module.cjs](../MusicBridge/cli/module.cjs) | Shell、内置工具、npm 自举、路径限制与兼容后端 |
| Worker | [MusicBridge/cli/cli-worker.cjs](../MusicBridge/cli/cli-worker.cjs) | 在 Node Worker 内执行脚本/CLI，避免 Android `child_process.spawn` 限制 |

## 2. 终端环境

终端支持以下常用能力：

- Shell：引号、转义、多行输入、`$VAR`、`$?`、通配符、环境变量赋值、管道 `|`、`&&`、`||`、`;`，以及 `>`、`>>`、`<`、`2>`、`2>>`、`&>`、`2>&1` 重定向。
- 常用 Unix 命令：`ls`、`tree`、`find`、`cat`、`cp`、`mv`、`rm`、`grep`、`sed`、`curl`、`wget`、`sha256sum`、`chmod` 等；完整列表可在终端执行 `help`。
- Node/npm：`node`、`npm`、`npx` 可运行；首次使用 npm 时自举固定的 npm `10.9.4` 运行时。默认 registry 为 `https://registry.npmmirror.com`，可用 `RHINE_NPM_REGISTRY` 覆盖。
- npm 生命周期脚本默认禁用，包源码仍安装在隔离的 `plugin-data/cli` 目录。全局与项目内的 JavaScript CLI 均由 Worker 内执行，不依赖系统 `child_process`。
- 输出通过 `terminalStart` / `terminalPoll` 增量回传；终端支持 ANSI 控制序列与常见二维码字符图案显示，并可通过 `terminalWrite` 向运行中的进程输入、通过 `terminalCancel` 取消任务。
- `swco 1` 在当前目录创建 `1.lock` 并登记锁文件；`swco none` 清除已登记的 `1.lock`。它们用于显式打开或关闭兼容后端的数据桥接。

### 数据路径

- Android：`<app data>/files/plugin-data/cli`。
- Linux：`$XDG_DATA_HOME/rhine.music.rhine_music_database/plugin-data/cli`。
- 临时目录位于应用缓存根下的 `rhine-node`；终端环境把 `HOME`、`PWD`、XDG 目录和 npm 前缀都指向该隔离目录。

Shell 内置文件操作与解析后的路径限制在终端 `HOME`、应用临时目录和 `/dev/null` 内；越界路径会报错。不要把真实用户主目录或任意系统路径注入终端环境。

### Android 与 Linux 差异

- **Android：** 进程内运行 Node 18 兼容的 `libnode.so`。Worker 启动时把平台事实映射为 `linux`（部分 npm 包不识别 `android`），并虚拟化 `cwd` 与相对文件路径；不能执行真正的系统子进程。
- **Linux：** 使用 bundle 内 `MusicBridge/node` 或 PATH 中的 Node，真实执行 Node 脚本、npm 与已安装 CLI。优先顺序由 `RHINE_NODE_EXECUTABLE`、bundle 内 Node、PATH 决定。

## 3. 与资料库及播放的集成

若用户希望 CLI 同时作为音乐来源出现在资料库/播放链路中，需要在终端环境内提供可执行的 `ncm-cli`，并通过 `swco 1` 创建就绪标记。`CliCompatGateway` 只在这种情况下接入；未配置时终端仍可独立使用，其余音乐入口显示明确的“未配置/未登录”提示，不伪造数据。

兼容后端当前覆盖：

- 账号状态、搜索、歌曲详情、歌词；
- 喜欢歌曲、收藏歌单/专辑、用户歌单与增删改操作；
- 播放地址解析，并交给 LiteMode 现有 Flick 音频端口播放。

不支持的图形化登录、评论、MV、发现页与听歌时长上报会返回明确错误，不会伪装成功。`ncm-cli` 的配置与登录在其自身目录中完成；宿主只传递终端环境、规范化参数并解析 JSON 输出，不记录凭据与完整签名 URL。

## 4. 线程与失败边界

- CLI 终端和兼容后端共用业务 Worker，但工作分别进入各自队列；终端输出有每任务大小上限，后端调用有独立超时。
- Worker 崩溃、超时、取消和非法路径只影响当前任务或后端调用；恢复后新的终端任务仍可重新建立。
- 进程退出后不保存活动命令、终端滚动内容或未完成的 npm 安装；需要持久保留的是已安装包文件、`1.lock` 和兼容后端配置。
- `lib/cli/` 不依赖 Flutter 插件控制通道，也不参与 `.rhineplugin` 的安装/市场事务。

## 5. 验证

```sh
npm run test:cli
flutter test \
  test/cli/cli_gateway_test.dart \
  test/cli/cli_provider_registry_test.dart \
  test/cli/lite_cli_account_panel_test.dart \
  test/cli/lite_cli_terminal_page_test.dart \
  -r expanded
```

`scripts/test-cli-terminal.cjs` 覆盖 Android HOME 解析、tar 解包、Shell 管道/重定向/变量/通配符、内置工具、npm 全局命令、长任务输出、取消、`swco` 与兼容后端数据面。真机仍需验证实际终端输入、软键盘和长输出滚动。
