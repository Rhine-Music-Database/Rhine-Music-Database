import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/data/settings/basic_settings_port.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_link.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_dsp.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_ports.dart';
import 'package:rhine_music_database/lite/audio/pages/lite_audio_settings_page.dart';
import 'package:rhine_music_database/lite/audio/pages/lite_uac2_page.dart';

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
  @override
  Future<int?> audioSessionId() async => 1;

  @override
  Future<void> apply(LiteAudioPayload payload) async {}

  @override
  Future<void> release() async {}
}

class _Uac2 implements LiteUac2Port {
  @override
  Future<List<LiteUac2Device>> devices() async => const <LiteUac2Device>[];

  @override
  Future<bool> requestPermission(String deviceId) async => true;

  @override
  Future<LiteUac2Status> route(String deviceId, LiteUac2Settings settings) async =>
      LiteUac2Status(deviceId: deviceId, connected: true, active: true);

  @override
  Future<LiteUac2Status> clearRoute() async => LiteUac2Status.disconnected;

  @override
  Future<void> updateSettings(LiteUac2Settings settings) async {}
}

void main() {
  testWidgets('audio page renders all settings groups', (tester) async {
    final LiteAudioLink link = LiteAudioLink(
      audio: _Audio(),
      storage: MemoryBasicSettingsPort(),
      dsp: _Dsp(),
      uac2: _Uac2(),
    );
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(MaterialApp(home: LiteAudioSettingsPage(link: link)));
    await tester.pumpAndSettle();
    expect(find.text('引擎'), findsOneWidget);
    await tester.scrollUntilVisible(find.text('动态'), 500);
    await tester.pumpAndSettle();
    expect(find.text('动态'), findsOneWidget);
    await tester.scrollUntilVisible(find.text('USB 音频 UAC2'), 500);
    await tester.pumpAndSettle();
    expect(find.text('USB 音频 UAC2'), findsWidgets);
    expect(find.text('FX'), findsWidgets);
    expect(find.text('音量'), findsOneWidget);
    expect(find.text('USB 音频 UAC2'), findsWidgets);
  });

  testWidgets('uac2 page shows format experimental and advanced sections', (tester) async {
    final LiteAudioLink link = LiteAudioLink(
      audio: _Audio(),
      storage: MemoryBasicSettingsPort(),
      dsp: _Dsp(),
      uac2: _Uac2(),
    );
    addTearDown(link.dispose);
    await link.load();
    await tester.pumpWidget(MaterialApp(home: LiteUac2Page(link: link)));
    await tester.pumpAndSettle();
    expect(find.text('设备信息'), findsOneWidget);
    await tester.scrollUntilVisible(find.text('音频格式'), 500);
    await tester.pumpAndSettle();
    await tester.scrollUntilVisible(find.text('高级'), 500);
    await tester.pumpAndSettle();
    expect(find.text('实验性'), findsOneWidget);
    expect(find.text('高级'), findsOneWidget);
    await tester.scrollUntilVisible(find.text('未连接'), -500);
    await tester.pumpAndSettle();
    expect(find.text('未连接'), findsOneWidget);
  });
}
