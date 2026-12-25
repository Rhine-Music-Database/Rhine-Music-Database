// lite_audio_fx_section.dart - 区块索引: [fx-section] [fx-slider]
// 空间/时间 FX 与卷积 IR 区：混响网络参数与脉冲响应文件装载。

import 'dart:async';

import 'package:material_ui/material_ui.dart';

import '../../app/lite_theme.dart';
import '../../widgets/lite_controls.dart';
import '../lite_audio_link.dart';
import '../lite_audio_models.dart';
import '../lite_audio_ports.dart';
import '../widgets/lite_audio_controls.dart';
import 'lite_audio_settings_format.dart';

// [fx-section]
class LiteFxSection extends StatelessWidget {
  const LiteFxSection({
    required this.link,
    required this.config,
    super.key,
  });

  final LiteAudioLink link;
  final LiteAudioConfig config;

  // 选择 IR 文件后立即启用卷积并写入路径；解码在原生侧异步完成，
  // 失败时保留上一份 IR，不改 UI 状态。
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
                  value: fx.enabled,
                  onChanged: (bool value) => unawaited(
                    link.update(
                      config.copyWith(fx: fx.copyWith(enabled: value)),
                    ),
                  ),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-balance'),
                  link: link,
                  config: config,
                  title: '平衡',
                  valueLabel: formatBalance(fx.balance),
                  value: fx.balance,
                  min: -1,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(balance: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-tempo'),
                  link: link,
                  config: config,
                  title: '速度',
                  valueLabel: '${fx.tempo.toStringAsFixed(2)}x',
                  value: fx.tempo,
                  min: .5,
                  max: 2,
                  divisions: 60,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(tempo: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-damp'),
                  link: link,
                  config: config,
                  title: '阻尼',
                  valueLabel: formatPercent(fx.damp),
                  value: fx.damp,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(damp: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-filter'),
                  link: link,
                  config: config,
                  title: '滤波',
                  valueLabel: formatFrequency(fx.filterHz.round()),
                  value: fx.filterHz,
                  min: 200,
                  max: 18000,
                  divisions: 71,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(filterHz: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-delay'),
                  link: link,
                  config: config,
                  title: '延迟',
                  valueLabel: '${fx.delayMs.round()} ms',
                  value: fx.delayMs,
                  min: 10,
                  max: 1600,
                  divisions: 159,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(delayMs: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-size'),
                  link: link,
                  config: config,
                  title: '空间',
                  valueLabel: formatPercent(fx.size),
                  value: fx.size,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(size: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-mix'),
                  link: link,
                  config: config,
                  title: '混合',
                  valueLabel: formatPercent(fx.mix),
                  value: fx.mix,
                  min: 0,
                  max: 1,
                  divisions: 40,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(mix: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-feedback'),
                  link: link,
                  config: config,
                  title: '反馈',
                  valueLabel: formatPercent(fx.feedback),
                  value: fx.feedback,
                  min: 0,
                  max: .95,
                  divisions: 38,
                  enabled: fx.enabled,
                  onValue: (double value) => fx.copyWith(feedback: value),
                ),
                LiteFxSlider(
                  key: const ValueKey<String>('lite-fx-width'),
                  link: link,
                  config: config,
                  title: '宽度',
                  valueLabel: formatWidth(fx.width),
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
                  valueLabel: formatPercent(convolver.mix),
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

// [fx-slider]
/// FX 参数滑条：onValue 只返回补丁后的 LiteFxConfig，
/// 更新与 flush 统一在此收口，调用处不重复处理持久化。
class LiteFxSlider extends StatelessWidget {
  const LiteFxSlider({
    required this.link,
    required this.config,
    required this.title,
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
