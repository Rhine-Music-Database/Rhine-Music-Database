# 《Heavenly Me》整曲 GPU 复测

在这台 Windows 笔记本上，**优先考虑 DirectML**。对 191.327 秒的《Heavenly Me》，通过数值检查的 DirectML 配置比调优后的 CUDA 多用 11.96 秒完成拆谱，但运行库少占约 1.83 GB。两者都能在一首等长歌曲结束前完成分析。这里测的是单个文件，未测试同时播放 MV、连续切歌或多任务抢占。

## 耗时

| 配置 | 六轨分离 | 完整拆谱 | 结果检查 |
| --- | ---: | ---: | --- |
| DirectML，关闭图融合 | 71.20 秒 | 105.02 秒 | 通过 |
| CUDA，按需分配显存、关闭 TF32 | 59.58 秒 | 93.06 秒 | 通过 |
| DirectML，默认图融合 | 68.94 秒 | 100.88 秒 | 与 CPU 差异过大，排除 |
| CUDA，默认分配 | 250.44 秒 | 286.06 秒 | 大量使用共享显存 |

同一台机器此前用迁移前的分析组件在 CPU 上 分析此曲，从临时目录标记到生成清单约 482 秒。它来自一次真实会话的时间戳，输入封装和歌词处理可能不同，只作参考。

## 条件与校验

- 2026-12-14，Windows x64，Intel Core Ultra 7 356H，32 GiB 内存，NVIDIA RTX PRO 1000 Blackwell Generation Laptop GPU，8151 MiB 显存，驱动 597.13。通过 DXGI 确认 DirectML 的 0 号设备是 NVIDIA 独显。模型为 [BS-RoFormer-SW 六轨 ONNX](https://huggingface.co/elicwhite/bs-roformer-sw-6stem-onnx)，FP16 权重文件 352,778,874 字节。原始预训练权重的再分发许可尚未明确。
- 使用 RHINE 排练室为塞壬曲目 953957 保存的整曲混音 `original.wav`，44.1 kHz、双声道、24 位、8,437,542 帧。旧版分析组件写入时可能整体衰减以避免削波。所有 GPU 测试使用同一文件、4 秒窗口、25% 重叠，共 64 块。每个配置各跑一次，未同时跑两个整曲任务。
- 分轨时间包括建立 ONNX 会话、时频变换和拼接。完整拆谱从调用排练室分析函数到生成清单，包含读取 WAV、分轨、和声与乐器转写、生成 MIDI 和试听音频。禁用缓存，不提供歌词，沿用 4 声部、0.5 灵敏度。Basic Pitch 和其余后处理保持 CPU 路径。计时不含下载、进程启动、依赖导入、模型哈希检查与播放器载入。
- 另外取第 63 秒开始的 4 秒做 ONNX Runtime 性能剖析，并对照同版运行库的 CPU 六轨。DirectML 和 CUDA 分别记录到 6,531 和 6,412 次 GPU 节点执行。对齐后逐轨 SI-SDR 最低约 78 dB，两种配置整曲各轨的均方根之差均小于 0.000001。这只检验后端一致性，不代表和真实录音分轨之间的误差。完整数值见[测量记录](reports/desktop/heavenly-me-gpu.json)。
- [DirectML](https://onnxruntime.ai/docs/execution-providers/DirectML-ExecutionProvider.html) 使用顺序执行、关闭内存模式。默认图融合时，片段六轨相对 CPU 的 SI-SDR 均为负值，整曲也只得到两条人声线。关闭普通 ONNX 图优化仍有偏差。单独设 `ep.dml.disable_graph_fusion=1` 后通过校验，整曲得出三条人声线。这个结论限于所测模型、驱动与运行库组合。
- [CUDA](https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html) 默认配置的一次进程采样显示约 5.86 GB 专用显存和 3.03 GB 共享显存。关闭内存模式、设 `arena_extend_strategy=kSameAsRequested`、`use_tf32=0`、`cudnn_conv_use_max_workspace=0` 和 `cudnn_conv_algo_search=HEURISTIC` 后，采样约 3.76 GB 专用和 0.08 GB 共享。采样值不代表峰值，未分别隔离各参数的影响。

## 依赖体积

| Python 3.12 Windows x64 运行库 | 完整下载 | 安装后 | 替换 CPU 版的下载差额 | 替换 CPU 版的磁盘差额 |
| --- | ---: | ---: | ---: | ---: |
| onnxruntime 1.32.0 | 16.70 MB | 50.58 MB | — | — |
| onnxruntime-directml 1.24.4、SymPy、mpmath | 31.95 MB | 99.17 MB | +15.25 MB | +48.58 MB |
| onnxruntime-gpu 1.32.0、CUDA 13 和 cuDNN 9 运行库 | 1,286.99 MB | 1,927.08 MB | +1,270.30 MB | +1,876.49 MB |

按实际下载的 wheel 文件、安装目录的文件字节数计算，1 MB 为 1,000,000 字节。CUDA 统计了 cuBLAS、NVRTC、CUDA Runtime、cuDNN、cuFFT、cuRAND 和 nvJitLink。未引入 Torch 或完整 CUDA Toolkit。共同已有的 Python 和音频依赖、显卡驱动、模型文件、下载缓存、字节码与拆谱输出不计入。下载差额用于对比两种新装方案，已安装 CPU 版的用户切换时仍需下载完整的新运行库。若同时保留两个独立环境，应按完整占用计算。

## 复测

分别使用独立的排练室分析环境，每个环境只安装一种 ONNX Runtime。DirectML 环境使用 `onnxruntime-directml==1.24.4`，CUDA 环境使用 `onnxruntime-gpu[cuda,cudnn]==1.32.0`。依赖版本见测量记录。将有权使用的原始混音和已校验的模型保留在本地。

```sh
python -m rehearsal.tools.benchmark_gpu original.wav bs_roformer_sw_6stem_fp16.onnx --backend dml
python -m rehearsal.tools.benchmark_gpu original.wav bs_roformer_sw_6stem_fp16.onnx --backend cuda --compact
```

两条命令都可另加 `--probe --offset 63` 检查计算设备与误差。DirectML 加 `--dml-fusion` 可复现异常配置。CUDA 去掉 `--compact` 可对比默认分配。工具仅输出测量数据，结束时自动清理试听文件。
