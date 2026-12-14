# 桌面端 ONNX 分轨模型对比

2026-12-14 · Windows x64 · Intel Core Ultra 7 356H · 32 GiB · Python 3.12 · ONNX Runtime 1.32 CPU

**排练室继续用 HTDemucs 六轨。** SCNet Small 值得在连续播放中继续测试，但它将吉他、钢琴归到其他乐器，无法满足排练室逐轨试听的需求。BS-RoFormer-SW 的合唱分数最高，在这台机器上仅靠 CPU 无法实时分轨，原始权重也缺少明确的授权说明。另见[《Heavenly Me》整曲 GPU 复测](GPU.md)。三个候选都仅用于本机评测，未改动产品默认值、安装包或依赖。

## 分轨用时与体积

| 模型 | 轨数 | 单份权重 MB | 22 秒片段用时 | 合唱人声 SI-SDR | 去鼓 SI-SDR |
| --- | ---: | ---: | ---: | ---: | ---: |
| HTDemucs 5c90dfd2 | 6 | 55.00 | 8.65 秒 | 19.87 dB | 19.88 dB |
| [SCNet Small](https://huggingface.co/Healthykid/scnet-small-onnx) | 4 | 22.97 | 6.51 秒 | 19.85 dB | 19.88 dB |
| [SCNet Large](https://huggingface.co/audiojs/scnet-large) | 4 | 45.08 | 24.62 秒 | 20.57 dB | 20.54 dB |
| [BS-RoFormer-SW](https://huggingface.co/elicwhite/bs-roformer-sw-6stem-onnx#license) | 6 | 352.78 | 50.25 秒 | 21.41 dB | 21.41 dB |

用时来自《Whisper a Secret to Me》第 82 秒开始的同一段音频。模型逐一运行，各测一次。计时从解码结束后开始，包含创建推理会话、分块、时频变换、推理和拼接。下载、音频解码、混音残差分配、转谱和写盘均不计时。机器负载、缓存与分块边界都会影响耗时。MB 按十进制计算，HTDemucs 使用现有本地权重在内存组装 ONNX 图。

**整首《Requiem》长 259.914 秒。** HTDemucs 用时 75.29 秒，SCNet Small 用时 63.37 秒，少用 11.92 秒（15.8%）。去人声后与官方伴奏的 SI-SDR 分别为 −0.59 和 −0.10 dB，原曲为 −4.41 dB。Small 在整首歌和 22 秒片段中的相对排名不同。只测了一首整曲，未测试 macOS、Linux 或 GPU。

## 听清唱和去鼓

三段测试使用 Helena Cuesta 和 Emilia Gómez 发布的 [Cantoría v1.0.0](https://zenodo.org/records/5878677) 四声部录音，遵循 CC BY-NC 4.0，仅用于本地研究。研究背景见 [Helena Cuesta 的博士论文](https://zenodo.org/records/6389642)。每段各取 24 秒，沿用项目中 EJB2、HCB、VBP 的起点。女高音、女低音、男高音、男低音相加得到参考人声，用 `rehearsal.tools.with_backing.overlay` 加入同等标准差的电子鼓，种子为 195。按同一增益缩放三个信号使最大绝对值为 0.95，将单声道复制到左右声道。

SI-SDR 以 dB 计，消除整体增益后比较分离结果与参考信号，越高越好。清唱比较人声轨与参考人声，去鼓比较减掉估计鼓轨的混音与减掉真实鼓轨的混音。上表是三段等权平均。三段的鼓节奏与音色相同，混音中也只有人声和鼓，两个指标高度相关。它们不能说明真实乐队里去鼓能保留多少贝斯、吉他或钢琴，也不衡量合唱中各歌手的分离质量。

## 塞壬唱片片段

四首演唱版分别减去模型的人声轨，与同名官方伴奏比较 SI-SDR。每段取 22 秒，参考偏移按 44.1 kHz 重采样后的帧数计算，正值表示参考往后取样。对齐仅使用原版与伴奏。原曲列是完全不处理时的对照。

| 曲名 | 原版 / 伴奏 ID | 起点 (秒) | 偏移 (帧) | 原曲 | HTDemucs | Small | Large | BS-RoFormer-SW |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Прощание | 514572 / 232290 | 86 | +5728 | 3.27 | 12.18 | 15.60 | 17.70 | 18.43 |
| A Necessary Message | 779440 / 514599 | 110 | 0 | 9.89 | 16.26 | 16.28 | 16.59 | 17.56 |
| Requiem | 125018 / 779436 | 103 | 0 | −4.08 | −0.16 | −0.23 | −0.18 | 0.20 |
| Whisper a Secret to Me | 461106 / 953931 | 82 | −16049 | 1.11 | 0.29 | 0.80 | 0.81 | 1.11 |

官方伴奏可能保留和声，也可能有混音、剪辑和母带差异。分数只说明与发行版的相似程度。《Whisper a Secret to Me》的原曲已与最佳估计接近，无法据此判断人声分离优劣。四首歌都被四个模型判为有人声，判断过程没有使用歌词。

纯音乐对照取《同伴（钢琴演奏版）》125095 第 81 秒起的 22 秒。四个模型均判为纯音乐。按表中顺序，人声轨相对原曲的能量分别为 −54.13、−39.48、−58.02、−63.29 dB，越低表示泄漏越少。两个六轨模型的钢琴轨与原录音的 SI-SDR 分别为 23.64 和 42.42 dB。单段独奏无法验证乐队混音中的钢琴分离表现。

## 本地复测

使用排练室已有的分析环境，无需 Torch。将有权使用的音频和模型放在本地，按[原始测量记录](reports/desktop/separators.json)核对文件名和 SHA-256。候选模型只读取本地文件。不要提交录音或权重。

在仓库根目录创建 UTF-8 编码的 `cases.json`。清单路径相对当前工作目录。省略 `start` 和 `duration` 即可测整曲。

```json
[
  {"name":"ejb2","mix":"ejb2/mixture.wav","vocals":"ejb2/vocals.wav","drums":"ejb2/drums.wav"},
  {"name":"461106","mix":"461106.mp3","instrumental":"953931.mp3","start":82,"duration":22,"shift":-16049},
  {"name":"125095","mix":"125095.mp3","start":81,"duration":22,"piano":true},
  {"name":"Requiem","mix":"125018.mp3","instrumental":"779436.mp3"}
]
```

```sh
python -m rehearsal.tools.compare_separators cases.json --scnet scnet_small_T476_f16w.onnx --large scnet-large.int8.onnx --roformer bs_roformer_sw_6stem_fp16.onnx
```

各候选参数可省略。`--skip-baseline` 跳过 HTDemucs。设置 `POLYTRACK_OFFLINE=1` 可限制基线仅使用已缓存的权重。每行输出一个用例与模型的 JSON 记录。参考信号必须覆盖整个测试区间，静音等无法定义的 SI-SDR 记为 `null`。

运行时使用 CPUExecutionProvider，算子内最多 6 线程。HTDemucs 沿用产品的 35% 重叠。SCNet 两版每块 11 秒，BS-RoFormer-SW 每块 4 秒，候选均按 25% 重叠拼接，末块按需回移。这是为桌面播放选取的配置。人声判断在残差分配前调用 `continuous_vocal_state`，其余指标统一在 `match_mix` 后计算，与连续播放的音频生成顺序一致。
