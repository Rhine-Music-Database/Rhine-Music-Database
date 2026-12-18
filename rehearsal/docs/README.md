# Polytrack MIDI

把歌曲或 MV 的音轨转成可在 DAW 里编辑的多轨 MIDI。人声有和声时，程序会尝试拆成几条独立的单音旋律线，为每条线输出 MIDI 和 WAV。用离线试听页可以单听一条和声、循环难听清的段落、对照原曲与合成音。

**适用场景**是扒谱和学习编曲。四首真人合唱的 60 种组合中，整段轨数有 59 组相符，四声部的固定分轨 F1 为 62.6%。同度叠唱、交叉声部和小音量和声仍然困难。详见[验证记录](VALIDATION.md)，包括弱和声、带伴奏测试和失败样例。

## 从 RHINE 使用

在 Windows、macOS 或 Linux 横屏打开当前歌曲详情，点歌名右侧的「排练」。播放器可以独立完成分析、分轨试听、连续播放和卡拉 OK。第一次安装组件、耳机与 MV 的使用方法见[排练室指南](../../docs/排练室.md)。

如果希望在桌面显示乐队，可在桌宠「设置 → 音乐与乐队」开启「连接 RHINE 播放器」和「桌面乐队」。开启「每首歌自动加载乐队」后，普通播放也会显示已配置的成员。拖动角色可调整站位，松开后贴底。「其他干员应援」可让其他干员跟着起舞。演奏状态由播放器单向同步，独奏、静音和音量由播放器控制。

普通播放优先复用当前模型的整曲结果。没有可用结果时，播放器用已安装的模型边播放边分析。分轨按窗口拼接，已完成的片段会陆续用于演奏。尚未分析到的片段、暂停、静音或声部休止时，相应成员保持待机。切歌会取消旧任务，手动拆谱优先。连续分轨直接使用队列的分析结果。

## 比较两种分轨模型

选择 HTDemucs 或 BS-RoFormer-SW，点「开始拆谱」分析整首歌。进入试听后选择另一模型，沿用相同的设置再拆一次。两份结果就绪后，直接点模型名就可以对比。切换时保留播放位置、循环、速度和共有声部的音量、静音与独奏设置。建议圈定副歌，独奏同一声部，选择分离录音来听。

- 默认使用 HTDemucs。首次分析按需下载基础权重。两种模型都通过 ONNX Runtime 运行，输出人声、鼓、贝斯、吉他、钢琴和其他伴奏。
- BS-RoFormer-SW 需要另备约 353 MB 的六轨 FP16 模型。选择该模型后，点 [Hugging Face](https://huggingface.co/elicwhite/bs-roformer-sw-6stem-onnx) 或 [hf-mirror](https://hf-mirror.com/elicwhite/bs-roformer-sw-6stem-onnx) 打开模型页。确认使用条件后，从文件列表下载 `bs_roformer_sw_6stem_fp16.onnx`，放入「模型文件夹」（默认 `~/.cache/polytrack/`），或用环境变量 `RHINE_ROFORMER_MODEL` 指定文件的绝对路径。播放器会校验 SHA-256，不会自动下载或改用另一模型。
- Windows x64 的排练室默认优先用 DirectML 加速分轨，进度中显示模型和设备。也可在排练室的分析选项中指定设备。多显卡机器可用环境变量 `RHINE_DML_ADAPTER` 指定非负整数索引，默认 0。音符识别、和声拆分和文件导出仍在 CPU 上完成。

## 按小节看和弦

新拆谱的分轨试听页在时间轴下方显示「和弦（估计）」和当前小节。在 MIDI 区上下滚动鼠标滚轮可缩放时间轴。点和弦行定位，拖动可选区循环。只有打击乐或没有可靠和弦时，这一行会隐藏。

程序按恒定速度和 4/4 拍推测小节起点，综合乐器转写、伴奏频谱、低音及重音变化。通常每小节标一个和弦，前后半小节有明确变化时分成两个标记。支持大小三和弦、常见七和弦、挂留和弦、增减三和弦。弱起记作第 0 小节，证据不足处显示空白，导出标作 `N.C.`。估计可能受变拍、自由速度、转位和串音影响。

## 从其他伴奏分出弓弦乐组

在「高级选项」打开「弓弦乐组（实验）」。默认关闭，连续预拆不启用。两种六轨模型都可以使用。试听时可圈选一段，独奏「弓弦乐组 · 候选」并与「其他伴奏」对照。额外的 ONNX 推理需要时间。模型使用整曲混音作为上下文，只从其他伴奏中划出同相的弓弦声，其他轨里的弦乐可能漏掉。长笛、合成器等音色可能串入。若有独立小提琴和大提琴录音，可用下文的命令行导入分轨。

把校验通过的 `bowed_strings_v1.onnx`（约 84 MB）放进 `~/.cache/polytrack/`。生成方法和实测结果见[弓弦乐组验证](STRINGS.md)。模型和构建工具均不随安装包分发。

## 整个队列听清唱或去鼓点

在「设置 → 排练模式」选择「清唱」或「去鼓点」。清唱包含和声。底部播放栏歌名右侧会标注当前模式。当前曲会在原进度等待首次分轨。就绪后，播放器会在后台处理下一首，关闭设置后仍然有效。等待期间按下暂停，分轨完成后会保持暂停。选择「原声」即可结束连续分轨。切换到随机播放会自动关闭该功能，退出随机后需重新选择。

当前曲和预拆的下一首使用同一模型。切回「原声」后可以换模型。播放器每首只做一次六轨分离，输出同一时间轴的两份 24 位立体声 WAV。一份是全部人声，另一份是原混音减去估计的鼓组。清唱模式下遇到纯音乐可能近乎无声。这个模式跳过 MIDI、乐谱和试听页生成。若需编辑音轨或练唱，请切回「原声」后做单曲拆谱。

每分钟两份音频合计约 31.8 MB，播放器只保留当前曲和下一首的临时结果。正常切出队列或退出时清理。

## 安装、缓存与隐私

播放器附带分析脚本和不含权重的 HTDemucs 计算图。启动分析时优先复用已安装的引擎。首次确认后，播放器按 [bootstrap.json](../bootstrap.json) 下载 [uv 独立程序](https://github.com/astral-sh/uv/releases/tag/0.13.6) 并校验 SHA-256，使用 uv 单独安装 Python 和[分析依赖](../requirements.txt)。无需系统 Python 和 Torch，桌宠仅负责乐队展示与互动。Windows x64 实测分析环境和基础模型合计约 375 MiB，包含约 53 MiB 模型文件，不含可选的 BS-RoFormer-SW。软件包版本和系统会影响实际占用。

- 分析引擎和分轨在 `~/.rhine-rehearsal/`，模型在 `~/.cache/polytrack/`。24 位双声道 WAV 每分钟每轨约 15.9 MB，另有原曲和合成试听。停止排练后，可从 `~/.rhine-rehearsal/sessions/` 删除不再使用的曲目结果。
- 本地结果以音频内容、参数和模型版本等生成缓存键。整曲混音还会考虑歌词时间区间和版本标记。仅改歌词文字不会影响分轨，修改对齐时间后可重新分析。
- 在线歌曲优先读取完整播放缓存，没有可用缓存时才临时下载。音源插件无需额外声明支持排练。试听片段和明确禁止分析的单曲不能拆谱。在线歌曲的分轨结果只供临时排练，不开放导出。麦克风音频留在播放器内，不发给桌宠。
- Windows x64 安装 `onnxruntime-directml`，其他平台默认安装 CPU 版。自管环境可设置 `RHINE_ANALYSIS_PYTHON` 指向绝对解释器路径。在命令行使用 CUDA 或 Core ML 时，需另备支持相应设备的 ONNX Runtime。兼容旧环境变量 `DESKPET_ANALYSIS_PYTHON`、`DESKPET_ROFORMER_MODEL` 和 `DESKPET_DML_ADAPTER`。

模型来源与许可见[第三方说明](../THIRD_PARTY.md)。

## 命令行

Polytrack 已并入本仓库。在仓库根目录执行。建议新建独立的 Python 3.12 环境，Intel Mac 使用 Python 3.11。解码 MP4、M4A 等文件时使用分析环境里的 FFmpeg。

```sh
python3.12 -m venv build/analysis
source build/analysis/bin/activate
python -m pip install -r rehearsal/requirements.txt
python -m rehearsal.polytrack song.mp4 --start 28 --duration 38 --player -o outputs/chorus
```

打开 `outputs/chorus/listen.html`。点 **S** 独奏，可同时选中多轨。点 **用分离音** 听分出的录音，点 **用 MIDI** 对照识别的音符。建议先听两条人声，再加贝斯和鼓。处理整曲时去掉 `--start` 和 `--duration`，换一个新的输出目录。程序会拒绝覆盖已有目录。

已有清唱或独立乐器轨时，任选一种输入方式。

```sh
python -m rehearsal.polytrack quartet.wav --vocals-only --player -o outputs/choir
python -m rehearsal.polytrack stems/ --stems --bpm 188 --beat 0.27 -o outputs/band
```

`--stems` 读取起点对齐的 `vocals`、`piano`、`bass`、`drums`、`guitar`、`other`、`violin`、`cello`，扩展名用小写 `.wav` 或 `.flac`，缺失的声部会跳过。已有一条混合人声时保留为 `vocals.wav`，程序会再拆和声。小提琴和大提琴只在有独立录音时单独出轨。六轨混音模型会把弦乐归入其他伴奏或相近音色。

| 选项 | 用法 |
| --- | --- |
| `--voices 4` | 人声轨数上限。默认 4，可选 1 到 6，真人定量验证覆盖 1 到 4。独唱可设 1。 |
| `--sensitivity 0.5` | 和声灵敏度，范围 0 到 1。弱和声可另跑 0.8 对照，若出现多余音符则调低。 |
| `--start`、`--duration` | 截取起点和长度，均以秒计。 |
| `--bpm`、`--beat` | 指定恒定速度与截取片段内任一拍的秒数。手填 BPM 时拍点默认在 0 秒。 |
| `--model demucs` | 默认 HTDemucs。用 `--model roformer` 选择本地 BS-RoFormer-SW。 |
| `--strings` | 混音分轨时额外分出弓弦乐组候选，需要本地模型。 |
| `--device dml` | 在 Windows x64 的命令行中指定 DirectML。也可按环境选择 cpu、cuda 或 mps。 |
| `--player`、`--midi-only` | 前者额外生成试听页，后者省略 WAV 和试听页。 |

## 输出与对齐

- `arrangement.mid` 是带速度轨的 Type 1 MIDI，960 PPQ。各声部的 Type 0 文件放在 `parts/`。鼓用 GM 第 10 通道。
- `audio/` 中是 44.1 kHz、24 位双声道 WAV。人声按旋律线拆开。钢琴和鼓各保留整组音频，MIDI 进一步拆为钢琴高低音区、底鼓、军鼓、踩镲和镲片。播放器中只有对应独立 WAV 的行能切换分离音。
- `notes.csv` 记录音高、力度、相对截取起点的秒数和 MIDI tick。`summary.json` 记录原曲截取位置、速度来源、拍点、补白、轨数和音符数。
- `summary.json` 和排练清单的 `chords` 包含选段内相对毫秒 `startMs`、`endMs`，小节号 `bar`、和弦名 `label` 与相对支持度 `confidence`。支持度没有校准为正确概率。总谱的速度轨写入和弦标记，离线试听页同步显示当前估计。
- 导入 DAW 时，把 MIDI 和 WAV 都放在工程起点。两者已加相同的前置补白 `audio_lead_in_s`，MIDI 内有 `Source start` 标记。试听页从截取片段的第 0 秒开始。程序写入 4/4，和弦标记跟随估计的小节起点。纯人声缺少节拍依据时使用 120 BPM 网格，保留原始秒数。

## 工作方式与边界

1. 混音先经 [HTDemucs](https://github.com/adefossez/demucs) 或 BS-RoFormer-SW 六轨分离。已有分轨或清唱时跳过此步。
2. 人声结合 [Basic Pitch](https://github.com/spotify/basic-pitch) 的帧级音高与局部泛音强度，依次寻找可含休止的旋律线，压低已被解释的泛音，再根据音区和相邻音跳进重新分配音符。声部编号倾向于从高到低，第一轨可能是高和声。程序不跟踪歌手身份。
3. 排练室分析完整混音时，会结合歌词时间、第一遍检测到的强旋律和音高连续性，让主旋律沿音符边界跨音区跟随轮唱。命令行独立转谱以及导入分轨保留按音区排列的声部。每条人声 WAV 使用与 MIDI 相同的旋律线生成时频掩膜。未归属的气声主要留在推荐主轨，无推荐时在第一轨。各轨仍可能串音。
4. 自动分离的乐器会参考原曲同频能量、局部响度和低音周期性，减少弱轨串音造成的重复音符。齐奏时很轻的乐器也可能漏音。导入的独立分轨不应用该过滤。钢琴以 MIDI 60 为界分区。各轨相加与原曲之间的残差按短时能量分回各录音轨。MIDI 试听用单声道 PCM16，播放器在左右声道同时播放，不影响 24 位录音。
5. 导出后重新读取总谱，检查轨数、时长、音符、力度和同键重叠。此步骤检查文件完整性，音乐准确度另行评估。

首次推理按需下载基础模型并校验 SHA-256，缓存目录默认为 `~/.cache/polytrack`，可设置 `POLYTRACK_MODELS`。缓存就绪后设置 `POLYTRACK_OFFLINE=1` 可禁止下载。试听默认支持内置合成器，能加载 `tinysoundfont` 与 `pretty_midi` 中的 TimGM6mb 时会使用该音色库。

本地歌曲可在排练室右键点击音轨名导出该轨。用命令行加 `--player` 可生成完整试听页。**生成的 listen.html 内含原曲录音**，分享时请留意授权。分析模块未随附测试歌曲、数据集或模型权重。

## 验证

```sh
POLYTRACK_OFFLINE=1 python -m unittest discover -s rehearsal/tests -v
POLYTRACK_TEST_MODEL=1 python -m unittest discover -s rehearsal/tests -v
```

第一条跳过需模型的集成测试，第二条会运行合成一至四声部的真实推理。更多命令见[复现步骤](VALIDATION.md#复现步骤)。
