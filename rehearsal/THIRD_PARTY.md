# 排练室与模型

拆谱模块整合自 [Polytrack MIDI 的 8e7b054 版本](https://github.com/tangjiewei0336/polytrack-midi/tree/8e7b054eeccf68cb97a439cbbbf980584e5ca510)，改用 ONNX Runtime 和 NumPy 推理。六轨分离图由 [Demucs](https://github.com/facebookresearch/demucs) 的 HTDemucs 六源模型转换，改为以独立的频谱和波形作为输入输出，权重单独获取。音高估计使用 [Basic Pitch](https://github.com/spotify/basic-pitch) 0.4.0 的 ONNX 模型。两项目的许可文本位于 `licenses/Demucs.txt` 和 `licenses/BasicPitch.txt`，桌面版随排练室资源内嵌分发。额外分析组件由用户选择安装，依赖清单见 `requirements.txt`。

Windows x64 的独立分析环境使用 ONNX Runtime DirectML。可选的 BS-RoFormer-SW 六轨 ONNX 只从本地载入，原始权重的授权信息未明确。安装包不包含该模型，播放器也不会自动下载。请在 [Hugging Face](https://huggingface.co/elicwhite/bs-roformer-sw-6stem-onnx#license) 或 [hf-mirror](https://hf-mirror.com/elicwhite/bs-roformer-sw-6stem-onnx#license) 查看使用条件。两处下载的 `bs_roformer_sw_6stem_fp16.onnx` 使用相同的 SHA-256 校验值。

可选弓弦乐组使用 ZFTurbo / MVSep 的 Mega 53，由 [INTERSECT v0.2.0](https://github.com/tucktuckg00se/intersect-stem-models/releases/tag/v0.2.0) 的 ONNX 导出裁剪，仅保留 bowed_strings 声部。[权重授权声明](https://github.com/ZFTurbo/Music-Source-Separation-Training/issues/245) 为 MIT。程序不会自动下载，安装包和源码均不包含该权重。开发验证使用的 [Tone.js Instruments](https://github.com/nbrosowsky/tonejs-instruments#about-the-samples) 单音样本不参与分发。
