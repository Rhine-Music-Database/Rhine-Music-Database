import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import '../../app/lite_theme.dart';
import '../../debug/lite_perf.dart';
import '../../widgets/lite_controls.dart';
import '../../widgets/lite_frosted.dart';
import '../lite_audio_dsp.dart';
import '../lite_audio_link.dart';
import '../lite_audio_models.dart';
import '../widgets/lite_audio_controls.dart';
import 'lite_uac2_page.dart';

class LiteAudioSettingsPage extends StatefulWidget {
  const LiteAudioSettingsPage({super.key, required this.link});

  final LiteAudioLink link;

  @override
  State<LiteAudioSettingsPage> createState() => _LiteAudioSettingsPageState();
}

class _LiteAudioSettingsPageState extends State<LiteAudioSettingsPage> {
  String _section = 'engine';

  static const List<LiteTabItem> _tabs = <LiteTabItem>[
    LiteTabItem('引擎', 'engine'),
    LiteTabItem('EQ', 'eq'),
    LiteTabItem('动态', 'dynamics'),
    LiteTabItem('FX', 'fx'),
    LiteTabItem('音量', 'volume'),
  ];

  void _select(Object next) {
    if (next case final String value when value != _section) {
      setState(() => _section = value);
      if (kDebugMode) {
        LitePerfMonitor.count('audio_tab_change');
        LitePerfMonitor.event('audio_tab_change', <String, Object?>{
          'target': value,
        });
      }
    }
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      backgroundColor: LitePalette.of(context).paper,
      body: SafeArea(
        child: ListenableBuilder(
          listenable: widget.link,
          builder: (BuildContext context, Widget? child) {
            if (kDebugMode) LitePerfMonitor.count('audio_page_build');
            final LiteAudioConfig config = widget.link.config;
            return ListView(
              key: const PageStorageKey<String>('lite-audio-settings'),
              physics: const AlwaysScrollableScrollPhysics(
                parent: LiteScrollPhysics(),
              ),
              padding: const EdgeInsets.only(bottom: liteDetailBottomInset),
              children: <Widget>[
                const LitePageHeading(
                  title: '高级音频',
                  index: 'AU',
                  caption: 'AUDIO / 行动模式音频链路',
                ),
                LiteAudioGuide(
                  title: '只作用于行动模式',
                  body:
                      '完全模式继续使用默认音频链路。这里的设置立即写入 Lite 专用存储，'
                      '并在当前音频会话可用时即时应用；拖动中的连续改动会合并提交，避免反复重启效果链。',
                  status: widget.link.dspStatus.active ? '处理中' : '待命',
                  accent: true,
                ),
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 4, 20, 12),
                  child: LiteSegmentedTabs(
                    items: _tabs,
                    selected: _section,
                    onSelected: _select,
                  ),
                ),
                AnimatedSwitcher(
                  duration: const Duration(milliseconds: 180),
                  switchInCurve: Curves.easeOut,
                  switchOutCurve: Curves.easeIn,
                  child: KeyedSubtree(
                    key: ValueKey<String>(_section),
                    child: switch (_section) {
                      'eq' => _EqualizerSection(
                        link: widget.link,
                        config: config,
                      ),
                      'dynamics' => _DynamicsSection(
                        link: widget.link,
                        config: config,
                      ),
                      'fx' => _FxSection(link: widget.link, config: config),
                      'volume' => _VolumeSection(
                        link: widget.link,
                        config: config,
                      ),
                      _ => _EngineSection(link: widget.link, config: config),
                    },
                  ),
                ),
                const LiteSectionHeading(
                  index: 'US',
                  title: 'USB 音频 UAC2',
                  caption: 'DEVICE / FORMAT / ADVANCED',
                ),
                Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 20),
                  child: LiteSurfaceCard(
                    accent: widget.link.uac2Status.active,
                    child: LiteSettingRow(
                      key: const ValueKey<String>('lite-uac2-entry'),
                      title: '设备、格式与高级选项',
                      subtitle: widget.link.uac2Status.active
                          ? '当前输出：${widget.link.uac2Status.routeLabel.isEmpty ? widget.link.uac2Status.deviceId : widget.link.uac2Status.routeLabel}'
                          : '连接 USB DAC 后在这里选择输入输出格式和实验性策略',
                      value: widget.link.uac2Status.stateLabel,
                      onTap: () => Navigator.of(context).push(
                        MaterialPageRoute<void>(
                          builder: (_) => LiteUac2Page(link: widget.link),
                        ),
                      ),
                    ),
                  ),
                ),
              ],
            );
          },
        ),
      ),
    );
  }
}

class _EngineSection extends StatelessWidget {
  const _EngineSection({required this.link, required this.config});

  final LiteAudioLink link;
  final LiteAudioConfig config;

  static const List<(LiteAudioEngine, String, String, String)> _engines =
      <(LiteAudioEngine, String, String, String)>[
        (
          LiteAudioEngine.androidManaged,
          '系统托管',
          'SYSTEM MEDIA PLAYER',
          '跟随 Android 混音器和系统采样率，兼容性最好；插入 USB DAC 时由系统自动路由。',
        ),
        (
          LiteAudioEngine.lowLatency,
          '低延迟',
          'LOW LATENCY',
          '使用 Android 低延迟音频属性并降低调度缓冲；设备不支持时仍会安全回落到系统路径。',
        ),
        (
          LiteAudioEngine.usbDac,
          'USB DAC 优先',
          'PREFERRED USB OUTPUT',
          '把当前 MediaPlayer 首选输出固定到所选 UAC2 设备；这是系统混音器内首选路由，不等同于绕过混音器。',
        ),
      ];

  @override
  Widget build(BuildContext context) {
    final LiteEngineStatus status = link.engineStatus;
    final LiteDspStatus dsp = link.dspStatus;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '三种播放后端，同一播放权威',
          body: '三种模式共用现有 BasicAudioChannel，不复制队列或播放状态。切换时会在原位置重建输出会话，避免 UI 与声音脱节。',
          status: status.sessionId == null ? '待播放' : '已生效',
        ),
        if (status.error.isNotEmpty)
          LiteAudioStatusLine(text: status.error, warning: true)
        else
          LiteAudioStatusLine(
            text:
                '${_engineName(status.engine)} · ${status.lowLatency ? '低延迟属性' : '标准媒体属性'}'
                '${status.sessionId == null ? ' · 尚无会话' : ' · 会话 ${status.sessionId}'}',
          ),
        if (dsp.active || dsp.skipped.isNotEmpty)
          LiteAudioStatusLine(
            text:
                '${dsp.active ? '已应用 ${dsp.applied.join('、')}' : '尚未应用效果'}'
                '${dsp.skipped.isEmpty ? '' : '；${dsp.skipped.join('；')}'}',
            warning: dsp.skipped.isNotEmpty,
          ),
        const LiteSectionHeading(index: 'EN', title: '播放引擎', caption: 'ENGINE'),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                for (final (
                      LiteAudioEngine engine,
                      String title,
                      String caption,
                      String description,
                    )
                    in _engines)
                  _EngineRow(
                    key: ValueKey<String>('lite-engine-${engine.name}'),
                    engine: engine,
                    title: title,
                    caption: caption,
                    description: description,
                    selected: config.engine == engine,
                    status: config.engine == engine ? status : null,
                    onSelect: () =>
                        unawaited(link.update(config.copyWith(engine: engine))),
                  ),
              ],
            ),
          ),
        ),
        LiteAudioGuide(
          title: '什么时候选哪个',
          body:
              '日常音乐优先系统托管；需要交互更跟手时试低延迟；外接 DAC 且系统路由错误时才选 USB DAC 优先。'
              '设为首选路由并不宣称“比特完美”，真正的直通需要设备、系统与原生 USB 音频链路同时支持。',
        ),
      ],
    );
  }
}

class _EngineRow extends StatelessWidget {
  const _EngineRow({
    required this.engine,
    required this.title,
    required this.caption,
    required this.description,
    required this.selected,
    required this.onSelect,
    this.status,
    super.key,
  });

  final LiteAudioEngine engine;
  final String title;
  final String caption;
  final String description;
  final bool selected;
  final LiteEngineStatus? status;
  final VoidCallback onSelect;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return InkWell(
      onTap: onSelect,
      child: Container(
        padding: const EdgeInsets.symmetric(vertical: 13),
        decoration: BoxDecoration(
          border: Border(bottom: BorderSide(color: palette.line, width: .7)),
        ),
        child: Row(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            Container(
              width: 34,
              height: 34,
              alignment: Alignment.center,
              color: selected ? LitePalette.amber : palette.paper,
              child: Text(
                switch (engine) {
                  LiteAudioEngine.androidManaged => 'SYS',
                  LiteAudioEngine.lowLatency => 'LL',
                  LiteAudioEngine.usbDac => 'USB',
                },
                style: TextStyle(
                  color: selected ? palette.paper : palette.ink,
                  fontSize: 9,
                  fontWeight: FontWeight.w700,
                ),
              ),
            ),
            const SizedBox(width: 12),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Row(
                    children: <Widget>[
                      Expanded(
                        child: Text(
                          title,
                          style: TextStyle(
                            color: palette.ink,
                            fontSize: 13,
                            fontWeight: FontWeight.w600,
                          ),
                        ),
                      ),
                      if (selected)
                        Text(
                          status?.sessionId != null
                              ? '已生效'
                              : (status?.active == true ? '已配置' : '当前'),
                          style: TextStyle(color: palette.muted, fontSize: 9),
                        ),
                    ],
                  ),
                  const SizedBox(height: 2),
                  Text(
                    caption,
                    style: TextStyle(
                      color: palette.muted,
                      fontSize: 8,
                      letterSpacing: .7,
                    ),
                  ),
                  const SizedBox(height: 7),
                  Text(
                    description,
                    style: TextStyle(
                      color: palette.muted,
                      fontSize: 10,
                      height: 1.45,
                    ),
                  ),
                  if (selected && status?.error.isNotEmpty == true) ...<Widget>[
                    const SizedBox(height: 6),
                    Text(
                      status!.error,
                      style: TextStyle(
                        color: palette.muted,
                        fontSize: 9,
                        fontWeight: FontWeight.w600,
                      ),
                    ),
                  ],
                ],
              ),
            ),
            const SizedBox(width: 10),
            LiteIcon(
              selected ? LiteGlyph.chevronDown : LiteGlyph.chevronRight,
              size: 14,
              color: palette.muted,
            ),
          ],
        ),
      ),
    );
  }
}

class _EqualizerSection extends StatelessWidget {
  const _EqualizerSection({required this.link, required this.config});

  final LiteAudioLink link;
  final LiteAudioConfig config;

  static const List<(String, List<double>)> _presets = <(String, List<double>)>[
    ('平坦', <double>[0, 0, 0, 0, 0, 0, 0, 0, 0, 0]),
    ('低音增强', <double>[6, 5, 4, 2, 0, -1, -2, -2, -2, -2]),
    ('人声', <double>[-2, -2, -1, 1, 3, 4, 3, 1, -1, -2]),
    ('高音增强', <double>[-2, -2, -2, -1, 0, 1, 3, 4, 5, 6]),
    ('柔和', <double>[-.5, -.2, .3, .8, 1.1, .7, .2, .9, 1.2, .8]),
  ];

  Future<void> _applyPreset(List<double> gains) async {
    await link.update(
      config.copyWith(eq: config.eq.copyWith(enabled: true), graphicEq: gains),
    );
    await link.flush();
  }

  Future<void> _reset() async {
    await link.update(
      config.copyWith(
        eq: config.eq.copyWith(preampDb: 0, tone: const LiteToneControl()),
        graphicEq: const <double>[0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
      ),
    );
    await link.flush();
  }

  void _setBand(int index, double value) {
    final List<double> gains = List<double>.of(config.graphicEq);
    gains[index] = value;
    unawaited(link.update(config.copyWith(graphicEq: gains)));
  }

  @override
  Widget build(BuildContext context) {
    final bool enabled = config.eq.enabled;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '前置放大负责余量，图示均衡器负责频响',
          body:
              '提升多个频段会叠加峰值。先降前置放大留出余量，再用低/中/高音和 10 段图示均衡器塑形；'
              '低/中/高音与 10 段增益会在发送给系统效果链时合并。',
          status: enabled ? '已开启' : '旁路',
        ),
        const LiteSectionHeading(
          index: 'EQ',
          title: '均衡器',
          caption: 'PREAMP / TONE / GRAPHIC',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-eq-toggle'),
                  title: '启用均衡器',
                  subtitle: 'EQUALIZER MASTER',
                  description: '关闭后保留参数但不创建均衡器效果。',
                  value: enabled,
                  onChanged: (bool value) => unawaited(
                    link.update(
                      config.copyWith(eq: config.eq.copyWith(enabled: value)),
                    ),
                  ),
                ),
                Row(
                  children: <Widget>[
                    Expanded(
                      child: Text(
                        '预设',
                        style: TextStyle(
                          color: LitePalette.of(context).ink,
                          fontSize: 12,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                    ),
                    LiteTerminalButton(
                      key: const ValueKey<String>('lite-eq-reset'),
                      label: '重置',
                      onPressed: () => unawaited(_reset()),
                    ),
                  ],
                ),
                const SizedBox(height: 10),
                Wrap(
                  spacing: 8,
                  runSpacing: 8,
                  children: <Widget>[
                    for (final (String name, List<double> gains) in _presets)
                      LiteTerminalButton(
                        key: ValueKey<String>('lite-eq-preset-$name'),
                        label: name,
                        onPressed: () => unawaited(_applyPreset(gains)),
                      ),
                  ],
                ),
                const SizedBox(height: 12),
                LiteAudioEqGraph(
                  gains: config.graphicEq,
                  toneLowDb: config.eq.tone.lowDb,
                  toneMidDb: config.eq.tone.midDb,
                  toneHighDb: config.eq.tone.highDb,
                  enabled: enabled,
                ),
                const SizedBox(height: 8),
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-eq-preamp'),
                  title: '前置放大',
                  description: '降低可给后续增益留余量；正值会提高削波风险。',
                  valueLabel: _db(config.eq.preampDb),
                  value: config.eq.preampDb,
                  min: -24,
                  max: 24,
                  divisions: 48,
                  onChanged: enabled
                      ? (double value) => unawaited(
                          link.update(
                            config.copyWith(
                              eq: config.eq.copyWith(preampDb: value),
                            ),
                          ),
                        )
                      : null,
                  onChangeEnd: (_) => unawaited(link.flush()),
                ),
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'TM',
          title: '低中高音',
          caption: 'BASS / MID / TREBLE',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                _ToneSlider(
                  key: const ValueKey<String>('lite-tone-low'),
                  title: '低音',
                  valueLabel: _db(config.eq.tone.lowDb),
                  value: config.eq.tone.lowDb,
                  enabled: enabled,
                  onChanged: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        eq: config.eq.copyWith(
                          tone: config.eq.tone.copyWith(lowDb: value),
                        ),
                      ),
                    ),
                  ),
                  onEnd: (_) => unawaited(link.flush()),
                ),
                _ToneSlider(
                  key: const ValueKey<String>('lite-tone-mid'),
                  title: '中音',
                  valueLabel: _db(config.eq.tone.midDb),
                  value: config.eq.tone.midDb,
                  enabled: enabled,
                  onChanged: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        eq: config.eq.copyWith(
                          tone: config.eq.tone.copyWith(midDb: value),
                        ),
                      ),
                    ),
                  ),
                  onEnd: (_) => unawaited(link.flush()),
                ),
                _ToneSlider(
                  key: const ValueKey<String>('lite-tone-high'),
                  title: '高音',
                  valueLabel: _db(config.eq.tone.highDb),
                  value: config.eq.tone.highDb,
                  enabled: enabled,
                  onChanged: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        eq: config.eq.copyWith(
                          tone: config.eq.tone.copyWith(highDb: value),
                        ),
                      ),
                    ),
                  ),
                  onEnd: (_) => unawaited(link.flush()),
                ),
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'GE',
          title: '图形均衡器',
          caption: '10-BAND / 32 HZ — 16 KHZ',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                for (
                  int index = 0;
                  index < LiteAudioConfig.graphicBandCount;
                  index++
                )
                  LiteAudioSliderRow(
                    key: ValueKey<String>('lite-graphic-eq-$index'),
                    title: _frequencyLabel(
                      LiteAudioConfig.defaultGraphicFrequenciesHz[index],
                    ),
                    description: index == 0
                        ? '超低频：增加量感，也最容易挤占动态余量。'
                        : index == 9
                        ? '空气感与齿音区：过高容易刺耳。'
                        : '',
                    valueLabel: _db(config.graphicEq[index]),
                    value: config.graphicEq[index],
                    min: -20,
                    max: 20,
                    divisions: 40,
                    onChanged: enabled
                        ? (double value) => _setBand(index, value)
                        : null,
                    onChangeEnd: (_) => unawaited(link.flush()),
                  ),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

class _ToneSlider extends StatelessWidget {
  const _ToneSlider({
    required this.title,
    required this.valueLabel,
    required this.value,
    required this.enabled,
    required this.onChanged,
    required this.onEnd,
    super.key,
  });

  final String title;
  final String valueLabel;
  final double value;
  final bool enabled;
  final ValueChanged<double> onChanged;
  final ValueChanged<double> onEnd;

  @override
  Widget build(BuildContext context) => LiteAudioSliderRow(
    title: title,
    valueLabel: valueLabel,
    value: value,
    min: -20,
    max: 20,
    divisions: 40,
    onChanged: enabled ? onChanged : null,
    onChangeEnd: onEnd,
  );
}

class _DynamicsSection extends StatelessWidget {
  const _DynamicsSection({required this.link, required this.config});

  final LiteAudioLink link;
  final LiteAudioConfig config;

  Future<void> _resetDynamics() async {
    await link.update(
      config.copyWith(
        compressor: const LiteCompressorConfig(),
        limiter: const LiteLimiterConfig(),
      ),
    );
    await link.flush();
  }

  @override
  Widget build(BuildContext context) {
    final LiteCompressorConfig compressor = config.compressor;
    final LiteLimiterConfig limiter = config.limiter;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '先压缩动态，再用限制器守最后一道峰值',
          body:
              '压缩器平滑超过阈值的峰值并提高平均响度；限制器只处理接近 0 dBFS 的瞬态。'
              '两者会写入同一个系统动态处理会话，关闭时保留参数。',
          status: compressor.enabled || limiter.enabled ? '运行中' : '旁路',
        ),
        LiteAudioSectionHeading(
          index: 'CO',
          title: '压缩器',
          caption: 'COMPRESSOR',
          action: LiteTerminalButton(
            label: '重置动态',
            onPressed: () => unawaited(_resetDynamics()),
          ),
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-compressor-toggle'),
                  title: '启用压缩器',
                  subtitle: 'COMPRESSOR',
                  description: '降低大音量段，抬升细节；阈值过高时几乎不动作。',
                  value: compressor.enabled,
                  onChanged: (bool value) => unawaited(
                    link.update(
                      config.copyWith(
                        compressor: compressor.copyWith(enabled: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-compressor-threshold'),
                  title: '阈值',
                  valueLabel: _db(compressor.thresholdDb),
                  value: compressor.thresholdDb,
                  min: -36,
                  max: 0,
                  divisions: 72,
                  enabled: compressor.enabled,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        compressor: compressor.copyWith(thresholdDb: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-compressor-ratio'),
                  title: '压缩比',
                  valueLabel: '${compressor.ratio.toStringAsFixed(1)}:1',
                  value: compressor.ratio,
                  min: 1,
                  max: 12,
                  divisions: 22,
                  enabled: compressor.enabled,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        compressor: compressor.copyWith(ratio: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-compressor-attack'),
                  title: '启动时间',
                  valueLabel: '${compressor.attackMs.round()} ms',
                  value: compressor.attackMs,
                  min: 1,
                  max: 100,
                  divisions: 99,
                  enabled: compressor.enabled,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        compressor: compressor.copyWith(attackMs: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-compressor-release'),
                  title: '释放时间',
                  valueLabel: '${compressor.releaseMs.round()} ms',
                  value: compressor.releaseMs,
                  min: 20,
                  max: 500,
                  divisions: 96,
                  enabled: compressor.enabled,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        compressor: compressor.copyWith(releaseMs: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-compressor-makeup'),
                  title: '补偿增益',
                  valueLabel: _db(compressor.makeupGainDb),
                  value: compressor.makeupGainDb,
                  min: -20,
                  max: 20,
                  divisions: 40,
                  enabled: compressor.enabled,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        compressor: compressor.copyWith(makeupGainDb: value),
                      ),
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'LM',
          title: '限制器',
          caption: 'LIMITER / ANTI-CLIP',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-limiter-toggle'),
                  title: '启用限制器',
                  subtitle: 'OUTPUT CEILING',
                  description: '限制器应位于效果链末端；防止削波开启时会强制启用。',
                  value: limiter.enabled || config.antlClip,
                  onChanged: (bool value) => unawaited(
                    link.update(
                      config.copyWith(
                        antlClip: value ? config.antlClip : false,
                        limiter: limiter.copyWith(enabled: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-limiter-input'),
                  title: '输入增益',
                  valueLabel: _db(limiter.inputGainDb),
                  value: limiter.inputGainDb,
                  min: 0,
                  max: 12,
                  divisions: 24,
                  enabled: limiter.enabled || config.antlClip,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        limiter: limiter.copyWith(inputGainDb: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-limiter-ceiling'),
                  title: '输出上限',
                  valueLabel: _db(limiter.ceilingDb),
                  value: limiter.ceilingDb,
                  min: -12,
                  max: -.1,
                  divisions: 119,
                  enabled: limiter.enabled || config.antlClip,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        limiter: limiter.copyWith(ceilingDb: value),
                      ),
                    ),
                  ),
                ),
                _dynamicsSlider(
                  key: const ValueKey<String>('lite-limiter-release'),
                  title: '释放时间',
                  valueLabel: '${limiter.releaseMs.round()} ms',
                  value: limiter.releaseMs,
                  min: 20,
                  max: 300,
                  divisions: 56,
                  enabled: limiter.enabled || config.antlClip,
                  onValue: (double value) => unawaited(
                    link.update(
                      config.copyWith(
                        limiter: limiter.copyWith(releaseMs: value),
                      ),
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }

  Widget _dynamicsSlider({
    required Key key,
    required String title,
    required String valueLabel,
    required double value,
    required double min,
    required double max,
    required int divisions,
    required bool enabled,
    required ValueChanged<double> onValue,
  }) => LiteAudioSliderRow(
    key: key,
    title: title,
    valueLabel: valueLabel,
    value: value,
    min: min,
    max: max,
    divisions: divisions,
    onChanged: enabled ? onValue : null,
    onChangeEnd: (_) => unawaited(link.flush()),
  );
}

class _FxSection extends StatelessWidget {
  const _FxSection({required this.link, required this.config});

  final LiteAudioLink link;
  final LiteAudioConfig config;

  Future<void> _editIr(BuildContext context) async {
    final TextEditingController path = TextEditingController(
      text: config.convolver.path,
    );
    final TextEditingController name = TextEditingController(
      text: config.convolver.displayName,
    );
    final bool? save = await showDialog<bool>(
      context: context,
      builder: (BuildContext dialogContext) => AlertDialog(
        title: const Text('卷积脉冲响应'),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          children: <Widget>[
            TextField(
              controller: path,
              decoration: const InputDecoration(
                labelText: 'IR 文件路径或 URI',
                hintText: '/storage/emulated/0/Download/room.wav',
              ),
            ),
            const SizedBox(height: 12),
            TextField(
              controller: name,
              decoration: const InputDecoration(labelText: '显示名称'),
            ),
          ],
        ),
        actions: <Widget>[
          TextButton(
            onPressed: () => Navigator.of(dialogContext).pop(false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.of(dialogContext).pop(true),
            child: const Text('保存'),
          ),
        ],
      ),
    );
    if (save == true) {
      await link.update(
        config.copyWith(
          convolver: config.convolver.copyWith(
            path: path.text.trim(),
            displayName: name.text.trim(),
          ),
        ),
      );
      await link.flush();
    }
    path.dispose();
    name.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final LiteFxConfig fx = config.fx;
    final LiteConvolverConfig convolver = config.convolver;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '空间与时间分成系统效果和预留 DSP',
          body:
              'Android 公共效果链可以准确落地混响大小、阻尼、湿声和立体声宽度；'
              '延迟、反馈、节拍与滤波参数会完整保存并发送给后端，但当前系统后端没有原生延迟网络，'
              '所以状态区会明确标记“未应用”，不会伪装成功。卷积 IR 同样先提供配置接口。',
          status: fx.enabled ? '已启用' : '旁路',
          accent: true,
        ),
        LiteAudioSectionHeading(
          index: 'FX',
          title: '空间与时间',
          caption: 'SPATIAL & TIME',
          action: LiteTerminalButton(
            label: '重置 FX',
            onPressed: () => unawaited(() async {
              await link.update(config.copyWith(fx: const LiteFxConfig()));
              await link.flush();
            }()),
          ),
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-fx-toggle'),
                  title: '启用空间与时间',
                  subtitle: 'CREATIVE FX',
                  description: '关闭后保留全部旋钮值，但停用混响与宽度扩展。',
                  value: fx.enabled,
                  onChanged: (bool value) => unawaited(
                    link.update(
                      config.copyWith(fx: fx.copyWith(enabled: value)),
                    ),
                  ),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-balance'),
                  link: link,
                  config: config,
                  title: '左右平衡',
                  description: '负值偏左，正值偏右；0 为居中。',
                  valueLabel: _balance(fx.balance),
                  value: fx.balance,
                  min: -1,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(balance: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-tempo'),
                  link: link,
                  config: config,
                  title: '节拍倍率',
                  description: '1.00x 保持原速。',
                  valueLabel: '${fx.tempo.toStringAsFixed(2)}x',
                  value: fx.tempo,
                  min: .5,
                  max: 2,
                  divisions: 60,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(tempo: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-damp'),
                  link: link,
                  config: config,
                  title: '高频阻尼',
                  description: '越高，混响尾音越暗。',
                  valueLabel: _percent(fx.damp),
                  value: fx.damp,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(damp: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-filter'),
                  link: link,
                  config: config,
                  title: '滤波频率',
                  description: '延迟反馈网络的低通截止，当前作为原生 DSP 预留参数。',
                  valueLabel: _frequencyLabel(fx.filterHz.round()),
                  value: fx.filterHz,
                  min: 200,
                  max: 18000,
                  divisions: 71,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(filterHz: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-delay'),
                  link: link,
                  config: config,
                  title: '延迟',
                  description: '回声间隔，当前作为原生 DSP 预留参数。',
                  valueLabel: '${fx.delayMs.round()} ms',
                  value: fx.delayMs,
                  min: 10,
                  max: 1600,
                  divisions: 159,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(delayMs: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-size'),
                  link: link,
                  config: config,
                  title: '空间大小',
                  description: '映射到混响衰减时间与密度。',
                  valueLabel: _percent(fx.size),
                  value: fx.size,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(size: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-mix'),
                  link: link,
                  config: config,
                  title: '湿声混合',
                  description: '0% 为全干声，100% 为全效果声。',
                  valueLabel: _percent(fx.mix),
                  value: fx.mix,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(mix: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-feedback'),
                  link: link,
                  config: config,
                  title: '反馈',
                  description: '当前映射到反射电平；原生延迟网络会将此值用于回授。',
                  valueLabel: _percent(fx.feedback),
                  value: fx.feedback,
                  min: 0,
                  max: .95,
                  divisions: 38,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(feedback: value),
                ),
                _FxSlider(
                  key: const ValueKey<String>('lite-fx-width'),
                  link: link,
                  config: config,
                  title: '立体声宽度',
                  description: '小于 100% 收窄，大于 100% 扩展；系统 Virtualizer 只处理扩展部分。',
                  valueLabel: _width(fx.width),
                  value: fx.width,
                  min: 0,
                  max: 2,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(width: value),
                ),
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'CV',
          title: '卷积脉冲响应',
          caption: 'CONVOLUTION / INTERFACE',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-convolver-toggle'),
                  title: '启用卷积',
                  subtitle: 'IMPULSE RESPONSE',
                  description: '保存 IR 路径与混合比例；系统后端不支持的会话会在状态里说明。',
                  value: convolver.enabled,
                  onChanged: (bool value) => unawaited(
                    link.update(
                      config.copyWith(
                        convolver: convolver.copyWith(enabled: value),
                      ),
                    ),
                  ),
                ),
                const SizedBox(height: 12),
                Row(
                  children: <Widget>[
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: <Widget>[
                          Text(
                            convolver.displayName.isEmpty
                                ? '尚未选择 IR'
                                : convolver.displayName,
                            style: TextStyle(
                              color: LitePalette.of(context).ink,
                              fontSize: 12,
                              fontWeight: FontWeight.w600,
                            ),
                          ),
                          const SizedBox(height: 3),
                          Text(
                            convolver.path.isEmpty
                                ? '支持 WAV / FLAC / AIFF 接口'
                                : convolver.path,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: TextStyle(
                              color: LitePalette.of(context).muted,
                              fontSize: 9,
                            ),
                          ),
                        ],
                      ),
                    ),
                    const SizedBox(width: 10),
                    LiteTerminalButton(
                      key: const ValueKey<String>('lite-convolver-path'),
                      label: '设置 IR',
                      onPressed: () => unawaited(_editIr(context)),
                    ),
                  ],
                ),
                const SizedBox(height: 12),
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-convolver-mix'),
                  title: '卷积湿声',
                  valueLabel: _percent(convolver.mix),
                  value: convolver.mix,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  onChanged: convolver.enabled
                      ? (double value) => unawaited(
                          link.update(
                            config.copyWith(
                              convolver: convolver.copyWith(mix: value),
                            ),
                          ),
                        )
                      : null,
                  onChangeEnd: (_) => unawaited(link.flush()),
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

class _FxSlider extends StatelessWidget {
  const _FxSlider({
    required this.link,
    required this.config,
    required this.title,
    required this.description,
    required this.valueLabel,
    required this.value,
    required this.min,
    required this.max,
    required this.divisions,
    required this.enabled,
    required this.onValue,
    super.key,
  });

  final LiteAudioLink link;
  final LiteAudioConfig config;
  final String title;
  final String description;
  final String valueLabel;
  final double value;
  final double min;
  final double max;
  final int divisions;
  final bool enabled;
  final LiteFxConfig Function(double value) onValue;

  @override
  Widget build(BuildContext context) => LiteAudioSliderRow(
    title: title,
    description: description,
    valueLabel: valueLabel,
    value: value,
    min: min,
    max: max,
    divisions: divisions,
    onChanged: enabled
        ? (double value) =>
              unawaited(link.update(config.copyWith(fx: onValue(value))))
        : null,
    onChangeEnd: (_) => unawaited(link.flush()),
  );
}

class _VolumeSection extends StatelessWidget {
  const _VolumeSection({required this.link, required this.config});

  final LiteAudioLink link;
  final LiteAudioConfig config;

  @override
  Widget build(BuildContext context) {
    final int boostMb = volumeBoostMb(config.extendedVolume);
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '扩展音量是增益，不是系统音量',
          body: '扩展音量只给 Lite 的媒体会话增加增益，不修改设备系统音量。防削波会强制启用限制器并把峰值压在设定上限下方。',
          status: config.extendedVolume > 1
              ? '+${(boostMb / 100).toStringAsFixed(2)} dB'
              : '0 dB',
          accent: config.extendedVolume > 1 || config.antlClip,
        ),
        const LiteSectionHeading(
          index: 'VL',
          title: '扩展音量与安全',
          caption: 'GAIN / ANTI-CLIP',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-extended-volume'),
                  title: '扩展音量',
                  description: '100% 为原始增益，200% 约为 +6 dB。',
                  valueLabel:
                      '${(config.extendedVolume * 100).round()}% · +${(boostMb / 100).toStringAsFixed(1)} dB',
                  value: config.extendedVolume,
                  min: 1,
                  max: 2,
                  divisions: 20,
                  onChanged: (double value) => unawaited(
                    link.update(config.copyWith(extendedVolume: value)),
                  ),
                  onChangeEnd: (_) => unawaited(link.flush()),
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-anti-clip'),
                  title: '防止削波',
                  subtitle: 'ANTI-CLIPPING',
                  description: '强制启用末端限制器；限制器参数仍可在动态页调整。',
                  value: config.antlClip,
                  onChanged: (bool value) =>
                      unawaited(link.update(config.copyWith(antlClip: value))),
                ),
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'FD',
          title: '手动暂停淡入淡出',
          caption: 'MANUAL PAUSE / RESUME ONLY',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: LiteAudioSliderRow(
              key: const ValueKey<String>('lite-fade-duration'),
              title: '淡入淡出时长',
              description: '只响应播放页和播放条上的手动暂停、继续。切歌、首次起播和系统媒体控制不触发；0 ms 等同关闭。',
              valueLabel: '${config.fade.durationMs} ms',
              value: config.fade.durationMs.toDouble(),
              min: 0,
              max: 1000,
              divisions: 40,
              onChanged: (double value) => unawaited(
                link.update(
                  config.copyWith(
                    fade: config.fade.copyWith(durationMs: value.round()),
                  ),
                ),
              ),
              onChangeEnd: (_) => unawaited(link.flush()),
            ),
          ),
        ),
        LiteAudioGuide(
          title: '交叉淡化接口已保留',
          body:
              '数据结构保留切歌交叉淡化所需的时长与模式语义，但本轮不会在切歌时执行首尾重叠，'
              '以免改变现有队列、缓存与无缝播放行为。',
        ),
      ],
    );
  }
}

String _db(double value) =>
    '${value >= 0 ? '+' : ''}${value.toStringAsFixed(1)} dB';

String _percent(double value) => '${(value * 100).round()}%';

String _balance(double value) {
  if (value.abs() < .01) return '中央';
  return '${value > 0 ? 'R' : 'L'} ${(value.abs() * 100).round()}%';
}

String _width(double value) {
  final int percent = (value * 100).round();
  if ((value - 1).abs() < .01) return '$percent% 中性';
  return value > 1 ? '$percent% 扩展' : '$percent% 收窄';
}

String _frequencyLabel(num hz) {
  if (hz >= 1000) {
    final double value = hz / 1000;
    return '${value.toStringAsFixed(value >= 10 ? 0 : 1)} kHz';
  }
  return '${hz.round()} Hz';
}

String _engineName(LiteAudioEngine engine) => switch (engine) {
  LiteAudioEngine.androidManaged => '系统托管',
  LiteAudioEngine.lowLatency => '低延迟',
  LiteAudioEngine.usbDac => 'USB DAC 优先',
};
