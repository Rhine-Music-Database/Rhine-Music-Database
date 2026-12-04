import 'dart:async';

import 'package:flutter/material.dart';

import '../../app/lite_theme.dart';
import '../../widgets/lite_controls.dart';
import '../../widgets/lite_frosted.dart';
import '../lite_audio_link.dart';
import '../lite_audio_models.dart';
import '../widgets/lite_audio_controls.dart';

class LiteUac2Page extends StatefulWidget {
  const LiteUac2Page({super.key, required this.link});

  final LiteAudioLink link;

  @override
  State<LiteUac2Page> createState() => _LiteUac2PageState();
}

class _LiteUac2PageState extends State<LiteUac2Page> {
  int _section = 0;
  bool _refreshing = false;

  static const List<LiteTabItem> _tabs = <LiteTabItem>[
    LiteTabItem('设备', 0),
    LiteTabItem('格式', 1),
    LiteTabItem('实验', 2),
    LiteTabItem('高级', 3),
  ];

  @override
  void initState() {
    super.initState();
    unawaited(_refresh());
  }

  Future<void> _refresh() async {
    if (_refreshing) return;
    setState(() => _refreshing = true);
    await widget.link.refreshUac2();
    if (mounted) setState(() => _refreshing = false);
  }

  Future<void> _route(LiteUac2Device device) async {
    await widget.link.routeUac2(device.id);
    if (!mounted) return;
    final String message = widget.link.uac2Status.error.isNotEmpty
        ? widget.link.uac2Status.error
        : widget.link.uac2Status.active
        ? '已切换到 ${device.productName.isEmpty ? device.name : device.productName}'
        : 'USB 路由未生效';
    ScaffoldMessenger.of(context)
        .showSnackBar(SnackBar(content: Text(message)));
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Scaffold(
      backgroundColor: palette.paper,
      body: SafeArea(
        child: ListenableBuilder(
          listenable: widget.link,
          builder: (BuildContext context, Widget? child) {
            final LiteUac2Settings settings = widget.link.config.uac2;
            return ListView(
              key: const PageStorageKey<String>('lite-uac2'),
              physics: const AlwaysScrollableScrollPhysics(
                parent: LiteScrollPhysics(),
              ),
              padding: const EdgeInsets.only(bottom: liteDetailBottomInset),
              children: <Widget>[
                LitePageHeading(
                  title: 'USB 音频',
                  index: 'US',
                  caption: 'UAC2 / DEVICE CONTROL',
                  trailing: LiteTerminalButton(
                    key: const ValueKey<String>('lite-uac2-refresh'),
                    label: _refreshing ? '扫描中' : '刷新',
                    icon: LiteGlyph.swap,
                    onPressed: _refreshing ? null : () => unawaited(_refresh()),
                  ),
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
                const SizedBox(height: 10),
                LiteAudioGuide(
                  title: '系统首选路由与比特完美必须分开看',
                  body:
                      '这里通过 Android 公共 API 枚举 USB 输出并尝试首选路由；'
                      '设备信息、支持的 PCM 格式和权限来自系统。真正的独占、原生 DSD 与直通需要原生 USB 音频后端，'
                      '未注册时会明确显示“直通未注册”。',
                  status: widget.link.uac2Status.stateLabel,
                  accent: widget.link.uac2Status.active,
                ),
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 4, 20, 12),
                  child: LiteSegmentedTabs(
                    items: _tabs,
                    selected: _section,
                    onSelected: (Object value) {
                      setState(() => _section = value as int);
                    },
                  ),
                ),
                AnimatedSwitcher(
                  duration: const Duration(milliseconds: 180),
                  child: KeyedSubtree(
                    key: ValueKey<int>(_section),
                    child: switch (_section) {
                      1 => _FormatTab(link: widget.link, settings: settings),
                      2 => _ExperimentalTab(
                        link: widget.link,
                        settings: settings,
                      ),
                      3 => _AdvancedTab(link: widget.link, settings: settings),
                      _ => _DevicesTab(
                        link: widget.link,
                        refreshing: _refreshing,
                        onRefresh: _refresh,
                        onRoute: _route,
                      ),
                    },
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

class _DevicesTab extends StatelessWidget {
  const _DevicesTab({
    required this.link,
    required this.refreshing,
    required this.onRefresh,
    required this.onRoute,
  });

  final LiteAudioLink link;
  final bool refreshing;
  final Future<void> Function() onRefresh;
  final Future<void> Function(LiteUac2Device device) onRoute;

  @override
  Widget build(BuildContext context) {
    final LiteUac2Status status = link.uac2Status;
    final List<LiteUac2Device> devices = link.uac2Devices;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        const LiteAudioSectionHeading(
          index: 'DV',
          title: '设备信息',
          caption: 'DEVICE',
        ),
        LiteAudioStatusLine(
          text:
              '${status.stateLabel} · ${status.routeLabel.isEmpty ? '系统默认输出' : status.routeLabel}'
              '${status.error.isEmpty ? '' : ' · ${status.error}'}',
          warning: status.error.isNotEmpty,
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            accent: status.active,
            child: devices.isEmpty
                ? Column(
                    crossAxisAlignment: CrossAxisAlignment.stretch,
                    children: <Widget>[
                      Text(
                        '未检测到 USB 音频输出',
                        style: TextStyle(
                          color: LitePalette.of(context).ink,
                          fontSize: 14,
                          fontWeight: FontWeight.w600,
                        ),
                      ),
                      const SizedBox(height: 7),
                      Text(
                        '连接 UAC2 DAC 或 USB 耳机后点“刷新”。没有设备时系统不会提供采样率、位深和声道能力，'
                        '因此这里不会显示伪造的格式。',
                        style: TextStyle(
                          color: LitePalette.of(context).muted,
                          fontSize: 10,
                          height: 1.5,
                        ),
                      ),
                      const SizedBox(height: 12),
                      Align(
                        alignment: Alignment.centerLeft,
                        child: LiteTerminalButton(
                          label: refreshing ? '扫描中' : '重新扫描',
                          icon: LiteGlyph.swap,
                          onPressed: refreshing
                              ? null
                              : () => unawaited(onRefresh()),
                        ),
                      ),
                    ],
                  )
                : Column(
                    crossAxisAlignment: CrossAxisAlignment.stretch,
                    children: <Widget>[
                      for (int index = 0; index < devices.length; index++)
                        _DeviceRow(
                          key: ValueKey<String>(
                            'lite-uac2-${devices[index].id}',
                          ),
                          device: devices[index],
                          active:
                              status.active &&
                              status.deviceId == devices[index].id,
                          onTap: () => unawaited(onRoute(devices[index])),
                          last: index == devices.length - 1,
                        ),
                    ],
                  ),
          ),
        ),
        if (status.warning.isNotEmpty || status.compatibilityNotice.isNotEmpty)
          const LiteAudioSectionHeading(
            index: 'NT',
            title: '兼容性说明',
            caption: 'NOTICE',
          ),
        if (status.warning.isNotEmpty)
          LiteAudioStatusLine(text: status.warning, warning: true),
        if (status.compatibilityNotice.isNotEmpty)
          LiteAudioStatusLine(text: status.compatibilityNotice),
        const LiteAudioSectionHeading(
          index: 'ST',
          title: '当前状态',
          caption: 'ROUTE / VOLUME / FORMAT',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                _InfoRow(label: '连接状态', value: status.stateLabel),
                _InfoRow(
                  label: '路由',
                  value: status.routeLabel.isEmpty ? '系统默认' : status.routeLabel,
                ),
                _InfoRow(
                  label: '系统直通',
                  value: status.directUsbRegistered ? '已注册' : '未注册',
                ),
                _InfoRow(
                  label: 'USB 接口独占',
                  value: status.usbInterfaceClaimed ? '已申请' : '无',
                ),
                _InfoRow(
                  label: '音量权威',
                  value: switch (status.volumeMode) {
                    LiteUac2VolumeMode.system => '系统媒体音量',
                    LiteUac2VolumeMode.hardware => 'DAC 硬件音量',
                    LiteUac2VolumeMode.software => '应用软件音量',
                    LiteUac2VolumeMode.unavailable => '不可用',
                  },
                ),
                _InfoRow(
                  label: '当前格式',
                  value: status.currentFormat?.label ?? '未协商',
                  last: true,
                ),
              ],
            ),
          ),
        ),
        if (status.active)
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
            child: Align(
              alignment: Alignment.centerLeft,
              child: LiteTerminalButton(
                label: '清除 USB 路由',
                onPressed: () => unawaited(link.routeUac2('')),
              ),
            ),
          ),
      ],
    );
  }
}

class _DeviceRow extends StatelessWidget {
  const _DeviceRow({
    required this.device,
    required this.active,
    required this.onTap,
    required this.last,
    super.key,
  });

  final LiteUac2Device device;
  final bool active;
  final VoidCallback onTap;
  final bool last;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final String name = device.productName.isEmpty
        ? device.name
        : device.productName;
    final String vendorId = device.vendorId.toRadixString(16).padLeft(4, '0');
    final String productId = device.productId.toRadixString(16).padLeft(4, '0');
    final int maxRate = device.sampleRates.isEmpty
        ? 0
        : device.sampleRates.reduce((int a, int b) => a > b ? a : b);
    return InkWell(
      onTap: onTap,
      child: Container(
        padding: const EdgeInsets.symmetric(vertical: 13),
        decoration: BoxDecoration(
          border: Border(
            bottom: last
                ? BorderSide.none
                : BorderSide(color: palette.line, width: .7),
          ),
        ),
        child: Row(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            Container(
              width: 42,
              height: 42,
              alignment: Alignment.center,
              color: active ? LitePalette.amber : palette.paper,
              child: Text(
                'USB',
                style: TextStyle(
                  color: active ? palette.paper : palette.ink,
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
                  Text(
                    name.isEmpty ? device.deviceType : name,
                    style: TextStyle(
                      color: palette.ink,
                      fontSize: 13,
                      fontWeight: FontWeight.w600,
                    ),
                  ),
                  const SizedBox(height: 4),
                  Text(
                    '${device.manufacturer.isEmpty ? '未知厂商' : device.manufacturer} · '
                    'VID 0x$vendorId · PID 0x$productId'
                    '${device.serial.isEmpty ? '' : ' · S/N ${device.serial}'}',
                    style: TextStyle(
                      color: palette.muted,
                      fontSize: 9,
                      height: 1.45,
                    ),
                  ),
                  const SizedBox(height: 5),
                  Text(
                    maxRate == 0
                        ? '系统未报告采样率'
                        : '最高 ${maxRate ~/ 1000} kHz · '
                              '${device.formats.length} 组可用格式 · '
                              '${device.channels} 声道',
                    style: TextStyle(color: palette.muted, fontSize: 9),
                  ),
                ],
              ),
            ),
            const SizedBox(width: 10),
            Column(
              crossAxisAlignment: CrossAxisAlignment.end,
              children: <Widget>[
                Text(
                  active ? '输出中' : '选择',
                  style: TextStyle(
                    color: active ? LitePalette.amber : palette.muted,
                    fontSize: 9,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 8),
                LiteIcon(
                  LiteGlyph.chevronRight,
                  color: palette.muted,
                  size: 14,
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }
}

class _FormatTab extends StatelessWidget {
  const _FormatTab({required this.link, required this.settings});

  final LiteAudioLink link;
  final LiteUac2Settings settings;

  Future<void> _editCustom(BuildContext context) async {
    final TextEditingController rate = TextEditingController(
      text: settings.customSampleRate.toString(),
    );
    final TextEditingController depth = TextEditingController(
      text: settings.customBitDepth.toString(),
    );
    final TextEditingController channels = TextEditingController(
      text: settings.customChannels.toString(),
    );
    bool dsd = settings.customIsDop || settings.customIsNativeDsd;
    bool native = settings.customIsNativeDsd;
    final bool? save = await showDialog<bool>(
      context: context,
      builder: (BuildContext dialogContext) => StatefulBuilder(
        builder: (BuildContext context, StateSetter setLocal) => AlertDialog(
          title: const Text('自定义音频格式'),
          content: SingleChildScrollView(
            child: Column(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                TextField(
                  controller: rate,
                  keyboardType: TextInputType.number,
                  decoration: const InputDecoration(
                    labelText: '采样率 Hz',
                    hintText: '44100 / 48000 / 96000 / 192000',
                  ),
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: depth,
                  keyboardType: TextInputType.number,
                  decoration: const InputDecoration(
                    labelText: '位深',
                    hintText: '16 / 24 / 32',
                  ),
                ),
                const SizedBox(height: 10),
                TextField(
                  controller: channels,
                  keyboardType: TextInputType.number,
                  decoration: const InputDecoration(
                    labelText: '声道数',
                    hintText: '1 / 2 / 4 / 6 / 8',
                  ),
                ),
                const SizedBox(height: 14),
                LiteAudioToggleRow(
                  title: 'DSD 格式',
                  subtitle: 'DSD / DOP',
                  value: dsd,
                  onChanged: (bool value) => setLocal(() {
                    dsd = value;
                    if (!value) native = false;
                  }),
                ),
                if (dsd)
                  LiteAudioToggleRow(
                    title: '原生 DSD',
                    subtitle: 'NATIVE DSD',
                    value: native,
                    onChanged: (bool value) => setLocal(() => native = value),
                  ),
              ],
            ),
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
      ),
    );
    if (save == true) {
      await link.updateUac2(
        settings.copyWith(
          formatPreference: LiteUac2FormatPreference.custom,
          customSampleRate: int.tryParse(rate.text),
          customBitDepth: int.tryParse(depth.text),
          customChannels: int.tryParse(channels.text),
          customIsDop: dsd && !native,
          customIsNativeDsd: dsd && native,
        ),
      );
    }
    rate.dispose();
    depth.dispose();
    channels.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final bool enabled = settings.audioFormatEnabled;
    final LiteUac2Device? active = link.uac2Devices
        .cast<LiteUac2Device?>()
        .firstWhere(
          (LiteUac2Device? device) => device?.id == link.uac2Status.deviceId,
          orElse: () => null,
        );
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '格式策略决定“请求什么”，设备能力决定“能提供什么”',
          body:
              'Android 公共播放路径会把请求交给系统混音器，系统可能重采样，也可能选择设备支持的格式。'
              '这里的自定义格式会持久化并发送给 Lite 后端；界面不会声称系统一定按该格式输出。',
          status: enabled ? '格式控制开启' : '格式控制关闭',
        ),
        const LiteAudioSectionHeading(
          index: 'AF',
          title: '音频格式',
          caption: 'FORMAT STRATEGY',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-format-enabled'),
                  title: '启用格式控制',
                  subtitle: 'AUDIO FORMAT',
                  description: '关闭后保留策略和自定义格式，但播放端不主动请求格式切换。',
                  value: enabled,
                  onChanged: (bool value) => unawaited(
                    link.updateUac2(
                      settings.copyWith(audioFormatEnabled: value),
                    ),
                  ),
                ),
                for (final (
                      LiteUac2FormatPreference preference,
                      String title,
                      String description,
                    )
                    in const <(LiteUac2FormatPreference, String, String)>[
                      (
                        LiteUac2FormatPreference.highestQuality,
                        '最高质量',
                        '优先请求音源或设备支持的最高 PCM 采样率与位深。',
                      ),
                      (
                        LiteUac2FormatPreference.compatibility,
                        '兼容模式',
                        '优先 44.1/48 kHz 与 16/24-bit，减少切换失败或重采样异常。',
                      ),
                      (
                        LiteUac2FormatPreference.custom,
                        '自定义',
                        '使用下方明确填写的采样率、位深、声道和 DSD 类型。',
                      ),
                    ])
                  _ChoiceRow<LiteUac2FormatPreference>(
                    title: title,
                    description: description,
                    selected: settings.formatPreference == preference,
                    enabled: enabled,
                    onTap: () => unawaited(
                      link.updateUac2(
                        settings.copyWith(formatPreference: preference),
                      ),
                    ),
                  ),
                _NavigationRow(
                  key: const ValueKey<String>('lite-uac2-custom-format'),
                  title: '当前自定义格式',
                  value: settings.customFormat.label,
                  enabled:
                      enabled &&
                      settings.formatPreference ==
                          LiteUac2FormatPreference.custom,
                  subtitle:
                      settings.formatPreference ==
                          LiteUac2FormatPreference.custom
                      ? (enabled ? '点击编辑' : '格式控制已关闭')
                      : '选择“自定义”策略后可编辑',
                  onTap: () => unawaited(_editCustom(context)),
                ),
              ],
            ),
          ),
        ),
        const LiteAudioSectionHeading(
          index: 'CP',
          title: '检测到的格式能力',
          caption: 'DEVICE CAPABILITIES',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: active == null || active.formats.isEmpty
                ? Text(
                    '没有已连接的 USB 设备，或系统未报告格式能力。',
                    style: TextStyle(
                      color: LitePalette.of(context).muted,
                      fontSize: 10,
                    ),
                  )
                : Column(
                    crossAxisAlignment: CrossAxisAlignment.stretch,
                    children: <Widget>[
                      for (
                        int index = 0;
                        index < active.formats.length;
                        index++
                      )
                        _InfoRow(
                          label: '格式 ${index + 1}',
                          value: active.formats[index].label,
                          last: index == active.formats.length - 1,
                        ),
                    ],
                  ),
          ),
        ),
        LiteAudioGuide(
          title: '比特完美开关为什么可能不可用',
          body:
              '系统 MediaPlayer 会经过 Android 混音器，无法保证逐位不变。只有检测到独占 USB 后端时，'
              'Bit-perfect 才能成为真正的直通策略；否则它会保留配置，但状态区会显示未注册。',
          status: settings.bitPerfect ? '策略已保存' : '未请求',
        ),
      ],
    );
  }
}

class _ExperimentalTab extends StatelessWidget {
  const _ExperimentalTab({required this.link, required this.settings});

  final LiteAudioLink link;
  final LiteUac2Settings settings;

  Future<void> _chooseDsd(
    BuildContext context,
    LiteDsdOutputMode current,
  ) async {
    final LiteDsdOutputMode? selected = await _pickOption<LiteDsdOutputMode>(
      context,
      title: 'DSD 输出模式',
      current: current,
      options: const <(LiteDsdOutputMode, String, String)>[
        (LiteDsdOutputMode.auto, '自动', '按设备能力和音源格式自动选择 PCM、DoP 或原生 DSD。'),
        (LiteDsdOutputMode.forcePcm, '强制 PCM', '把 DSD 转成 PCM，兼容性最高。'),
        (LiteDsdOutputMode.forceDop, '强制 DoP', '用 PCM 载体封装 DSD，要求设备支持 DoP。'),
        (
          LiteDsdOutputMode.native,
          '原生 DSD',
          '需要独占 USB 与设备原生 DSD 能力，当前系统后端不会声称可用。',
        ),
      ],
    );
    if (selected != null) {
      await link.updateUac2(settings.copyWith(dsdOutputMode: selected));
    }
  }

  @override
  Widget build(BuildContext context) {
    final bool master = settings.experimental;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '实验性功能先保存策略，再报告真实能力',
          body:
              '这些开关会影响可直通设备的格式协商。当前 Android 系统路由没有注册独占 USB 直通，'
              '因此开启不会让普通系统 MediaPlayer 变成比特完美；界面会在实际未生效时说明原因。',
          status: master ? '实验区已启用' : '实验区关闭',
          accent: master,
        ),
        const LiteAudioSectionHeading(
          index: 'EX',
          title: '实验性',
          caption: 'BIT-PERFECT / DSD',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            accent: master,
            child: Column(
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-experimental'),
                  title: '启用实验性功能',
                  subtitle: 'EXPERIMENTAL MASTER',
                  description: '总开关关闭时不主动请求高风险格式和直通策略。',
                  value: master,
                  onChanged: (bool value) => unawaited(
                    link.updateUac2(settings.copyWith(experimental: value)),
                  ),
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-bit-perfect'),
                  title: 'Bit-perfect 策略',
                  subtitle: 'EXCLUSIVE / PASSTHROUGH',
                  description: '只有原生直通后端注册后才可能逐位输出。',
                  value: settings.bitPerfect,
                  onChanged: master
                      ? (bool value) => unawaited(
                          link.updateUac2(settings.copyWith(bitPerfect: value)),
                        )
                      : (_) {},
                  enabled: master,
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-raw-stream'),
                  title: '原始流',
                  subtitle: 'RAW STREAM',
                  description: '请求绕过系统重采样；系统路由下可能只能保留策略。',
                  value: settings.rawStream,
                  onChanged: master
                      ? (bool value) => unawaited(
                          link.updateUac2(settings.copyWith(rawStream: value)),
                        )
                      : (_) {},
                  enabled: master,
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-dsd-hint'),
                  title: 'DSD 能力提示',
                  subtitle: 'DSD HINT',
                  description: '设备未暴露 DSD 描述符时仍允许尝试；失败必须回落到 PCM。',
                  value: settings.dsdHint,
                  onChanged: master
                      ? (bool value) => unawaited(
                          link.updateUac2(settings.copyWith(dsdHint: value)),
                        )
                      : (_) {},
                  enabled: master,
                ),
                _NavigationRow(
                  key: const ValueKey<String>('lite-uac2-dsd-mode'),
                  title: 'DSD 输出模式',
                  value: switch (settings.dsdOutputMode) {
                    LiteDsdOutputMode.auto => '自动',
                    LiteDsdOutputMode.forcePcm => '强制 PCM',
                    LiteDsdOutputMode.forceDop => '强制 DoP',
                    LiteDsdOutputMode.native => '原生 DSD',
                  },
                  enabled: master,
                  onTap: () =>
                      unawaited(_chooseDsd(context, settings.dsdOutputMode)),
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-432'),
                  title: '432 Hz 调音',
                  subtitle: 'REFERENCE PITCH',
                  description: '保存 432 Hz 参考请求；系统 MediaPlayer 不会自动重采样。',
                  value: settings.tuning432Hz,
                  onChanged: master
                      ? (bool value) => unawaited(
                          link.updateUac2(
                            settings.copyWith(tuning432Hz: value),
                          ),
                        )
                      : (_) {},
                  enabled: master,
                ),
              ],
            ),
          ),
        ),
        LiteAudioStatusLine(
          text:
              '直通注册：${link.uac2Status.directUsbRegistered ? '已注册' : '未注册'} · '
              '独占接口：${link.uac2Status.usbInterfaceClaimed ? '已申请' : '无'} · '
              '当前策略：${settings.bitPerfect ? '请求 Bit-perfect' : '普通系统输出'}',
          warning: settings.bitPerfect && !link.uac2Status.directUsbRegistered,
        ),
      ],
    );
  }
}

class _AdvancedTab extends StatelessWidget {
  const _AdvancedTab({required this.link, required this.settings});

  final LiteAudioLink link;
  final LiteUac2Settings settings;

  Future<void> _choose<T>(
    BuildContext context, {
    required String title,
    required T current,
    required List<(T, String, String)> options,
    required LiteUac2Settings Function(T value) apply,
  }) async {
    final T? selected = await _pickOption<T>(
      context,
      title: title,
      current: current,
      options: options,
    );
    if (selected != null) await link.updateUac2(apply(selected));
  }

  @override
  Widget build(BuildContext context) {
    final bool deep = settings.developerDiagnostics || settings.experimental;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LiteAudioGuide(
          title: '高级选项影响路由稳定性、恢复和诊断',
          body:
              '自动恢复和退出释放用于避免无声或 USB 句柄泄漏；缓冲参数会在支持原生后端的设备上生效。'
              'DSD 字节顺序、线序和子槽仅供开发者与明确启用实验区的用户调整。',
          status: settings.developerDiagnostics ? '诊断开启' : '标准模式',
        ),
        const LiteAudioSectionHeading(
          index: 'AD',
          title: '高级',
          caption: 'RECOVERY / BUFFER / DIAGNOSTICS',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-auto-engage'),
                  title: '自动启用 USB DAC',
                  subtitle: 'AUTO ENGAGE',
                  description: '检测到 USB DAC 时允许自动切换首选路由。',
                  value: settings.autoEngageUsbDac,
                  onChanged: (bool value) => unawaited(
                    link.updateUac2(settings.copyWith(autoEngageUsbDac: value)),
                  ),
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-auto-reconnect'),
                  title: '自动恢复',
                  subtitle: 'AUTO RECONNECT',
                  description: '设备短暂断开后尝试恢复原路由与会话。',
                  value: settings.autoReconnect,
                  onChanged: (bool value) => unawaited(
                    link.updateUac2(settings.copyWith(autoReconnect: value)),
                  ),
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-stop-on-quit'),
                  title: '退出时停止 USB',
                  subtitle: 'STOP ON QUIT',
                  description: '宿主销毁时释放 USB 路由并停止媒体输出。',
                  value: settings.killUsbOnQuit,
                  onChanged: (bool value) => unawaited(
                    link.updateUac2(settings.copyWith(killUsbOnQuit: value)),
                  ),
                ),
                LiteAudioToggleRow(
                  key: const ValueKey<String>('lite-uac2-developer'),
                  title: '开发者诊断',
                  subtitle: 'DEVELOPER MODE',
                  description: '显示原生路由、格式协商与失败原因。',
                  value: settings.developerDiagnostics,
                  onChanged: (bool value) => unawaited(
                    link.updateUac2(
                      settings.copyWith(developerDiagnostics: value),
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
        const LiteAudioSectionHeading(
          index: 'BF',
          title: '缓冲与时序',
          caption: 'BUFFER / TIMEOUT',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-uac2-buffer-size'),
                  title: '缓冲帧数',
                  description: '小缓冲降低延迟，大缓冲提高抗欠载能力。',
                  valueLabel: '${settings.bufferSize} 帧',
                  value: settings.bufferSize.toDouble(),
                  min: 64,
                  max: 16384,
                  divisions: 255,
                  onChanged: (double value) => unawaited(
                    link.updateUac2(
                      settings.copyWith(bufferSize: value.round()),
                    ),
                  ),
                  onChangeEnd: (_) => unawaited(link.flush()),
                ),
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-uac2-buffer-count'),
                  title: '缓冲队列',
                  description: '更多缓冲提高稳定性，也会增加端到端延迟。',
                  valueLabel: '${settings.bufferCount} 组',
                  value: settings.bufferCount.toDouble(),
                  min: 2,
                  max: 16,
                  divisions: 14,
                  onChanged: (double value) => unawaited(
                    link.updateUac2(
                      settings.copyWith(bufferCount: value.round()),
                    ),
                  ),
                  onChangeEnd: (_) => unawaited(link.flush()),
                ),
                LiteAudioSliderRow(
                  key: const ValueKey<String>('lite-uac2-timeout'),
                  title: '连接超时',
                  description: '超过该时间未完成格式协商就回落到默认输出。',
                  valueLabel:
                      '${(settings.timeoutMs / 1000).toStringAsFixed(1)} s',
                  value: settings.timeoutMs / 1000,
                  min: .5,
                  max: 30,
                  divisions: 59,
                  onChanged: (double value) => unawaited(
                    link.updateUac2(
                      settings.copyWith(timeoutMs: (value * 1000).round()),
                    ),
                  ),
                  onChangeEnd: (_) => unawaited(link.flush()),
                ),
              ],
            ),
          ),
        ),
        LiteAudioSectionHeading(
          index: 'DS',
          title: 'DSD 线序与子槽',
          caption: 'NATIVE DSD ONLY',
        ),
        if (!deep)
          const LiteAudioStatusLine(text: 'DSD 字节顺序、线序、分组和子槽只在开启实验区或开发者诊断后显示。')
        else
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 20),
            child: LiteSurfaceCard(
              child: Column(
                children: <Widget>[
                  _NavigationRow(
                    title: '字节顺序',
                    value: switch (settings.dsdByteOrder) {
                      LiteDsdByteOrder.auto => '自动',
                      LiteDsdByteOrder.littleEndian => '小端',
                      LiteDsdByteOrder.bigEndian => '大端',
                    },
                    enabled: deep,
                    onTap: () => unawaited(
                      _choose<LiteDsdByteOrder>(
                        context,
                        title: 'DSD 字节顺序',
                        current: settings.dsdByteOrder,
                        options: const <(LiteDsdByteOrder, String, String)>[
                          (LiteDsdByteOrder.auto, '自动', '按设备 quirk 表选择。'),
                          (
                            LiteDsdByteOrder.littleEndian,
                            '小端',
                            'LSB-first 线序。',
                          ),
                          (LiteDsdByteOrder.bigEndian, '大端', 'MSB-first 线序。'),
                        ],
                        apply: (value) =>
                            settings.copyWith(dsdByteOrder: value),
                      ),
                    ),
                  ),
                  _NavigationRow(
                    title: 'USB 线序变体',
                    value: switch (settings.dsdWireVariant) {
                      LiteDsdWireVariant.auto => '自动',
                      LiteDsdWireVariant.beMsb => 'BE MSB',
                      LiteDsdWireVariant.leMsb => 'LE MSB',
                      LiteDsdWireVariant.beLsb => 'BE LSB',
                      LiteDsdWireVariant.leLsb => 'LE LSB',
                    },
                    enabled: deep,
                    onTap: () => unawaited(
                      _choose<LiteDsdWireVariant>(
                        context,
                        title: 'USB 线序变体',
                        current: settings.dsdWireVariant,
                        options: const <(LiteDsdWireVariant, String, String)>[
                          (LiteDsdWireVariant.auto, '自动', '读取 quirk 表。'),
                          (LiteDsdWireVariant.beMsb, 'BE MSB', '大端、MSB 排列。'),
                          (LiteDsdWireVariant.leMsb, 'LE MSB', '小端、MSB 排列。'),
                          (LiteDsdWireVariant.beLsb, 'BE LSB', '大端、LSB 排列。'),
                          (LiteDsdWireVariant.leLsb, 'LE LSB', '小端、LSB 排列。'),
                        ],
                        apply: (value) =>
                            settings.copyWith(dsdWireVariant: value),
                      ),
                    ),
                  ),
                  _NavigationRow(
                    title: '字节分组',
                    value: switch (settings.dsdWireGrouping) {
                      LiteDsdWireGrouping.auto => '自动',
                      LiteDsdWireGrouping.u32 => 'U32',
                      LiteDsdWireGrouping.u16 => 'U16',
                      LiteDsdWireGrouping.u8 => 'U8',
                    },
                    enabled: deep,
                    onTap: () => unawaited(
                      _choose<LiteDsdWireGrouping>(
                        context,
                        title: 'DSD 字节分组',
                        current: settings.dsdWireGrouping,
                        options: const <(LiteDsdWireGrouping, String, String)>[
                          (LiteDsdWireGrouping.auto, '自动', '按设备描述符与 quirk 选择。'),
                          (LiteDsdWireGrouping.u32, 'U32', '32 位子槽。'),
                          (LiteDsdWireGrouping.u16, 'U16', '16 位子槽。'),
                          (LiteDsdWireGrouping.u8, 'U8', '8 位子槽。'),
                        ],
                        apply: (value) =>
                            settings.copyWith(dsdWireGrouping: value),
                      ),
                    ),
                  ),
                  _NavigationRow(
                    title: '子槽覆盖',
                    value: settings.dsdSubslotOverride == 0
                        ? '自动'
                        : settings.dsdSubslotOverride.toString(),
                    enabled: deep,
                    onTap: () => unawaited(
                      _choose<int>(
                        context,
                        title: '原生 DSD 子槽',
                        current: settings.dsdSubslotOverride,
                        options: const <(int, String, String)>[
                          (0, '自动', '不强制覆盖。'),
                          (1, 'U8', '1 字节子槽。'),
                          (2, 'U16', '2 字节子槽。'),
                          (4, 'U32', '4 字节子槽。'),
                        ],
                        apply: (value) =>
                            settings.copyWith(dsdSubslotOverride: value),
                      ),
                    ),
                  ),
                  LiteAudioToggleRow(
                    title: '播放时切换 DSD',
                    subtitle: 'AUTO SWITCH DSD',
                    description: '同类音量调整时允许临时切换 PCM 以免静音。',
                    value: settings.autoSwitchDsdForVolume,
                    enabled: deep,
                    onChanged: (bool value) => unawaited(
                      link.updateUac2(
                        settings.copyWith(autoSwitchDsdForVolume: value),
                      ),
                    ),
                  ),
                ],
              ),
            ),
          ),
        LiteAudioSectionHeading(
          index: 'DG',
          title: '诊断',
          caption: 'DIAGNOSTICS',
        ),
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            child: Column(
              children: <Widget>[
                _InfoRow(
                  label: '原生直通',
                  value: link.uac2Status.directUsbRegistered ? '已注册' : '未注册',
                ),
                _InfoRow(
                  label: '首选 USB 路由',
                  value: link.uac2Status.active ? '已生效' : '未生效',
                ),
                _InfoRow(
                  label: '当前引擎',
                  value: switch (link.config.engine) {
                    LiteAudioEngine.androidManaged => '系统托管',
                    LiteAudioEngine.lowLatency => '低延迟',
                    LiteAudioEngine.usbDac => 'USB DAC 优先',
                  },
                ),
                _InfoRow(
                  label: '格式协商',
                  value: link.uac2Status.currentFormat?.label ?? '未协商',
                  last: true,
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

class _ChoiceRow<T> extends StatelessWidget {
  const _ChoiceRow({
    required this.title,
    required this.description,
    required this.selected,
    required this.enabled,
    required this.onTap,
  });

  final String title;
  final String description;
  final bool selected;
  final bool enabled;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return InkWell(
      onTap: enabled ? onTap : null,
      child: Container(
        padding: const EdgeInsets.symmetric(vertical: 11),
        decoration: BoxDecoration(
          border: Border(bottom: BorderSide(color: palette.line, width: .7)),
        ),
        child: Row(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            Container(
              width: 20,
              height: 20,
              alignment: Alignment.center,
              decoration: BoxDecoration(
                border: Border.all(color: palette.line, width: .8),
                color: selected ? LitePalette.amber : palette.paper,
              ),
              child: selected
                  ? Text(
                      '✓',
                      style: TextStyle(
                        color: palette.paper,
                        fontSize: 11,
                        fontWeight: FontWeight.w700,
                      ),
                    )
                  : null,
            ),
            const SizedBox(width: 10),
            Expanded(
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Text(
                    title,
                    style: TextStyle(
                      color: enabled ? palette.ink : palette.muted,
                      fontSize: 12,
                      fontWeight: FontWeight.w600,
                    ),
                  ),
                  const SizedBox(height: 3),
                  Text(
                    description,
                    style: TextStyle(
                      color: palette.muted,
                      fontSize: 9,
                      height: 1.4,
                    ),
                  ),
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _NavigationRow extends StatelessWidget {
  const _NavigationRow({
    required this.title,
    required this.value,
    required this.enabled,
    required this.onTap,
    this.subtitle,
    super.key,
  });

  final String title;
  final String value;
  final bool enabled;
  final VoidCallback onTap;
  final String? subtitle;

  @override
  Widget build(BuildContext context) => LiteSettingRow(
    title: title,
    subtitle: subtitle ?? (enabled ? '点击选择' : '需开启实验性或开发者诊断'),
    value: value,
    onTap: enabled ? onTap : null,
  );
}

class _InfoRow extends StatelessWidget {
  const _InfoRow({required this.label, required this.value, this.last = false});

  final String label;
  final String value;
  final bool last;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Container(
      padding: const EdgeInsets.symmetric(vertical: 9),
      decoration: BoxDecoration(
        border: Border(
          bottom: last
              ? BorderSide.none
              : BorderSide(color: palette.line, width: .7),
        ),
      ),
      child: Row(
        children: <Widget>[
          Expanded(
            child: Text(
              label,
              style: TextStyle(color: palette.ink, fontSize: 11),
            ),
          ),
          const SizedBox(width: 12),
          Flexible(
            flex: 2,
            child: Text(
              value,
              textAlign: TextAlign.right,
              style: TextStyle(color: palette.muted, fontSize: 9),
            ),
          ),
        ],
      ),
    );
  }
}

Future<T?> _pickOption<T>(
  BuildContext context, {
  required String title,
  required T current,
  required List<(T, String, String)> options,
}) async {
  return showDialog<T>(
    context: context,
    builder: (BuildContext dialogContext) => AlertDialog(
      title: Text(title),
      content: SingleChildScrollView(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: <Widget>[
            for (final (T value, String label, String description) in options)
              _ChoiceRow<T>(
                title: label,
                description: description,
                selected: value == current,
                enabled: true,
                onTap: () => Navigator.of(dialogContext).pop(value),
              ),
          ],
        ),
      ),
      actions: <Widget>[
        TextButton(
          onPressed: () => Navigator.of(dialogContext).pop(),
          child: const Text('取消'),
        ),
      ],
    ),
  );
}
