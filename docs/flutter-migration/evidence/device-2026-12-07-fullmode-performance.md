# 2026-12-07 FullMode Android 性能记录

设备为 OPD2511，物理分辨率 2880 × 1800，override density 378。测试使用
`rhine.music.database` debug APK，场景为横屏资料库连续左右拖动。

## 基线

`simpleperf record --app rhine.music.database -g -f 400 --duration 7`
采集到 817 个样本。主要 inclusive 开销：

| 调用栈 | 样本占比 |
| --- | ---: |
| `Hud::paint` / `Glyphs::text` | 24.43% / 20.81% |
| `NativeApplication::saveSession` | 21.52% |
| `QJsonDocument::toJson` | 20.00% |
| `RhineRendering::Renderer::render` | 5.85% |
| `RhineRendering::Renderer::prepare` | 2.94% |

数据表明，拖动时主线程和 HUD 栅格化占用了本应留给 3D 渲染的时间。3D 提交本身
不是当时的首要不一致来源。

## 修改

- Android HUD 启用已有的命令级文字和右侧遮罩栅格缓存。缓存仍在
  `QQuickPaintedItem` 的同一 QImage 栅格路径内，按命令、变换、裁剪和背景校验命中。
- 周期会话保存改为后台序列化并原子写盘。主线程只组装隐式共享的 JSON 快照；
  `QJsonDocument::toJson` 与 `QSaveFile` 提交移出渲染线程。
- 存档中的专辑快照预算改用保守估算，不再为每个快照同步执行一次完整 JSON
  序列化。最终 64 MiB 会话上限仍按精确字节数检查。
- 退后台和正常退出保留同步保存，避免进程被冻结前丢失最新状态。

## 修改后

相同 7 秒拖动工作负载采集到 564 个样本，整体样本数下降约 31%。

| 调用栈 | 修改后 |
| --- | ---: |
| `Hud::paint` | 7.28% |
| `Glyphs::text` | 低于 1% |
| `NativeApplication::saveSession` | 低于 1% |
| `RhineRendering::Renderer::render` | 12.11% |
| `RhineRendering::Renderer::prepare` | 10.94% |

`dumpsys gfxinfo` 在 8 秒连续拖动区间内记录 951 帧。引擎在拖动结束后正常休眠，
所以后续等待没有继续生成数字。区间相当于约 119 帧/秒，设备面板刷新率为
120 Hz。50th、90th、99th 帧时间分别为 9 ms、25 ms、38 ms；仍有掉帧，但剩余热点
已经转到每帧 3D 实例装配，而不是 HUD 全量重绘或会话序列化。

`session.json` 在修改后写入成功，文件大小为 1,474,677 字节。

## 未完成验证

- 已用设备 Perfetto 录下
  `output/profiling/rhine-fullmode-baseline.perfetto-trace` 的原始数据，但固定版本的
  `trace_processor_shell` 下载端点在本机网络下不可达，因此没有做 PerfettoSQL
  交叉查询。该结论只使用 `simpleperf` 和 Android `gfxinfo`。
- 本次只覆盖横屏资料库连续拖动。冷启动、快速翻页、长歌词和多插件同时加载仍需
  单独采样。
- 文字栅格缓存上限为 32 MiB。修改后设备 PSS 为 760,321 KiB，尚未做长时间大曲库
  滚动的内存增长对比。

## 复现命令

```sh
adb -s <serial> shell simpleperf record --app rhine.music.database \
  -g -f 400 --duration 7 -o /data/local/tmp/rhine-fullmode.perf.data
adb -s <serial> shell simpleperf report \
  -i /data/local/tmp/rhine-fullmode.perf.data \
  --sort comm,tid,dso,symbol --children -n --percent-limit 1
```
