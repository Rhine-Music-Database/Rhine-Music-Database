import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_settings.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/data/settings/basic_settings_port.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_link.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_dsp.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_ports.dart';

class _Audio implements BasicAudioPort, BasicAudioVolumePort {
  BasicAudioState _state = const BasicAudioState(playing: true);
  final List<String> calls = <String>[];

  @override
  BasicAudioState get state => _state;

  @override
  void addListener(void Function(BasicAudioState) listener) {}

  @override
  void removeListener(void Function(BasicAudioState) listener) {}

  @override
  Future<void> prepare(String url, {required int generation}) async => calls.add('prepare');

  @override
  Future<void> play({required int generation}) async {
    calls.add('play');
    _state = const BasicAudioState(playing: true);
  }

  @override
  Future<void> pause({required int generation}) async {
    calls.add('pause');
    _state = const BasicAudioState();
  }

  @override
  Future<void> seekTo(double positionMs, {required int generation}) async {}

  @override
  Future<void> stop() async {}

  @override
  Future<void> dispose() async {}

  @override
  Future<void> setVolume(double fraction) async => calls.add('volume:$fraction');
}

class _Dsp implements LiteAudioPort {
  LiteAudioPayload? payload;

  @override
  Future<int?> audioSessionId() async => 7;

  @override
  Future<void> apply(LiteAudioPayload payload) async => this.payload = payload;

  @override
  Future<void> release() async {}
}

class _Uac2 implements LiteUac2Port {
  LiteUac2Settings? settings;

  @override
  Future<List<LiteUac2Device>> devices() async => const <LiteUac2Device>[];

  @override
  Future<bool> requestPermission(String deviceId) async => true;

  @override
  Future<LiteUac2Status> route(String deviceId, LiteUac2Settings settings) async {
    this.settings = settings;
    return LiteUac2Status(deviceId: deviceId, connected: true, active: true);
  }

  @override
  Future<LiteUac2Status> clearRoute() async => LiteUac2Status.disconnected;

  @override
  Future<void> updateSettings(LiteUac2Settings settings) async {
    this.settings = settings;
  }
}

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  test('uses persisted settings prefix by default', () {
    final LiteAudioLink link = LiteAudioLink(
      audio: _Audio(),
      storage: MemoryBasicSettingsPort(),
      dsp: _Dsp(),
      uac2: _Uac2(),
    );
    addTearDown(link.dispose);
    expect(link.storageKey, '${basicSettingsPreferencePrefix}lite-audio-config');
  });

  test('loads persisted config and applies DSP', () async {
    final MemoryBasicSettingsPort storage = MemoryBasicSettingsPort(
      values: <String, String>{
        'lite-audio-config': '{"engine":"lowLatency","extendedVolume":1.5,"antiClip":true}',
      },
    );
    final _Audio audio = _Audio();
    final _Dsp dsp = _Dsp();
    final LiteAudioLink link = LiteAudioLink(
      audio: audio,
      storage: storage,
      dsp: dsp,
      uac2: _Uac2(),
      storageKey: 'lite-audio-config',
    );
    await link.load();
    expect(link.config.engine, LiteAudioEngine.lowLatency);
    await link.update(link.config);
    expect(dsp.payload?.enabled, isTrue);
    expect(dsp.payload?.audioSessionId, 7);
    expect(storage.values['lite-audio-config'], contains('lowLatency'));
  });

  test('manual pause and resume use fade only', () async {
    final _Audio audio = _Audio();
    final LiteAudioLink link = LiteAudioLink(
      audio: audio,
      storage: MemoryBasicSettingsPort(),
      dsp: _Dsp(),
      uac2: _Uac2(),
      storageKey: 'lite-audio-config',
      fadeDurationMs: 20,
    );
    await link.load();
    await link.manualPause();
    expect(audio.calls, contains('pause'));
    await link.manualResume();
    expect(audio.calls, contains('play'));
  });

  test('manual pause does not run when audio already paused', () async {
    final _Audio audio = _Audio();
    audio._state = const BasicAudioState();
    final LiteAudioLink link = LiteAudioLink(
      audio: audio,
      storage: MemoryBasicSettingsPort(),
      dsp: _Dsp(),
      uac2: _Uac2(),
      storageKey: 'lite-audio-config',
      fadeDurationMs: 0,
    );
    await link.load();
    await link.manualPause();
    expect(audio.calls, isEmpty);
  });

  test('uac2 routes device and stores settings', () async {
    final _Uac2 uac2 = _Uac2();
    final LiteAudioLink link = LiteAudioLink(
      audio: _Audio(),
      storage: MemoryBasicSettingsPort(),
      dsp: _Dsp(),
      uac2: uac2,
      storageKey: 'lite-audio-config',
    );
    await link.load();
    await link.routeUac2('dac');
    expect(uac2.settings?.bitPerfect, isFalse);
    expect(link.uac2Status.active, isTrue);
    await link.updateUac2(link.config.uac2.copyWith(bitPerfect: true));
    expect(uac2.settings?.bitPerfect, isTrue);
  });
}
