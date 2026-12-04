import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/data/settings/basic_settings_port.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_dsp.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_link.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_ports.dart';
import 'package:rhine_music_database/lite/audio/pages/lite_audio_settings_page.dart';
import 'package:rhine_music_database/lite/audio/pages/lite_uac2_page.dart';
import 'package:rhine_music_database/lite/audio/widgets/lite_audio_controls.dart';

class _Audio implements BasicAudioPort, BasicAudioVolumePort {
  BasicAudioState _state = const BasicAudioState(playing: true);

  @override
  BasicAudioState get state => _state;

  @override
  void addListener(void Function(BasicAudioState) listener) {}

  @override
  void removeListener(void Function(BasicAudioState) listener) {}

  @override
  Future<void> prepare(String url, {required int generation}) async {}

  @override
  Future<void> play({required int generation}) async {
    _state = const BasicAudioState(playing: true);
  }

  @override
  Future<void> pause({required int generation}) async {
    _state = const BasicAudioState();
  }

  @override
  Future<void> seekTo(double positionMs, {required int generation}) async {}

  @override
  Future<void> stop() async {}

  @override
  Future<void> dispose() async {}

  @override
  Future<void> setVolume(double fraction) async {}
}

class _Dsp implements LiteAudioPort {
  LiteAudioEngine configured = LiteAudioEngine.androidManaged;
  int applyCount = 0;

  @override
  Future<LiteEngineStatus> configureEngine(
    LiteAudioEngine engine, {
    String? deviceId,
  }) async {
    configured = engine;
    return LiteEngineStatus(
      engine: engine,
      active: true,
      deviceId: deviceId ?? '',
      sessionId: 1,
      lowLatency: engine == LiteAudioEngine.lowLatency,
    );
  }

  @override
  Future<int?> audioSessionId() async => 1;

  @override
  Future<LiteDspStatus> apply(LiteAudioPayload payload) async {
    applyCount++;
    return const LiteDspStatus(
      sessionId: 1,
      applied: <String>['图形均衡器'],
      skipped: <String>['卷积脉冲响应需要原生 DSP'],
    );
  }

  @override
  Future<void> release() async {}
}

class _Uac2 implements LiteUac2Port {
  List<LiteUac2Device> availableDevices = const <LiteUac2Device>[];
  LiteUac2Settings? settings;

  @override
  Future<List<LiteUac2Device>> devices() async => availableDevices;

  @override
  Future<bool> requestPermission(String deviceId) async => true;

  @override
  Future<LiteUac2Status> route(
    String deviceId,
    LiteUac2Settings settings,
  ) async {
    this.settings = settings;
    return LiteUac2Status(
      deviceId: deviceId,
      connected: true,
      active: true,
      state: LiteUac2State.streaming,
      routeLabel: '系统首选 USB 路由',
      volumeMode: LiteUac2VolumeMode.system,
      externalRoute: true,
    );
  }

  @override
  Future<LiteUac2Status> clearRoute() async => LiteUac2Status.disconnected;

  @override
  Future<void> updateSettings(LiteUac2Settings settings) async {
    this.settings = settings;
  }
}

LiteAudioLink _link({_Dsp? dsp, _Uac2? uac2}) {
  return LiteAudioLink(
    audio: _Audio(),
    storage: MemoryBasicSettingsPort(),
    dsp: dsp ?? _Dsp(),
    uac2: uac2 ?? _Uac2(),
  );
}

Future<void> _tapTab(WidgetTester tester, String label) async {
  await tester.tap(find.text(label).first);
  await tester.pumpAndSettle();
}

Future<void> _scrollTo(WidgetTester tester, Finder finder) async {
  await tester.scrollUntilVisible(
    finder,
    360,
    scrollable: find.byType(Scrollable).first,
  );
  await tester.pumpAndSettle();
}

void main() {
  testWidgets('audio page defaults to engine tab and keeps UAC2 entry', (
    WidgetTester tester,
  ) async {
    final LiteAudioLink link = _link();
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(
      MaterialApp(home: LiteAudioSettingsPage(link: link)),
    );
    await tester.pumpAndSettle();
    expect(find.text('高级音频'), findsOneWidget);
    expect(find.text('只作用于行动模式'), findsOneWidget);
    expect(find.text('系统托管'), findsOneWidget);
    expect(find.text('低延迟'), findsOneWidget);
    expect(find.text('USB DAC 优先'), findsOneWidget);
    expect(find.text('点击选择'), findsNothing);
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-uac2-entry')),
    );
    expect(
      find.byKey(const ValueKey<String>('lite-uac2-entry')),
      findsOneWidget,
    );
  });

  testWidgets('EQ tab exposes graph, presets, preamp, tone and 10 bands', (
    WidgetTester tester,
  ) async {
    final LiteAudioLink link = _link();
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(
      MaterialApp(home: LiteAudioSettingsPage(link: link)),
    );
    await tester.pumpAndSettle();
    await _tapTab(tester, 'EQ');
    expect(find.text('前置放大负责余量，图示均衡器负责频响'), findsOneWidget);
    expect(find.text('启用均衡器'), findsOneWidget);
    expect(find.text('低音增强'), findsOneWidget);
    expect(find.byType(LiteAudioEqGraph), findsOneWidget);
    await tester.tap(find.text('低音增强'));
    await tester.pump(const Duration(milliseconds: 100));
    expect(link.config.eq.enabled, isTrue);
    expect(link.config.graphicEq.first, 6);
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-tone-low')),
    );
    expect(find.byKey(const ValueKey<String>('lite-tone-mid')), findsOneWidget);
    expect(
      find.byKey(const ValueKey<String>('lite-tone-high')),
      findsOneWidget,
    );
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-graphic-eq-9')),
    );
    expect(
      find.byKey(const ValueKey<String>('lite-graphic-eq-0')),
      findsOneWidget,
    );
    expect(
      find.byKey(const ValueKey<String>('lite-graphic-eq-9')),
      findsOneWidget,
    );
  });

  testWidgets('dynamics exposes all compressor and limiter parameters', (
    WidgetTester tester,
  ) async {
    final LiteAudioLink link = _link();
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(
      MaterialApp(home: LiteAudioSettingsPage(link: link)),
    );
    await tester.pumpAndSettle();
    await _tapTab(tester, '动态');
    expect(find.text('先压缩动态，再用限制器守最后一道峰值'), findsOneWidget);
    expect(find.text('启用压缩器'), findsOneWidget);
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-compressor-makeup')),
    );
    expect(find.text('补偿增益'), findsOneWidget);
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-limiter-release')),
    );
    expect(find.text('阈值'), findsOneWidget);
    expect(find.text('输入增益'), findsOneWidget);
    expect(find.text('输出上限'), findsOneWidget);
    expect(find.text('释放时间'), findsWidgets);
  });

  testWidgets('FX tab exposes all nine parameters and convolver interface', (
    WidgetTester tester,
  ) async {
    final LiteAudioLink link = _link();
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(
      MaterialApp(home: LiteAudioSettingsPage(link: link)),
    );
    await tester.pumpAndSettle();
    await _tapTab(tester, 'FX');
    expect(find.text('空间与时间分成系统效果和预留 DSP'), findsOneWidget);
    for (final String title in <String>[
      '左右平衡',
      '节拍倍率',
      '高频阻尼',
      '滤波频率',
      '延迟',
      '空间大小',
      '湿声混合',
      '反馈',
      '立体声宽度',
    ]) {
      await _scrollTo(tester, find.text(title));
      expect(find.text(title), findsOneWidget);
    }
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-convolver-mix')),
    );
    expect(find.text('卷积脉冲响应'), findsOneWidget);
    expect(
      find.byKey(const ValueKey<String>('lite-convolver-path')),
      findsOneWidget,
    );
  });

  testWidgets('volume tab explains gain, anti-clipping and manual fade', (
    WidgetTester tester,
  ) async {
    final LiteAudioLink link = _link();
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(
      MaterialApp(home: LiteAudioSettingsPage(link: link)),
    );
    await tester.pumpAndSettle();
    await _tapTab(tester, '音量');
    expect(find.text('扩展音量是增益，不是系统音量'), findsOneWidget);
    expect(find.text('扩展音量'), findsOneWidget);
    expect(find.text('防止削波'), findsOneWidget);
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-fade-duration')),
    );
    expect(find.text('手动暂停淡入淡出'), findsOneWidget);
    expect(find.textContaining('切歌、首次起播'), findsOneWidget);
  });

  testWidgets('UAC2 page covers device format experimental and advanced tabs', (
    WidgetTester tester,
  ) async {
    final LiteAudioLink link = _link();
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(MaterialApp(home: LiteUac2Page(link: link)));
    await tester.pumpAndSettle();
    expect(find.text('系统首选路由与比特完美必须分开看'), findsOneWidget);
    expect(find.text('设备信息'), findsOneWidget);
    expect(find.text('未检测到 USB 音频输出'), findsOneWidget);

    await _tapTab(tester, '格式');
    expect(find.text('音频格式'), findsOneWidget);
    expect(find.text('启用格式控制'), findsOneWidget);
    expect(find.text('最高质量'), findsOneWidget);
    expect(find.text('兼容模式'), findsOneWidget);
    expect(find.text('自定义'), findsOneWidget);
    expect(find.text('选择“自定义”策略后可编辑'), findsOneWidget);

    await _tapTab(tester, '实验');
    expect(find.text('实验性'), findsOneWidget);
    expect(find.text('Bit-perfect 策略'), findsOneWidget);
    expect(find.text('DSD 输出模式'), findsOneWidget);
    expect(find.text('432 Hz 调音'), findsOneWidget);
    final LiteAudioToggleRow bitPerfect = tester.widget<LiteAudioToggleRow>(
      find.byKey(const ValueKey<String>('lite-uac2-bit-perfect')),
    );
    expect(bitPerfect.enabled, isFalse);

    await _tapTab(tester, '高级');
    expect(find.text('自动启用 USB DAC'), findsOneWidget);
    await _scrollTo(
      tester,
      find.byKey(const ValueKey<String>('lite-uac2-timeout')),
    );
    expect(find.text('缓冲帧数'), findsOneWidget);
    expect(find.text('缓冲队列'), findsOneWidget);
    expect(find.text('连接超时'), findsOneWidget);
    expect(find.text('开发者诊断'), findsOneWidget);
  });
}
