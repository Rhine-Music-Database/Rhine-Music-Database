# RHINE MUSIC DATABASE · iOS / iPadOS 商店版资产清单

用 `RHINE_DISTRIBUTION=appstore npm run build:ios` 构建。商店版 Bundle ID 使用
`top.mikequ.rhinemusic`，与 Community 共用 `RhineMusicDatabase`、应用内资源目录
`RhineAssets` 与 Rhine 品牌标识，输出目录仍独立使用 `output/appstore/`。

| 项目 | 商店版处理 |
| --- | --- |
| 经典外壳 | 从原始 GLB 导出 archive-assembly 和 archive-cassette 时只跳过 Moulded_Lettering，保留其余网格和材质。不要覆盖原始模型。 |
| 透明外壳及烘焙 | 复用透明壳和不含铭文的烘焙文件。更新模型或烘焙流程后重新检查侧面。 |
| 启动 | 直接进入资料库。不编入启动时间线、启动标志、字形图稿及八段启动语音。保留选取和窗口过渡音效。 |
| 界面 | 与 Community 共享 Rhine 品牌、主题名、缺省封面、性能面板与播放器副标题，保留项目链接和许可信息。 |
| 字体 | 使用 [华为发布的字体包](https://developer.huawei.com/images/download/general/HarmonyOS-Sans.zip) 中 HarmonyOS Sans SC 的 Light、Regular、Medium、Bold 原件及 LICENSE.txt。保留 Noto Sans Symbols 2 作为符号补充。排除 Community 字体和字形缓存。 |
| 音源 | 不打包 MusicBridge、NodeMobile 或社区音源插件。未接入 MusicKit。 |

构建时由 `scripts/audit-ios.py` 核对应用标识、资源和可执行文件。
此清单和原始设计资料不打入应用。
