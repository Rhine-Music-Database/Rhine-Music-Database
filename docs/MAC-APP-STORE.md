# Mac App Store 构建与验收

商店版保留 macOS 桌面窗口、菜单栏、悬浮歌词与 MetalFX。主进程内的 Host 直接使用 RhineMusicKit。此渠道不打包播放服务、Node、插件市场、自动更新、Crashpad 或 Sentry。

## 本地验证

使用 macOS Qt 6.12、完整 Xcode、Ninja 和项目原有的 Node、Python、Rust 构建环境。最低部署版本为 macOS 14.4。Ninja 使用单架构，默认为本机架构。

```sh
RHINE_DISTRIBUTION=appstore npm run build
node scripts/check-distribution.cjs output/appstore/mac-build "output/appstore/RHINE MUSIC DATABASE.app"
codesign --verify --deep --strict "output/appstore/RHINE MUSIC DATABASE.app"
```

本地包使用临时签名和 App Sandbox。播放音频无需麦克风权限。沙盒只额外允许网络外连与读写用户选择的文件。请给社区版与商店版使用不同的构建目录，避免旧资源残留。

## 签名配置

1. 在 [Identifiers](https://developer.apple.com/account/resources/identifiers/list) 中选择团队和应用的显式 Bundle ID，打开 App Services，勾选 MusicKit 后保存。已有 iOS 标识时，先确认能用于 macOS。不要撤销 iOS 证书或复用 iOS 描述文件。
2. 打开 Xcode → Settings → Apple Accounts，确认团队有开发权限。生成下方工程后，选择 RhineMusicDatabase 应用目标 → Signing & Capabilities → Automatically manage signing，选中同一团队和 My Mac，执行 Run。Xcode 可按需注册 Mac 并创建开发描述文件。
3. 如需手动配置，在 [Profiles](https://developer.apple.com/account/resources/profiles/list) 点加号，开发测试选择 Mac App Development，选择 App ID、带私钥的开发证书和当前 Mac。下载并双击安装生成的 `.provisionprofile`。发行时另建对应 Mac App Store 分发描述文件。将描述文件名称传给 `RHINE_MAC_PROFILE`，切回自动签名时清空该参数。
4. 通过 Organizer 分发时，具备权限的团队可用 [Xcode 云签名](https://developer.apple.com/help/account/certificates/cloud-managed-certificates/)。如需本地分发签名，在 Manage Certificates 中添加 Apple Distribution，或通过钥匙串访问导入原 Mac 导出的证书及私钥。无需把凭据放进仓库。

## Xcode 归档

与 iOS 共用 `.appstore.local` 中的 `DEVELOPMENT_TEAM`、`PRODUCT_BUNDLE_IDENTIFIER`、`MARKETING_VERSION` 和 `CURRENT_PROJECT_VERSION`。仅在手动签名时增加 Mac 专用的 `RHINE_MAC_PROFILE`。无需修改 iOS 的 `PROVISIONING_PROFILE_SPECIFIER`。

```sh
npm run build:macos:appstore -- --prepare-only
open output/appstore/mac-xcode/RhineMusicDatabase.xcodeproj
```

也可运行 `npm run build:macos:appstore` 生成签名 Release 应用并校验。自动签名时此命令允许 Xcode 更新描述文件，不上传应用。

使用 RhineMusicDatabase 方案在 Xcode 执行 Archive。未提供团队时仅用于本地测试。正式归档需确认包内有 `Contents/embedded.provisionprofile`，签名包含沙盒权限，并在 Organizer 验证。商店版打包使用 Qt 的 macdeployqt，构建阶段需要能从 PATH 找到 Node、npm 和 Python。

## 真实账号验收

1. 在已签名的应用中拒绝授权，再点击授权。确认打开系统隐私设置。允许后回到应用，确认能读取资料库。未订阅账号应能打开 Apple Music 订阅页。
2. 使用已订阅账号播放可用的两首歌。打开控制中心，确认只出现一个播放来源，标题、封面和进度与应用同步。依次暂停、恢复、下一首，每次操作只应生效一次。切到后台和菜单栏后重复，退出应用确认播放结束。若没有媒体卡片或命令无效，记录系统版本与复现步骤。当前由 ApplicationMusicPlayer 负责系统媒体信息，Host 不重复注册远程命令或写入 Now Playing。
3. 检查播放期间没有 RhinePlaybackService 进程。验证菜单栏恢复窗口、悬浮歌词及音质标签。macOS 不显示 MusicKit 跨曲淡化开关。系统翻译需要 macOS 15 及以上和已安装的语言包，条件不满足时仍应显示原歌词。
4. 在专用测试歌单上验证创建、追加和导入。macOS 使用 [Apple Music API 创建歌单](https://developer.apple.com/documentation/applemusicapi/create-a-new-library-playlist)，通过音乐 App 改名或移除歌曲。
