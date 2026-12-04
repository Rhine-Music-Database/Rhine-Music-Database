import 'package:flutter/material.dart';

import '../../app/lite_theme.dart';
import '../../widgets/lite_controls.dart';
import '../../widgets/lite_frosted.dart';
import '../lite_audio_models.dart';
import '../lite_audio_link.dart';

class LiteUac2Page extends StatefulWidget {
  const LiteUac2Page({super.key, required this.link});

  final LiteAudioLink link;

  @override
  State<LiteUac2Page> createState() => _LiteUac2PageState();
}

class _LiteUac2PageState extends State<LiteUac2Page> {
  @override
  void initState() {
    super.initState();
    widget.link.refreshUac2();
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      backgroundColor: LitePalette.of(context).paper,
      body: SafeArea(
        child: ListenableBuilder(
          listenable: widget.link,
          builder: (BuildContext context, Widget? child) => ListView(
            key: const PageStorageKey<String>('lite-uac2'),
            physics: const AlwaysScrollableScrollPhysics(
              parent: LiteScrollPhysics(),
            ),
            padding: const EdgeInsets.only(bottom: liteDetailBottomInset),
            children: <Widget>[
              LitePageHeading(
                title: 'USB 音频',
                index: 'US',
                caption: 'UAC2 / 设备与格式',
              ),
              Align(
                alignment: Alignment.centerLeft,
                child: Padding(
                  padding: const EdgeInsets.symmetric(horizontal: 20),
                  child: LiteChoiceBox(
                    label: '返回',
                    selected: false,
                    onTap: () => Navigator.of(context).maybePop(),
                  ),
                ),
              ),
              const LiteSectionHeading(
                index: 'DV',
                title: '设备信息',
                caption: 'DEVICE',
              ),
              _DeviceCard(link: widget.link),
              const LiteSectionHeading(
                index: 'FM',
                title: '音频格式',
                caption: 'FORMAT',
              ),
              _FormatCard(link: widget.link),
              const LiteSectionHeading(
                index: 'EX',
                title: '实验性',
                caption: 'EXPERIMENTAL',
              ),
              _ExperimentalCard(link: widget.link),
              const LiteSectionHeading(
                index: 'AD',
                title: '高级',
                caption: 'ADVANCED',
              ),
              _AdvancedCard(link: widget.link),
            ],
          ),
        ),
      ),
    );
  }
}

class _DeviceCard extends StatelessWidget {
  const _DeviceCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            if (link.uac2Devices.isEmpty)
              LiteSettingRow(title: '未连接', subtitle: 'NO DEVICE', value: '等待接入')
            else
              for (final LiteUac2Device device in link.uac2Devices)
                LiteSettingRow(
                  key: ValueKey<String>('lite-uac2-${device.id}'),
                  title: device.name.isEmpty ? 'USB 设备' : device.name,
                  subtitle:
                      '${device.manufacturer} · VID ${device.vendorId.toRadixString(16)} '
                      'PID ${device.productId.toRadixString(16)} · '
                      '${device.sampleRates.isEmpty ? '格式未知' : '${device.sampleRates.reduce((a, b) => a > b ? a : b)} Hz'}',
                  value:
                      link.uac2Status.active &&
                          link.uac2Status.deviceId == device.id
                      ? '已连接'
                      : '连接',
                  onTap: () => link.routeUac2(device.id),
                ),
            if (link.uac2Status.error.isNotEmpty)
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 8, 20, 4),
                child: Text(
                  link.uac2Status.error,
                  style: TextStyle(
                    color: LitePalette.of(context).muted,
                    fontSize: 10,
                  ),
                ),
              ),
          ],
        ),
      ),
    );
  }
}

class _FormatCard extends StatelessWidget {
  const _FormatCard({required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    const List<(LiteUac2FormatPreference, String, String)> formats =
        <(LiteUac2FormatPreference, String, String)>[
          (LiteUac2FormatPreference.highestQuality, '最高质量', 'HIGHEST'),
          (LiteUac2FormatPreference.compatibility, '兼容模式', 'COMPATIBILITY'),
          (LiteUac2FormatPreference.custom, '自定义', 'CUSTOM'),
        ];
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            for (final (
                  LiteUac2FormatPreference preference,
                  String title,
                  String caption,
                )
                in formats)
              LiteSettingRow(
                title: title,
                subtitle: caption,
                value: link.config.uac2.formatPreference == preference
                    ? '当前'
                    : '选择',
                control: LiteChoiceBox(
                  label: link.config.uac2.formatPreference == preference
                      ? '当前'
                      : '选择',
                  selected: link.config.uac2.formatPreference == preference,
                  onTap: () => link.updateUac2(
                    link.config.uac2.copyWith(formatPreference: preference),
                  ),
                ),
              ),
          ],
        ),
      ),
    );
  }
}

class _ExperimentalCard extends StatelessWidget {
  const _ExperimentalCard({required this.link});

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
              title: 'Bit-perfect',
              subtitle: '实验性输出',
              value: link.config.uac2.bitPerfect,
              onChanged: (bool value) =>
                  link.updateUac2(link.config.uac2.copyWith(bitPerfect: value)),
            ),
            _toggleRow(
              context,
              title: '原始流',
              subtitle: 'RAW STREAM',
              value: link.config.uac2.rawStream,
              onChanged: (bool value) =>
                  link.updateUac2(link.config.uac2.copyWith(rawStream: value)),
            ),
            _toggleRow(
              context,
              title: 'DSD 提示',
              subtitle: 'DSD HINT',
              value: link.config.uac2.dsdHint,
              onChanged: (bool value) =>
                  link.updateUac2(link.config.uac2.copyWith(dsdHint: value)),
            ),
          ],
        ),
      ),
    );
  }

  Widget _toggleRow(
    BuildContext context, {
    required String title,
    required String subtitle,
    required bool value,
    required ValueChanged<bool> onChanged,
  }) => LiteSettingRow(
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

class _AdvancedCard extends StatelessWidget {
  const _AdvancedCard({required this.link});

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
              title: '自动恢复',
              subtitle: 'AUTO RECONNECT',
              value: link.config.uac2.autoReconnect,
              onChanged: (bool value) => link.updateUac2(
                link.config.uac2.copyWith(autoReconnect: value),
              ),
            ),
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 20, vertical: 4),
              child: Text(
                'Buffer ${link.config.uac2.bufferSize}',
                style: TextStyle(
                  color: LitePalette.of(context).muted,
                  fontSize: 10,
                ),
              ),
            ),
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 14),
              child: SliderTheme(
                data: SliderTheme.of(context).copyWith(
                  activeTrackColor: LitePalette.amber,
                  inactiveTrackColor: LitePalette.of(context).line,
                  thumbColor: LitePalette.of(context).ink,
                  trackHeight: 2,
                  trackShape: const RectangularSliderTrackShape(),
                  thumbShape: const RoundSliderThumbShape(
                    enabledThumbRadius: 3,
                  ),
                  overlayShape: SliderComponentShape.noOverlay,
                  tickMarkShape: SliderTickMarkShape.noTickMark,
                ),
                child: SizedBox(
                  height: 28,
                  child: Slider(
                    value: link.config.uac2.bufferSize.toDouble(),
                    min: 64,
                    max: 16384,
                    label: '${link.config.uac2.bufferSize}',
                    onChanged: (double value) => link.updateUac2(
                      link.config.uac2.copyWith(bufferSize: value.round()),
                    ),
                  ),
                ),
              ),
            ),
            _toggleRow(
              context,
              title: '开发者诊断',
              subtitle: 'DEVELOPER DIAGNOSTICS',
              value: link.config.uac2.developerDiagnostics,
              onChanged: (bool value) => link.updateUac2(
                link.config.uac2.copyWith(developerDiagnostics: value),
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget _toggleRow(
    BuildContext context, {
    required String title,
    required String subtitle,
    required bool value,
    required ValueChanged<bool> onChanged,
  }) => LiteSettingRow(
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
