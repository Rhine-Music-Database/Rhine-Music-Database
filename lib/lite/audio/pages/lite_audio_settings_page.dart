import 'package:flutter/material.dart';

import '../../app/lite_theme.dart';
import '../../widgets/lite_controls.dart';
import '../../widgets/lite_frosted.dart';
import '../lite_audio_models.dart';
import '../lite_audio_link.dart';
import 'lite_uac2_page.dart';

class LiteAudioSettingsPage extends StatelessWidget {
  const LiteAudioSettingsPage({super.key, required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      backgroundColor: LitePalette.of(context).paper,
      body: SafeArea(
        child: ListenableBuilder(
          listenable: link,
          builder: (BuildContext context, Widget? child) => ListView(
            key: const PageStorageKey<String>('lite-audio-settings'),
            physics: const AlwaysScrollableScrollPhysics(
              parent: LiteScrollPhysics(),
            ),
            padding: const EdgeInsets.only(bottom: liteDetailBottomInset),
            children: <Widget>[
              const LitePageHeading(
                title: '高级音频',
                index: 'AU',
                caption: 'AUDIO / 高级音频设置',
              ),
              const LiteSectionHeading(
                index: 'EN',
                title: '引擎',
                caption: 'ENGINE',
              ),
              _EngineCard(link: link),
              const LiteSectionHeading(
                index: 'EQ',
                title: '均衡器',
                caption: 'EQUALIZER',
              ),
              _EqualizerCard(link: link),
              const LiteSectionHeading(
                index: 'DY',
                title: '动态',
                caption: 'DYNAMICS',
              ),
              _DynamicsCard(link: link),
              const LiteSectionHeading(
                index: 'FX',
                title: 'FX',
                caption: 'SPATIAL & TIME',
              ),
              _FxCard(link: link),
              const LiteSectionHeading(
                index: 'VL',
                title: '音量',
                caption: 'VOLUME & SAFETY',
              ),
              _VolumeCard(link: link),
              const LiteSectionHeading(
                index: 'US',
                title: 'USB 音频 UAC2',
                caption: 'USB AUDIO',
              ),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: LiteSurfaceCard(
                  child: LiteSettingRow(
                    key: const ValueKey<String>('lite-uac2-entry'),
                    title: '设备、格式与高级选项',
                    value: link.uac2Status.active ? '已连接' : '未连接',
                    onTap: () => Navigator.of(context).push(
                      MaterialPageRoute<void>(
                        builder: (_) => LiteUac2Page(link: link),
                      ),
                    ),
                  ),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _EngineCard extends StatelessWidget {
  const _EngineCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    const List<(LiteAudioEngine, String, String)> engines =
        <(LiteAudioEngine, String, String)>[
          (LiteAudioEngine.androidManaged, '系统托管', 'SYSTEM MANAGED'),
          (LiteAudioEngine.lowLatency, '低延迟', 'LOW LATENCY'),
          (LiteAudioEngine.usbDac, 'USB DAC', 'USB DAC'),
        ];
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            for (final (LiteAudioEngine engine, String title, String caption)
                in engines) ...<Widget>[
              LiteSettingRow(
                title: title,
                subtitle: caption,
                value: link.config.engine == engine ? '当前' : '选择',
                control: LiteChoiceBox(
                  label: link.config.engine == engine ? '当前' : '选择',
                  selected: link.config.engine == engine,
                  onTap: () =>
                      link.update(link.config.copyWith(engine: engine)),
                ),
              ),
            ],
          ],
        ),
      ),
    );
  }
}

class _EqualizerCard extends StatelessWidget {
  const _EqualizerCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    final bool enabled = link.config.eq.enabled;
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            _toggleRow(
              context,
              title: '启用均衡器',
              subtitle: 'PREAMP + TONE + GRAPHIC',
              value: enabled,
              onChanged: (bool value) => link.update(
                link.config.copyWith(
                  eq: link.config.eq.copyWith(enabled: value),
                ),
              ),
            ),
            _slider(
              context,
              value: link.config.eq.preampDb,
              min: -24,
              max: 12,
              divisions: 36,
              label: '前置放大 ${link.config.eq.preampDb.toStringAsFixed(1)} dB',
              onChanged: enabled
                  ? (double value) => link.update(
                      link.config.copyWith(
                        eq: link.config.eq.copyWith(preampDb: value),
                      ),
                    )
                  : null,
            ),
            _slider(
              context,
              value: link.config.eq.tone.lowDb,
              min: -12,
              max: 12,
              divisions: 24,
              label: '低音 ${link.config.eq.tone.lowDb.toStringAsFixed(1)} dB',
              onChanged: enabled
                  ? (double value) => link.update(
                      link.config.copyWith(
                        eq: link.config.eq.copyWith(
                          tone: link.config.eq.tone.copyWith(lowDb: value),
                        ),
                      ),
                    )
                  : null,
            ),
            _slider(
              context,
              value: link.config.eq.tone.midDb,
              min: -12,
              max: 12,
              divisions: 24,
              label: '中音 ${link.config.eq.tone.midDb.toStringAsFixed(1)} dB',
              onChanged: enabled
                  ? (double value) => link.update(
                      link.config.copyWith(
                        eq: link.config.eq.copyWith(
                          tone: link.config.eq.tone.copyWith(midDb: value),
                        ),
                      ),
                    )
                  : null,
            ),
            _slider(
              context,
              value: link.config.eq.tone.highDb,
              min: -12,
              max: 12,
              divisions: 24,
              label: '高音 ${link.config.eq.tone.highDb.toStringAsFixed(1)} dB',
              onChanged: enabled
                  ? (double value) => link.update(
                      link.config.copyWith(
                        eq: link.config.eq.copyWith(
                          tone: link.config.eq.tone.copyWith(highDb: value),
                        ),
                      ),
                    )
                  : null,
            ),
          ],
        ),
      ),
    );
  }
}

class _DynamicsCard extends StatelessWidget {
  const _DynamicsCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            _toggleRow(
              context,
              title: '压缩器',
              subtitle: 'COMPRESSOR',
              value: link.config.compressor.enabled,
              onChanged: (bool value) => link.update(
                link.config.copyWith(
                  compressor: link.config.compressor.copyWith(enabled: value),
                ),
              ),
            ),
            _slider(
              context,
              value: link.config.compressor.thresholdDb,
              min: -60,
              max: 0,
              divisions: 60,
              label: '阈值 ${link.config.compressor.thresholdDb.round()} dB',
              onChanged: (double value) => link.update(
                link.config.copyWith(
                  compressor: link.config.compressor.copyWith(
                    thresholdDb: value,
                  ),
                ),
              ),
            ),
            _toggleRow(
              context,
              title: '限制器',
              subtitle: 'LIMITER',
              value: link.config.limiter.enabled,
              onChanged: (bool value) => link.update(
                link.config.copyWith(
                  limiter: link.config.limiter.copyWith(enabled: value),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _FxCard extends StatelessWidget {
  const _FxCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    final bool enabled = link.config.fx.enabled;
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            _toggleRow(
              context,
              title: '启用空间与时间',
              subtitle: 'SPATIAL & TIME',
              value: enabled,
              onChanged: (bool value) => link.update(
                link.config.copyWith(
                  fx: link.config.fx.copyWith(enabled: value),
                ),
              ),
            ),
            _slider(
              context,
              value: link.config.fx.width,
              min: 0,
              max: 3,
              divisions: 30,
              label: '宽度 ${link.config.fx.width.toStringAsFixed(1)}',
              onChanged: enabled
                  ? (double value) => link.update(
                      link.config.copyWith(
                        fx: link.config.fx.copyWith(width: value),
                      ),
                    )
                  : null,
            ),
            _toggleRow(
              context,
              title: '卷积脉冲响应',
              subtitle: 'CONVOLUTION / 接口预留',
              value: link.config.convolver.enabled,
              onChanged: (bool value) => link.update(
                link.config.copyWith(
                  convolver: link.config.convolver.copyWith(enabled: value),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _VolumeCard extends StatelessWidget {
  const _VolumeCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            _slider(
              context,
              value: link.config.extendedVolume,
              min: 1,
              max: 2,
              divisions: 20,
              label: '扩展音量 x${link.config.extendedVolume.toStringAsFixed(2)}',
              onChanged: (double value) =>
                  link.update(link.config.copyWith(extendedVolume: value)),
            ),
            _toggleRow(
              context,
              title: '防止削波',
              subtitle: 'ANTI-CLIPPING',
              value: link.config.antlClip,
              onChanged: (bool value) =>
                  link.update(link.config.copyWith(antlClip: value)),
            ),
            _slider(
              context,
              value: link.config.fade.durationMs.toDouble(),
              min: 0,
              max: 1000,
              divisions: 20,
              label: '人工暂停淡入淡出 ${link.config.fade.durationMs} ms',
              onChanged: (double value) => link.update(
                link.config.copyWith(
                  fade: link.config.fade.copyWith(durationMs: value.round()),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class LiteToggleRow extends StatelessWidget {
  const LiteToggleRow({
    super.key,
    required this.title,
    required this.subtitle,
    required this.value,
    required this.onChanged,
  });

  final String title;
  final String subtitle;
  final bool value;
  final ValueChanged<bool> onChanged;

  @override
  Widget build(BuildContext context) => LiteSettingRow(
    title: title,
    subtitle: subtitle,
    value: value ? '开' : '关',
    onTap: () => onChanged(!value),
    control: LiteChoiceBox(
      label: value ? '开' : '关',
      selected: value,
      onTap: () => onChanged(!value),
    ),
  );
}

Widget _slider(
  BuildContext context, {
  required double value,
  required double min,
  required double max,
  required int divisions,
  required String label,
  required void Function(double)? onChanged,
}) => Padding(
  padding: const EdgeInsets.symmetric(horizontal: 6),
  child: SliderTheme(
    data: SliderTheme.of(context).copyWith(
      activeTrackColor: LitePalette.amber,
      inactiveTrackColor: LitePalette.of(context).line,
      thumbColor: LitePalette.of(context).ink,
      trackHeight: 2,
      trackShape: const RectangularSliderTrackShape(),
      thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 3),
      overlayShape: SliderComponentShape.noOverlay,
      tickMarkShape: SliderTickMarkShape.noTickMark,
    ),
    child: SizedBox(
      height: 28,
      child: Slider(
        value: value,
        min: min,
        max: max,
        divisions: divisions,
        label: label,
        onChanged: onChanged,
      ),
    ),
  ),
);

Widget _toggleRow(
  BuildContext context, {
  required String title,
  required String subtitle,
  required bool value,
  required ValueChanged<bool> onChanged,
}) => LiteToggleRow(
  title: title,
  subtitle: subtitle,
  value: value,
  onChanged: onChanged,
);
