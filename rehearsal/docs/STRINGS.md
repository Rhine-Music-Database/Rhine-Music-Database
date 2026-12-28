# 弓弦乐组验证

HTDemucs 和 BS-RoFormer-SW 分别输出人声、钢琴、贝斯、鼓、吉他和其他伴奏。两个模型都没有单独的提琴输出。可选的弓弦乐组使用 [MVSep Mega 53 的 ONNX 导出](https://github.com/tucktuckg00se/intersect-stem-models/releases/tag/v0.2.0) 中的 `bowed_strings`，详见[输出顺序](https://github.com/tucktuckg00se/INTERSECT/blob/main/src/audio/StemSeparation.cpp)和[权重许可说明](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/245)。

## 准备可选模型

模型只从本地读取。若已有 `bowed_strings_v1.onnx`，将其放入 `~/.cache/polytrack/` 即可。文件长 84,079,680 字节，SHA-256 为 `ca8de65c8e2ece7e1039e6b334697b5b5b4b28d9cf7aceb1c22424eef319fe48`。

如需自行转换模型，可在独立的 Python 3.12 构建环境中准备该文件。先从上面的 v0.2.0 发布页取得 `mvsep_mega_53.onnx`（约 1.42 GB）。转换过程校验输入和输出、移除其他 52 个输出头并移除图内稠密逆变换。日常推理只需裁剪后的模型和原有的分析环境。

```sh
python -m pip install onnx==1.17.0
python -m rehearsal.tools.pack_strings mvsep_mega_53.onnx bowed_strings_v1.onnx
```

原始模型的多个输出可以重叠。实际提取时，模型读取完整混音的 44.1 kHz 立体声，每窗 131072 个采样点，相邻窗重叠 25%。将预测频谱投影到「其他伴奏」的频谱上，左右声道应用同一组 0 到 1 的增益，逆变换后从「其他伴奏」扣除候选录音。原混音中的弦乐若已进入钢琴等其他轨道，此方法无法全部取回。

## 可复现实验

在 [Tone.js Instruments 样本库](https://github.com/nbrosowsky/tonejs-instruments#about-the-samples) 的 `samples` 目录中取 violin、cello、piano、guitar-acoustic 和 flute 的 G3、A3、C4、E4、G4、A4、C5 可用 MP3，在仓库根目录运行下列命令。音频不会被写出。

```sh
python -m rehearsal.tools.probe_strings /path/to/samples --bowed dml
```

两段单音分别归一到相同均方根幅度后相加，同音和错开音高分别测试。为了单独测量弓弦乐模型的表现，测试把两音混合视为「其他伴奏」。表中为相对于直接听混合音，目标弓弦乐器的 SI-SDR 提升中位数，正数越大越好。没有测试六轨分离器的前置误差或整首歌曲准确率。

| 混合 | 每组数量 | 同音 | 错开音高 |
| --- | ---: | ---: | ---: |
| 小提琴 + 钢琴 | 7 | +7.05 dB | +20.21 dB |
| 大提琴 + 原声吉他 | 7 | +10.35 dB | +25.33 dB |
| 小提琴 + 长笛 | 4 | +1.02 dB | +6.96 dB |

只根据持续音筛选会保留长笛约 87% 的能量。另用 `pack_strings --controls` 保留弓弦、合奏、小提琴、中提琴和大提琴五个输出作对照。小提琴和大提琴同音叠加时，独立小提琴和大提琴输出相对混合的 SI-SDR 提升中位数分别为 −5.97 dB、−2.30 dB。因此产品只开放合奏候选，单件提琴继续支持直接导入已有录音。

Windows x64、RTX PRO 1000 Laptop 上，复用《Heavenly Me》191.33 秒的 BS-RoFormer-SW 临时录音，DirectML 会话建立后，弓弦乐组提取约 58 秒。两条录音相加与输入「其他伴奏」的最大采样误差约为 1.5 × 10⁻⁸。该曲没有独立弦乐参考轨，以上只验证时间、计算开销与混音还原。
