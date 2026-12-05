import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import '../../app/lite_theme.dart';
import '../../debug/lite_perf.dart';
import '../../widgets/lite_controls.dart';
import '../../widgets/lite_frosted.dart';
import '../autoeq/lite_autoeq_catalog.dart';
import '../lite_audio_dsp.dart';
import '../lite_audio_link.dart';
import '../lite_audio_models.dart';
import '../lite_audio_ports.dart';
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
    LiteTabItem('Engine', 'engine'),
    LiteTabItem('EQ', 'eq'),
    LiteTabItem('Dynamics', 'dynamics'),
    LiteTabItem('FX', 'fx'),
    LiteTabItem('Volume', 'volume'),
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
                  title: '声学调音',
                  index: 'AU',
                  caption: 'AUDIO / 音频链路',
                ),
                LiteAudioGuide(
                  title: '只在当前模式生效',
                  body: '其他模式使用默认音频链路和参数',
                  status: widget.link.dspStatus.active ? '处理中' : '等待',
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
                  index: 'DL',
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
                          : '连接 USB DAC 后配置权限、等时直传、格式、DSD 和恢复策略',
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
          '默认',
          'Default / Auto',
          'Flick Rust 解码后经 Oboe 交给 Android 音频混音器，兼容性最好',
        ),
        (
          LiteAudioEngine.lowLatency,
          '低延迟',
          'RUST / AAUDIO LOW LATENCY',
          '优先使用 AAudio，失败时自动回退',
        ),
        (
          LiteAudioEngine.usbDac,
          'DAC',
          'USB DAC / UAC2 ISOCHRONOUS',
          '授权独占后自动切换',
        ),
      ];

  @override
  Widget build(BuildContext context) {
    final LiteEngineStatus status = link.engineStatus;
    final LiteAudioEngine? errorEngine = status.errorTarget;
    final LiteDspStatus dsp = link.dspStatus;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        // LiteAudioGuide(
        //   title: '三种引擎都是真实的 Flick 原生输出',
        //   body:
        //       'Lite 的解码、DSP 和输出由 Flick Rust 引擎持有；系统托管、低延迟和 USB 直传只改变输出策略，不复制队列或播放状态。',
        //   status: status.active ? '引擎已配置' : '待配置',
        // ),
        const SizedBox(height: 20),
        LiteAudioStatusLine(
          text:
              '${_engineName(status.engine)} · ${status.lowLatency ? 'AAudio 低延迟' : '自适应输出'}'
              '${link.uac2Status.active ? ' · ${link.uac2Status.routeLabel}' : ''}'
              '${link.uac2Status.currentFormat == null ? '' : ' · ${link.uac2Status.currentFormat!.label}'}',
        ),
        if (dsp.active || dsp.skipped.isNotEmpty)
          // LiteAudioStatusLine(
          //   text:
          //       '${dsp.active ? '已应用 ${dsp.applied.join('、')}' : '尚未应用效果'}'
          //       '${dsp.skipped.isEmpty ? '' : '；${dsp.skipped.join('；')}'}',
          //   warning: dsp.skipped.isNotEmpty,
          // ),
          const LiteSectionHeading(
            index: 'EN',
            title: '播放引擎',
            caption: 'ENGINE',
          ),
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
                    error: errorEngine == engine ? status.error : '',
                    onSelect: () =>
                        unawaited(link.update(config.copyWith(engine: engine))),
                  ),
              ],
            ),
          ),
        ),
        LiteAudioGuide(
          title: 'NOTICE',
          body:
              '切换曲目后生效'
              '启用或禁用 DAC 模式后切换曲目前可能没有音频输出',
        ),
        // LiteAudioGuide(
        //   title: '什么时候选哪个',
        //   body:
        //       '日常播放选系统托管；需要更跟手时选低延迟；接入 UAC2 DAC 并验证权限后选 USB 直传。'
        //       'USB 直传失败会明确报错，不会悄悄退回系统混音器冒充成功。',
        // ),
        // LiteAudioGuide(
        //   title: '信号路径',
        //   body:
        //       'Flick Rust 解码 → 图形/参数均衡器 → 压缩器 → 空间与时间 FX → 卷积 IR → 末端限制器 → 音量。'
        //       'Bit-perfect 或原始流会旁路软件 DSP，避免处理链破坏逐位输出。',
        // ),
        Padding(
          padding: const EdgeInsets.fromLTRB(20, 10, 20, 0),
          child: Align(
            alignment: Alignment.centerLeft,
            child: LiteTerminalButton(
              key: const ValueKey<String>('lite-audio-reset'),
              label: '恢复默认值',
              onPressed: () => unawaited(_resetAll(context)),
            ),
          ),
        ),
      ],
    );
  }

  Future<void> _resetAll(BuildContext context) async {
    final bool? confirmed = await showDialog<bool>(
      context: context,
      builder: (BuildContext dialogContext) => AlertDialog(
        title: const Text('恢复高级音频默认值'),
        content: const Text('这会清除所有自定义设置'),
        actions: <Widget>[
          TextButton(
            onPressed: () => Navigator.of(dialogContext).pop(false),
            child: const Text('取消'),
          ),
          FilledButton(
            onPressed: () => Navigator.of(dialogContext).pop(true),
            child: const Text('恢复'),
          ),
        ],
      ),
    );
    if (confirmed != true) return;
    await link.routeUac2('');
    await link.update(const LiteAudioConfig());
    await link.flush();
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
    this.error = '',
    super.key,
  });

  final LiteAudioEngine engine;
  final String title;
  final String caption;
  final String description;
  final bool selected;
  final LiteEngineStatus? status;
  final String error;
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
                  LiteAudioEngine.androidManaged => 'DEA',
                  LiteAudioEngine.lowLatency => 'AAL',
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
                  if (error.isNotEmpty) ...<Widget>[
                    const SizedBox(height: 6),
                    Text(
                      error,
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
            // const SizedBox(width: 10),
            // LiteIcon(
            //   selected ? LiteGlyph.chevronDown : LiteGlyph.chevronRight,
            //   size: 14,
            //   color: palette.muted,
            // ),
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
    ('平直', <double>[0, 0, 0, 0, 0, 0, 0, 0, 0, 0]),
    ('低音增强', <double>[6, 5, 4, 2, 0, -1, -2, -2, -2, -2]),
    ('人声', <double>[-2, -2, -1, 1, 3, 4, 3, 1, -1, -2]),
    ('高音增强', <double>[-2, -2, -2, -1, 0, 1, 3, 4, 5, 6]),
    ('柔和', <double>[-.5, -.2, .3, .8, 1.1, .7, .2, .9, 1.2, .8]),
  ];

  Future<void> _applyPreset(List<double> gains) async {
    await link.update(
      config.copyWith(
        eq: config.eq.copyWith(enabled: true, autoEq: null),
        graphicEq: gains,
      ),
    );
    await link.flush();
  }

  Future<void> _reset() async {
    await link.update(
      config.copyWith(
        eq: config.eq.copyWith(
          preampDb: 0,
          tone: const LiteToneControl(),
          autoEq: null,
        ),
        graphicEq: const <double>[0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
      ),
    );
    await link.flush();
  }

  void _setBand(int index, double value) {
    final List<double> gains = List<double>.of(config.graphicEq);
    gains[index] = value;
    unawaited(
      link.update(
        config.copyWith(eq: config.eq.copyWith(autoEq: null), graphicEq: gains),
      ),
    );
  }

  void _setTone(LiteToneControl tone) {
    unawaited(
      link.update(
        config.copyWith(eq: config.eq.copyWith(tone: tone, autoEq: null)),
      ),
    );
  }

  Future<void> _chooseAutoEq(BuildContext context) async {
    LiteAutoEqEntry? applied;
    await showDialog<void>(
      context: context,
      builder: (BuildContext dialogContext) => _AutoEqDialog(
        onSelected: (LiteAutoEqEntry entry) async {
          applied = entry;
          await _applyAutoEq(entry);
        },
      ),
    );
    if (applied == null || !context.mounted) return;
    ScaffoldMessenger.of(context)
        .showSnackBar(SnackBar(content: Text('已应用 AutoEQ：${applied!.name}')));
  }

  Future<void> _applyAutoEq(LiteAutoEqEntry selected) async {
    await link.update(
      config.copyWith(
        eq: LiteEqualizerConfig(
          enabled: true,
          preampDb: selected.profile.preampDb,
          autoEq: selected.profile,
        ),
        graphicEq: const <double>[0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
      ),
    );
    await link.flush();
  }

  Future<void> _clearAutoEq() async {
    await link.update(config.copyWith(eq: config.eq.copyWith(autoEq: null)));
    await link.flush();
  }

  @override
  Widget build(BuildContext context) {
    final bool enabled = config.eq.enabled;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        // LiteAudioGuide(
        //   title: '前置放大负责余量，图示均衡器负责频响',
        //   body:
        //       '提升多个频段会叠加峰值。先降前置放大留出余量，再用低/中/高音和 10 段图示均衡器塑形；'
        //       '这些频段会变成 Flick Rust 的双二阶滤波器，直接进入原生 DSP 回调。',
        //   status: enabled ? '已开启' : '旁路',
        // ),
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
                const SizedBox(height: 12),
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
                if (config.eq.autoEq == null)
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
        const LiteAudioSectionHeading(
          index: 'AEQ',
          title: 'AutoEQ',
          caption: 'AUTOEQ / PARAMETRIC',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            accent: config.eq.autoEq != null,
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                Row(
                  children: <Widget>[
                    Expanded(
                      child: Text(
                        config.eq.autoEq?.name ?? '选择耳机型号',
                        style: TextStyle(
                          color: LitePalette.of(context).ink,
                          fontSize: 13,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                    ),
                    LiteTerminalButton(
                      key: const ValueKey<String>('lite-autoeq-entry'),
                      label: config.eq.autoEq == null ? '搜索' : '更换',
                      onPressed: () => unawaited(_chooseAutoEq(context)),
                    ),
                    if (config.eq.autoEq != null) ...<Widget>[
                      const SizedBox(width: 8),
                      LiteTerminalButton(
                        key: const ValueKey<String>('lite-autoeq-clear'),
                        label: '清除',
                        onPressed: () => unawaited(_clearAutoEq()),
                      ),
                    ],
                  ],
                ),
                const SizedBox(height: 8),
                Text(
                  config.eq.autoEq == null
                      ? '在线搜索配置'
                      : '${config.eq.autoEq!.measurementType} · ${config.eq.autoEq!.source} · '
                            '${config.eq.autoEq!.bands.length} 段 · 前置放大 ${_db(config.eq.autoEq!.preampDb)}',
                  style: TextStyle(
                    color: LitePalette.of(context).muted,
                    fontSize: 10,
                    height: 1.5,
                  ),
                ),
                if (config.eq.autoEq != null) ...<Widget>[
                  const SizedBox(height: 10),
                  Wrap(
                    spacing: 6,
                    runSpacing: 6,
                    children: <Widget>[
                      for (final LiteParametricEqBand band
                          in config.eq.autoEq!.bands.take(8))
                        Container(
                          padding: const EdgeInsets.symmetric(
                            horizontal: 7,
                            vertical: 4,
                          ),
                          color: LitePalette.of(context).surface,
                          child: Text(
                            '${_frequencyLabel(band.frequencyHz)} ${_db(band.gainDb)} '
                            'Q${band.q.toStringAsFixed(2)}',
                            style: TextStyle(
                              color: LitePalette.of(context).muted,
                              fontSize: 8,
                            ),
                          ),
                        ),
                    ],
                  ),
                  if (config.eq.autoEq!.bands.length > 8)
                    Padding(
                      padding: const EdgeInsets.only(top: 6),
                      child: Text(
                        '另有 ${config.eq.autoEq!.bands.length - 8} 段已写入 PEQ',
                        style: TextStyle(
                          color: LitePalette.of(context).muted,
                          fontSize: 9,
                        ),
                      ),
                    ),
                ],
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'BMT',
          title: '音调控制',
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
                  onChanged: (double value) =>
                      _setTone(config.eq.tone.copyWith(lowDb: value)),
                  onEnd: (_) => unawaited(link.flush()),
                ),
                _ToneSlider(
                  key: const ValueKey<String>('lite-tone-mid'),
                  title: '中音',
                  valueLabel: _db(config.eq.tone.midDb),
                  value: config.eq.tone.midDb,
                  enabled: enabled,
                  onChanged: (double value) =>
                      _setTone(config.eq.tone.copyWith(midDb: value)),
                  onEnd: (_) => unawaited(link.flush()),
                ),
                _ToneSlider(
                  key: const ValueKey<String>('lite-tone-high'),
                  title: '高音',
                  valueLabel: _db(config.eq.tone.highDb),
                  value: config.eq.tone.highDb,
                  enabled: enabled,
                  onChanged: (double value) =>
                      _setTone(config.eq.tone.copyWith(highDb: value)),
                  onEnd: (_) => unawaited(link.flush()),
                ),
              ],
            ),
          ),
        ),
        const LiteSectionHeading(
          index: 'GEQ',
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
                    // description: index == 0
                    //     ? '超低频：增加量感，也最容易挤占动态余量。'
                    //     : index == 9
                    //     ? '空气感与齿音区：过高容易刺耳。'
                    //     : '',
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
        // LiteAudioGuide(
        //   title: '先压缩动态，再用限制器守最后一道峰值',
        //   body:
        //       '压缩器平滑超过阈值的峰值并提高平均响度；限制器只处理接近 0 dBFS 的瞬态。'
        //       '两者由 Flick Rust 音频回调实时处理，限制器位于软件链末端；关闭时保留参数但不再处理声音。',
        //   status: compressor.enabled || limiter.enabled ? '运行中' : '旁路',
        // ),
        LiteAudioSectionHeading(
          index: 'CO',
          title: '压缩器',
          caption: 'COMPRESSOR',
          action: LiteTerminalButton(
            label: '重置',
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
                  // description: '降低大音量段，抬升细节；阈值过高时几乎不动作。',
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
                  // description: '限制器应位于效果链末端；防止削波开启时会强制启用。',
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
    final LiteIrFileSelection? picked = await MethodChannelLiteAudio()
        .pickIrFile();
    if (picked == null) return;
    await link.update(
      config.copyWith(
        convolver: config.convolver.copyWith(
          enabled: true,
          path: picked.path,
          displayName: picked.name,
        ),
      ),
    );
    await link.flush();
  }

  @override
  Widget build(BuildContext context) {
    final LiteFxConfig fx = config.fx;
    final LiteConvolverConfig convolver = config.convolver;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        // LiteAudioGuide(
        //   title: '空间与时间由 Flick 原生 FX 网络处理',
        //   body:
        //       '延迟、反馈、节拍、阻尼、滤波、湿声和宽度都进入 Flick Rust 音频回调；'
        //       '卷积 IR 在引擎线程之外解码与重采样，再无缝换入实时卷积器。',
        //   status: fx.enabled ? '已启用' : '旁路',
        //   accent: true,
        // ),
        LiteAudioSectionHeading(
          index: 'FX',
          title: '效果',
          caption: 'SPATIAL & TIME',
          action: LiteTerminalButton(
            label: '重置',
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
                  title: '启用 FX',
                  subtitle: 'CREATIVE FX',
                  // description: '关闭后保留全部旋钮值，但停用混响与宽度扩展。',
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
                  title: '平衡',
                  // description: '负值偏左，正值偏右；0 为居中。',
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
                  title: '速度',
                  // description: '1.00x 保持原速。',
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
                  title: '阻尼',
                  // description: '越高，混响尾音越暗。',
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
                  title: '滤波',
                  // description: '延迟反馈网络的低通截止，直接作用于原生 FX。',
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
                  // description: '回声间隔，直接写入原生延迟网络。',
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
                  title: '空间',
                  // description: '映射到混响衰减时间与密度。',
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
                  title: '混合',
                  // description: '0% 为全干声，100% 为全效果声。',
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
                  // description: '反馈越高，回声持续越久；接近上限时更接近自激边缘。',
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
                  title: '宽度',
                  // description: '小于 100% 收窄，大于 100% 扩展，由原生空间处理器执行。',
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
                  // description: '从文件选择器载入 WAV / FLAC / AIFF 脉冲响应；解码失败会保留上一份 IR。',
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
                            convolver.path.isEmpty ? '未选择文件' : convolver.path,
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
                      label: '选择 IR',
                      onPressed: () => unawaited(_editIr(context)),
                    ),
                    if (convolver.path.isNotEmpty) ...<Widget>[
                      const SizedBox(width: 8),
                      LiteTerminalButton(
                        key: const ValueKey<String>('lite-convolver-clear'),
                        label: '清除',
                        onPressed: () => unawaited(() async {
                          await link.update(
                            config.copyWith(
                              convolver: convolver.copyWith(
                                enabled: false,
                                path: '',
                                displayName: '',
                              ),
                            ),
                          );
                          await link.flush();
                        }()),
                      ),
                    ],
                  ],
                ),
                const SizedBox(height: 12),
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-convolver-mix'),
                  title: '混合',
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
    // required this.description,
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
  // final String description;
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
    // description: description,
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
        // LiteAudioGuide(
        //   title: '扩展音量是增益，不是系统音量',
        //   body: '扩展音量走 Flick 的源级增益路径，不修改设备系统音量。防削波会强制启用末端限制器，把峰值压在设定上限下方。',
        //   status: config.extendedVolume > 1
        //       ? '+${(boostMb / 100).toStringAsFixed(2)} dB'
        //       : '0 dB',
        //   accent: config.extendedVolume > 1 || config.antlClip,
        // ),
        const LiteSectionHeading(
          index: 'VL',
          title: '扩展',
          caption: 'GAIN / ANTI-CLIP',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-extended-volume'),
                  title: '音量增强',
                  // description: '100% 为原始增益，200% 约为 +6 dB。',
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
                  // description: '强制启用 Flick DSP 末端限制器；限制器参数仍可在动态页调整。',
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
          title: '暂停时淡入淡出',
          caption: 'MANUAL PAUSE / RESUME ONLY',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: LiteAudioSliderRow(
              key: const ValueKey<String>('lite-fade-duration'),
              title: '淡入淡出时长',
              // description: '只响应播放页和播放条上的手动暂停、继续。切歌、首次起播和系统媒体控制不触发；0 ms 等同关闭。',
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
        // LiteAudioGuide(
        //   title: '交叉淡化接口已保留',
        //   body:
        //       '数据结构保留切歌交叉淡化所需的时长与模式语义，但本轮不会在切歌时执行首尾重叠，'
        //       '以免改变现有队列、缓存与无缝播放行为。',
        // ),
      ],
    );
  }
}

class _AutoEqDialog extends StatefulWidget {
  const _AutoEqDialog({required this.onSelected});

  final Future<void> Function(LiteAutoEqEntry entry) onSelected;

  @override
  State<_AutoEqDialog> createState() => _AutoEqDialogState();
}

class _AutoEqDialogState extends State<_AutoEqDialog> {
  final LiteAutoEqCatalog _catalog = LiteAutoEqCatalog.instance;
  final TextEditingController _query = TextEditingController();
  List<LiteAutoEqEntry> _entries = const <LiteAutoEqEntry>[];
  List<String> _brands = const <String>[];
  List<LiteAutoEqSearchResult> _results = const <LiteAutoEqSearchResult>[];
  String? _brand;
  bool _loading = true;
  bool _applying = false;
  bool _searchingOnline = false;
  String _onlineMessage = '';
  bool _onlineFailed = false;
  String _error = '';

  @override
  void initState() {
    super.initState();
    unawaited(_load());
  }

  Future<void> _load() async {
    final Stopwatch watch = Stopwatch()..start();
    try {
      final List<LiteAutoEqEntry> entries = await _catalog.load();
      final List<String> brands = await _catalog.brands();
      if (!mounted) return;
      setState(() {
        _entries = entries;
        _brands = brands;
        _loading = false;
        _results = _catalog.search('', limit: 60);
      });
      watch.stop();
      if (kDebugMode) {
        LitePerfMonitor.duration('autoeq_dialog_load', watch.elapsed);
        LitePerfMonitor.event('autoeq_dialog_load', <String, Object?>{
          'entries': _entries.length,
          'brands': _brands.length,
        });
      }
    } on Object catch (error) {
      if (!mounted) return;
      setState(() {
        _loading = false;
        _error = 'AutoEQ 目录加载失败：$error';
      });
    }
  }

  void _search() {
    if (_entries.isEmpty) return;
    final Stopwatch watch = Stopwatch()..start();
    final List<LiteAutoEqSearchResult> results = _catalog.search(
      _query.text,
      brand: _brand,
      limit: 60,
    );
    setState(() => _results = results);
    watch.stop();
    if (kDebugMode) {
      LitePerfMonitor.duration('autoeq_search', watch.elapsed);
      LitePerfMonitor.event('autoeq_search', <String, Object?>{
        'query': _query.text,
        'brand': _brand ?? '',
        'results': _results.length,
      });
    }
  }

  Future<void> _apply(LiteAutoEqEntry entry) async {
    if (_applying) return;
    setState(() => _applying = true);
    await widget.onSelected(entry);
    if (mounted) Navigator.of(context).pop();
  }

  Future<void> _searchOnline() async {
    if (_searchingOnline) return;
    FocusScope.of(context).unfocus();
    final String query = _query.text.trim();
    if (query.isEmpty) return;
    String brand = _brand ?? '';
    String model = query;
    if (brand.isEmpty) {
      final String known = _brands.firstWhere(
        (String value) => query.toLowerCase().startsWith(value.toLowerCase()),
        orElse: () => '',
      );
      if (known.isNotEmpty) {
        brand = known;
        model = query.substring(known.length).trim();
      }
    }
    setState(() {
      _searchingOnline = true;
      _onlineMessage = '正在查询 AutoEQ 上游固定版本...';
      _onlineFailed = false;
    });
    LiteAutoEqEntry? entry;
    try {
      entry = await _catalog.fetchOnline(brand, model);
    } on Object {
      entry = null;
    }
    if (!mounted) return;
    setState(() {
      _searchingOnline = false;
      if (entry == null) {
        _onlineFailed = true;
        _onlineMessage = '没有找到唯一匹配或网络查询失败';
      } else {
        final LiteAutoEqEntry found = entry;
        _onlineFailed = false;
        _onlineMessage = '找到 ${found.name}';
        _results = <LiteAutoEqSearchResult>[
          LiteAutoEqSearchResult(found, 999),
          ..._results.where(
            (LiteAutoEqSearchResult result) =>
                result.entry.profile.id != found.profile.id,
          ),
        ];
      }
    });
  }

  @override
  void dispose() {
    _query.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Dialog(
      backgroundColor: palette.paper,
      child: ConstrainedBox(
        constraints: BoxConstraints(
          maxWidth: 560,
          maxHeight: MediaQuery.sizeOf(context).height * .84,
        ),
        child: Padding(
          padding: const EdgeInsets.fromLTRB(18, 16, 18, 14),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.stretch,
            children: <Widget>[
              Row(
                children: <Widget>[
                  Expanded(
                    child: Text(
                      // 'AutoEQ 耳机曲线',
                      'AutoEQ',
                      style: TextStyle(
                        color: palette.ink,
                        fontSize: 16,
                        fontWeight: FontWeight.w600,
                      ),
                    ),
                  ),
                  LiteTerminalButton(
                    label: '关闭',
                    onPressed: () => Navigator.of(context).pop(),
                  ),
                ],
              ),
              const SizedBox(height: 4),
              Text(
                '按品牌或型号检索匹配',
                style: TextStyle(
                  color: palette.muted,
                  fontSize: 9,
                  height: 1.45,
                ),
              ),
              const SizedBox(height: 12),
              TextField(
                key: const ValueKey<String>('lite-autoeq-search'),
                controller: _query,
                enabled: !_loading,
                textInputAction: TextInputAction.search,
                onChanged: (_) => _search(),
                decoration: const InputDecoration(
                  labelText: '搜索品牌或型号',
                  hintText: '建议使用英文',
                  prefixIcon: Icon(Icons.search),
                ),
              ),
              const SizedBox(height: 10),
              DropdownButtonFormField<String?>(
                initialValue: _brand,
                decoration: const InputDecoration(labelText: '品牌筛选'),
                items: <DropdownMenuItem<String?>>[
                  const DropdownMenuItem<String?>(
                    value: null,
                    child: Text('全部品牌'),
                  ),
                  for (final String brand in _brands)
                    DropdownMenuItem<String?>(value: brand, child: Text(brand)),
                ],
                onChanged: _loading
                    ? null
                    : (String? value) {
                        setState(() => _brand = value);
                        _search();
                      },
              ),
              const SizedBox(height: 10),
              Row(
                children: <Widget>[
                  LiteTerminalButton(
                    key: const ValueKey<String>('lite-autoeq-online'),
                    label: _searchingOnline ? '查询中' : '在线搜索',
                    onPressed: _loading || _searchingOnline
                        ? null
                        : () => unawaited(_searchOnline()),
                  ),
                  if (_onlineMessage.isNotEmpty) ...<Widget>[
                    const SizedBox(width: 10),
                    Expanded(
                      child: Text(
                        _onlineMessage,
                        style: TextStyle(
                          color: _onlineFailed
                              ? LitePalette.amber
                              : palette.muted,
                          fontSize: 9,
                          height: 1.4,
                        ),
                      ),
                    ),
                  ],
                ],
              ),
              const SizedBox(height: 10),
              Expanded(
                child: _loading
                    ? const Center(child: CircularProgressIndicator())
                    : _error.isNotEmpty
                    ? SingleChildScrollView(
                        child: LiteAudioStatusLine(text: _error, warning: true),
                      )
                    : _results.isEmpty
                    ? Center(
                        child: Text(
                          '没有匹配的 AutoEQ 型号',
                          style: TextStyle(color: palette.muted, fontSize: 11),
                        ),
                      )
                    : ListView.separated(
                        itemCount: _results.length,
                        separatorBuilder: (_, _) =>
                            Divider(height: 1, color: palette.line),
                        itemBuilder: (BuildContext context, int index) {
                          final LiteAutoEqEntry entry = _results[index].entry;
                          return InkWell(
                            key: ValueKey<String>(
                              'lite-autoeq-result-${entry.profile.id}',
                            ),
                            onTap: _applying
                                ? null
                                : () => unawaited(_apply(entry)),
                            child: Padding(
                              padding: const EdgeInsets.symmetric(vertical: 10),
                              child: Row(
                                children: <Widget>[
                                  Expanded(
                                    child: Column(
                                      crossAxisAlignment:
                                          CrossAxisAlignment.start,
                                      children: <Widget>[
                                        Text(
                                          entry.name,
                                          style: TextStyle(
                                            color: palette.ink,
                                            fontSize: 11,
                                            fontWeight: FontWeight.w600,
                                          ),
                                        ),
                                        const SizedBox(height: 2),
                                        Text(
                                          '${entry.profile.measurementType} · '
                                          '${entry.profile.source} · '
                                          '${entry.profile.bands.length} 段',
                                          style: TextStyle(
                                            color: palette.muted,
                                            fontSize: 8,
                                          ),
                                        ),
                                      ],
                                    ),
                                  ),
                                  Text(
                                    _db(entry.profile.preampDb),
                                    style: TextStyle(
                                      color: palette.muted,
                                      fontSize: 9,
                                    ),
                                  ),
                                  const SizedBox(width: 8),
                                  LiteTerminalButton(
                                    key: ValueKey<String>(
                                      'lite-autoeq-apply-${entry.profile.id}',
                                    ),
                                    label: '应用',
                                    onPressed: _applying
                                        ? null
                                        : () => unawaited(_apply(entry)),
                                  ),
                                ],
                              ),
                            ),
                          );
                        },
                      ),
              ),
            ],
          ),
        ),
      ),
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
