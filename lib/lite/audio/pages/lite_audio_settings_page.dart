import 'package:flutter/material.dart';

import '../lite_audio_models.dart';
import '../lite_audio_link.dart';
import 'lite_uac2_page.dart';

class LiteAudioSettingsPage extends StatelessWidget {
  const LiteAudioSettingsPage({super.key, required this.link});

  final LiteAudioLink link;

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: const Text('高级音频设置')),
      body: ListenableBuilder(
        listenable: link,
        builder: (BuildContext context, Widget? child) => ListView(
          padding: const EdgeInsets.all(20),
          children: <Widget>[
            _Section(
              title: '引擎',
              children: <Widget>[
                RadioListTile<LiteAudioEngine>(
                  title: const Text('系统托管'),
                  value: LiteAudioEngine.androidManaged,
                  groupValue: link.config.engine,
                  onChanged: (LiteAudioEngine? value) => value == null
                      ? null
                      : _update(link.config.copyWith(engine: value)),
                ),
                RadioListTile<LiteAudioEngine>(
                  title: const Text('低延迟'),
                  value: LiteAudioEngine.lowLatency,
                  groupValue: link.config.engine,
                  onChanged: (LiteAudioEngine? value) => value == null ? null : _update(link.config.copyWith(engine: value)),
                ),
                RadioListTile<LiteAudioEngine>(
                  title: const Text('USB DAC'),
                  value: LiteAudioEngine.usbDac,
                  groupValue: link.config.engine,
                  onChanged: (LiteAudioEngine? value) => value == null ? null : _update(link.config.copyWith(engine: value)),
                ),
              ],
            ),
            _Section(
              title: '均衡器',
              children: <Widget>[
                SwitchListTile(
                  title: const Text('启用均衡器'),
                  value: link.config.eq.enabled,
                  onChanged: (bool value) => _update(
                    link.config.copyWith(
                      eq: link.config.eq.copyWith(enabled: value),
                    ),
                  ),
                ),
                Slider(
                  value: link.config.eq.preampDb,
                  min: -24,
                  max: 12,
                  label: '${link.config.eq.preampDb.toStringAsFixed(1)} dB',
                  divisions: 36,
                  onChanged: link.config.eq.enabled
                      ? (double value) => _update(
                          link.config.copyWith(
                            eq: link.config.eq.copyWith(preampDb: value),
                          ),
                        )
                      : null,
                ),
                Slider(
                  value: link.config.eq.tone.lowDb,
                  min: -12,
                  max: 12,
                  label: '低音 ${link.config.eq.tone.lowDb.toStringAsFixed(1)} dB',
                  divisions: 24,
                  onChanged: link.config.eq.enabled
                      ? (double value) => _update(
                          link.config.copyWith(
                            eq: link.config.eq.copyWith(
                              tone: link.config.eq.tone.copyWith(lowDb: value),
                            ),
                          ),
                        )
                      : null,
                ),
                Slider(
                  value: link.config.eq.tone.midDb,
                  min: -12,
                  max: 12,
                  label: '中音 ${link.config.eq.tone.midDb.toStringAsFixed(1)} dB',
                  divisions: 24,
                  onChanged: link.config.eq.enabled
                      ? (double value) => _update(
                          link.config.copyWith(
                            eq: link.config.eq.copyWith(
                              tone: link.config.eq.tone.copyWith(midDb: value),
                            ),
                          ),
                        )
                      : null,
                ),
                Slider(
                  value: link.config.eq.tone.highDb,
                  min: -12,
                  max: 12,
                  label: '高音 ${link.config.eq.tone.highDb.toStringAsFixed(1)} dB',
                  divisions: 24,
                  onChanged: link.config.eq.enabled
                      ? (double value) => _update(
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
            _Section(
              title: '动态',
              children: <Widget>[
                SwitchListTile(
                  title: const Text('压缩器'),
                  value: link.config.compressor.enabled,
                  onChanged: (bool value) => _update(
                    link.config.copyWith(
                      compressor: link.config.compressor.copyWith(enabled: value),
                    ),
                  ),
                ),
                Slider(
                  value: link.config.compressor.thresholdDb,
                  min: -60,
                  max: 0,
                  label: '阈值 ${link.config.compressor.thresholdDb.round()} dB',
                  divisions: 60,
                  onChanged: (double value) => _update(
                    link.config.copyWith(
                      compressor: link.config.compressor.copyWith(thresholdDb: value),
                    ),
                  ),
                ),
                SwitchListTile(
                  title: const Text('限制器'),
                  value: link.config.limiter.enabled,
                  onChanged: (bool value) => _update(
                    link.config.copyWith(
                      limiter: link.config.limiter.copyWith(enabled: value),
                    ),
                  ),
                ),
              ],
            ),
            _Section(
              title: 'FX',
              children: <Widget>[
                SwitchListTile(
                  title: const Text('启用空间与时间'),
                  value: link.config.fx.enabled,
                  onChanged: (bool value) => _update(
                    link.config.copyWith(
                      fx: link.config.fx.copyWith(enabled: value),
                    ),
                  ),
                ),
                Slider(
                  value: link.config.fx.width,
                  min: 0,
                  max: 3,
                  label: '宽度 ${link.config.fx.width.toStringAsFixed(1)}',
                  divisions: 30,
                  onChanged: link.config.fx.enabled
                      ? (double value) => _update(
                          link.config.copyWith(
                            fx: link.config.fx.copyWith(width: value),
                          ),
                        )
                      : null,
                ),
                SwitchListTile(
                  title: const Text('卷积脉冲响应'),
                  value: link.config.convolver.enabled,
                  onChanged: (bool value) => _update(
                    link.config.copyWith(
                      convolver: link.config.convolver.copyWith(enabled: value),
                    ),
                  ),
                ),
              ],
            ),
            _Section(
              title: '音量',
              children: <Widget>[
                Slider(
                  value: link.config.extendedVolume,
                  min: 1,
                  max: 2,
                  label: '扩展音量 x${link.config.extendedVolume.toStringAsFixed(2)}',
                  divisions: 20,
                  onChanged: (double value) => _update(
                    link.config.copyWith(extendedVolume: value),
                  ),
                ),
                SwitchListTile(
                  title: const Text('防止削波'),
                  value: link.config.antlClip,
                  onChanged: (bool value) => _update(
                    link.config.copyWith(antlClip: value),
                  ),
                ),
                Slider(
                  value: link.config.fade.durationMs.toDouble(),
                  min: 0,
                  max: 1000,
                  label: '人工暂停淡入淡出 ${link.config.fade.durationMs} ms',
                  divisions: 20,
                  onChanged: (double value) => _update(
                    link.config.copyWith(
                      fade: link.config.fade.copyWith(durationMs: value.round()),
                    ),
                  ),
                ),
              ],
            ),
            _Section(
              title: 'USB 音频 UAC2',
              children: <Widget>[
                ListTile(
                  title: const Text('设备、格式与高级选项'),
                  trailing: const Icon(Icons.chevron_right),
                  onTap: () => Navigator.of(context).push(
                    MaterialPageRoute<void>(
                      builder: (_) => LiteUac2Page(link: link),
                    ),
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }

  void _update(LiteAudioConfig? value) {
    if (value != null) {
      link.update(value);
    }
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
            child: Text(
              title,
              style: Theme.of(context).textTheme.titleMedium,
            ),
          ),
          ...children,
        ],
      ),
    );
  }
}
