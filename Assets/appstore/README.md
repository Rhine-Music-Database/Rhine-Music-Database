# Track 0 商店版资产与服务核对

适用于 iPhone、iPad 和 Mac。2026-12-30 核对。显示名称为 Track 0，默认 Bundle ID 仍为
`top.mikequ.rhinemusic`，可执行文件仍为 `RhineMusicDatabase`。以下核对表不打入应用。
MusicKit 通过系统播放器播放，商店版不编入本地 DSP、声学调音或耳机预设目录。

| 内容 | 分发依据与待核事项 |
| --- | --- |
| App 图标、菜单栏与 HUD 图标、搜索插图、外观预览 | 项目方确认自有，保留。留存原件和创作记录。 |
| 外壳模型、玻璃材质与烘焙贴图 | 项目方确认自有，保留。经典模型导出时继续跳过 Moulded_Lettering。 |
| 选取及窗口过渡音效 | 项目方确认自有，保留。启动语音及启动图稿沿用原有排除规则。 |
| HarmonyOS Sans SC | [随附许可](fonts/LICENSE.txt)第 2 条允许原件随应用分发。保留四个未修改字重、许可文件与设置页的字体使用声明。 |
| Noto Sans Symbols 2 | 按 [OFL](../../licenses/NotoSansSymbols2-OFL.txt) 随包保留版权和许可。 |
| Apple Music | MusicKit 负责目录、资料库、封面和播放。单独核对开发者协议、展示方式及订阅要求。 |
| 歌词 | AMLL 数据库的 [CC0](https://github.com/amll-dev/amll-ttml-db/blob/main/LICENSE) 不能证明贡献者持有全部原歌词权利。[LRCLIB 条款](https://lrclib.net/terms) 提醒使用者自行核实权利。上述来源及 music.163.com 的歌词展示和本地缓存权限待核。 |
| 翻译 | 分开核实已有译文的展示权、原作的翻译权与译文缓存范围。系统翻译只使用已安装的语言包。 |
| 评论与回复 | music.163.com 的评论正文、昵称、地区及引用内容的应用内展示权限待核。 |
| 歌曲百科 | 单独核对 music.163.com 的接口及资料再展示许可。 |
| 外部歌单 | Playlist Out 解析服务条款、源平台元数据的使用范围及分享文案留存方式待核。 |

未确认的服务继续保留在构建中，发布前需要补齐凭证。按 [Apple 审核指南 5.2](https://developer.apple.com/app-store/review/guidelines/#intellectual-property)
核对具体使用范围。MusicKit 权限不能替代第三方许可。

## 隐私与出口合规

- 发布[双语政策](../../docs/PRIVACY.md)后，从设置页验证线上链接。按 [Apple 隐私说明](https://developer.apple.com/app-store/app-privacy-details/)
  核对第三方是否超出实时响应所需时间留存数据。当前应用清单声明产品交互、应用功能用途、无跟踪。
  若解析服务留存分享文案，需核对“其他用户内容”、关联性和用途，再同步清单和 App Store Connect。
- 检查 Xcode 汇总的隐私报告及 Qt 的独立清单。iOS 媒体组件包含相机接口，保留用途说明。
- 两个平台从 `ITS_APP_USES_NON_EXEMPT_ENCRYPTION` 读取已核实结论。留空时省略该键，
  上传时回答问卷。检查最终链接库、网络传输和本地加密用途，确认无加密或仅使用豁免加密才填 NO。
  非豁免填 YES，并按 [Apple 说明](https://developer.apple.com/documentation/bundleresources/information-property-list/itsappusesnonexemptencryption)
  核对所需文件和批准代码。
