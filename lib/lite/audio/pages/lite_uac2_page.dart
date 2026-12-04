import 'package:flutter/material.dart';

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
      appBar: AppBar(title: const Text('USB 音频 UAC2')),
      body: ListenableBuilder(
        listenable: widget.link,
        builder: (BuildContext context, Widget? child) => ListView(
          padding: const EdgeInsets.all(20),
          children: <Widget>[
            _Section(
              title: '设备信息',
              children: <Widget>[
                if (widget.link.uac2Devices.isEmpty)
                  const ListTile(title: Text('未连接'))
                else
                  for (final LiteUac2Device device in widget.link.uac2Devices)
                    ListTile(
                      title: Text(device.name.isEmpty ? 'USB 设备' : device.name),
                      subtitle: Text(
                        '${device.manufacturer} · VID ${device.vendorId.toRadixString(16)} '
                        'PID ${device.productId.toRadixString(16)}',
                      ),
                      trailing: widget.link.uac2Status.active && widget.link.uac2Status.deviceId == device.id
                          ? const Icon(Icons.usb)
                          : const Icon(Icons.chevron_right),
                      onTap: () => widget.link.routeUac2(device.id),
                    ),
                if (widget.link.uac2Status.error.isNotEmpty)
                  Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 16),
                    child: Text(widget.link.uac2Status.error),
                  ),
              ],
            ),
            _Section(
              title: '音频格式',
              children: <Widget>[
                RadioListTile<LiteUac2FormatPreference>(
                  title: const Text('最高质量'),
                  value: LiteUac2FormatPreference.highestQuality,
                  groupValue: widget.link.config.uac2.formatPreference,
                  onChanged: (LiteUac2FormatPreference? value) => _update(value),
                ),
                RadioListTile<LiteUac2FormatPreference>(
                  title: const Text('兼容模式'),
                  value: LiteUac2FormatPreference.compatibility,
                  groupValue: widget.link.config.uac2.formatPreference,
                  onChanged: (LiteUac2FormatPreference? value) => _update(value),
                ),
                RadioListTile<LiteUac2FormatPreference>(
                  title: const Text('自定义'),
                  value: LiteUac2FormatPreference.custom,
                  groupValue: widget.link.config.uac2.formatPreference,
                  onChanged: (LiteUac2FormatPreference? value) => _update(value),
                ),
              ],
            ),
            _Section(
              title: '实验性',
              children: <Widget>[
                SwitchListTile(
                  title: const Text('Bit-perfect'),
                  value: widget.link.config.uac2.bitPerfect,
                  onChanged: (bool value) => _updateSettings(
                    widget.link.config.uac2.copyWith(bitPerfect: value),
                  ),
                ),
                SwitchListTile(
                  title: const Text('原始流'),
                  value: widget.link.config.uac2.rawStream,
                  onChanged: (bool value) => _updateSettings(
                    widget.link.config.uac2.copyWith(rawStream: value),
                  ),
                ),
                SwitchListTile(
                  title: const Text('DSD 提示'),
                  value: widget.link.config.uac2.dsdHint,
                  onChanged: (bool value) => _updateSettings(
                    widget.link.config.uac2.copyWith(dsdHint: value),
                  ),
                ),
              ],
            ),
            _Section(
              title: '高级',
              children: <Widget>[
                SwitchListTile(
                  title: const Text('自动恢复'),
                  value: widget.link.config.uac2.autoReconnect,
                  onChanged: (bool value) => _updateSettings(
                    widget.link.config.uac2.copyWith(autoReconnect: value),
                  ),
                ),
                Slider(
                  value: widget.link.config.uac2.bufferSize.toDouble(),
                  min: 64,
                  max: 16384,
                  label: 'Buffer ${widget.link.config.uac2.bufferSize}',
                  onChanged: (double value) => _updateSettings(
                    widget.link.config.uac2.copyWith(bufferSize: value.round()),
                  ),
                ),
                SwitchListTile(
                  title: const Text('开发者诊断'),
                  value: widget.link.config.uac2.developerDiagnostics,
                  onChanged: (bool value) => _updateSettings(
                    widget.link.config.uac2.copyWith(developerDiagnostics: value),
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  void _update(LiteUac2FormatPreference? value) {
    if (value == null) return;
    widget.link.updateUac2(
      widget.link.config.uac2.copyWith(formatPreference: value),
    );
  }

  void _updateSettings(LiteUac2Settings value) {
    widget.link.updateUac2(value);
  }
}

class _Section extends StatelessWidget {
  const _Section({required this.title, required this.children});

  final String title;
  final List<Widget> children;

  @override
  Widget build(BuildContext context) {
    return Card(
      margin: const EdgeInsets.only(bottom: 16),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: <Widget>[
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 16, 16, 8),
            child: Text(title, style: Theme.of(context).textTheme.titleMedium),
          ),
          ...children,
        ],
      ),
    );
  }
}
