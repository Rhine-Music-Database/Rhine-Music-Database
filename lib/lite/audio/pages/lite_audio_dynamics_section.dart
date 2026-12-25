// lite_audio_dynamics_section.dart - 区块索引: [dynamics-section] [dynamics-slider]
// 压缩器与限制器区：动态范围控制与防削波输出上限。

import 'dart:async';

import 'package:material_ui/material_ui.dart';

import '../../widgets/lite_controls.dart';
import '../lite_audio_link.dart';
import '../lite_audio_models.dart';
import '../widgets/lite_audio_controls.dart';
import 'lite_audio_settings_format.dart';

// [dynamics-section]
class LiteDynamicsSection extends StatelessWidget {
  const LiteDynamicsSection({
    required this.link,
    required this.config,
    super.key,
  });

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
                  valueLabel: formatDb(compressor.thresholdDb),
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
                  valueLabel: formatDb(compressor.makeupGainDb),
                  value: compressor.makeupGainDb,
                  min: -12,
                  max: 12,
                  divisions: 24,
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
                  // 防削波（antlClip）强制显示为开启；手动关闭时同时清除该标记。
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
                  valueLabel: formatDb(limiter.inputGainDb),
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
                  valueLabel: formatDb(limiter.ceilingDb),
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

  // [dynamics-slider]
  // 压缩器/限制器共用滑条构造；拖动中只写参数，松手才 flush 持久化。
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
