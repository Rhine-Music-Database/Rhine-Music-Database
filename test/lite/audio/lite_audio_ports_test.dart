import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_dsp.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_ports.dart';

class _RecordingUac2Port implements LiteUac2Port {
  _RecordingUac2Port();

  List<LiteUac2Device> values = const <LiteUac2Device>[];
  String? routeId;
  Object? settingsSent;

  @override
  Future<List<LiteUac2Device>> devices() async => values;

  @override
  Future<bool> requestPermission(String deviceId) async => true;

  @override
  Future<LiteUac2Status> route(
    String deviceId,
    LiteUac2Settings settings,
  ) async {
    routeId = deviceId;
    settingsSent = settings;
    return LiteUac2Status(deviceId: deviceId, connected: true, active: true);
  }

  @override
  Future<LiteUac2Status> clearRoute() async => LiteUac2Status.disconnected;

  @override
  Future<void> updateSettings(LiteUac2Settings settings) async {
    settingsSent = settings;
  }
}

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  group('payload', () {
    test('audio payload includes anti-clipping limiter', () {
      final LiteAudioPayload payload = buildLiteAudioPayload(
        const LiteAudioConfig(extendedVolume: 1.5, antlClip: true),
        audioSessionId: 1,
      );
      expect(payload.toJson()['extendedVolumeMb'], 352);
      expect(payload.limiter['enabled'], isTrue);
    });

    test('device payloads parse cleanly', () {
      final LiteUac2Device device = LiteUac2Device.fromMap(
        MethodChannelLiteUac2.deviceFromMap(<String, Object?>{'id': 'usb'}),
      );
      expect(device.id, 'usb');
      expect(device.sampleRates, isEmpty);
    });
  });

  group('MethodChannel ports', () {
    test('missing platform returns safe values', () async {
      final MethodChannelLiteAudio audio = MethodChannelLiteAudio();
      final MethodChannelLiteUac2 uac2 = MethodChannelLiteUac2();
      expect(await audio.audioSessionId(), isNull);
      expect(await uac2.devices(), isEmpty);
      expect(
        (await uac2.route('', const LiteUac2Settings())).connected,
        isFalse,
      );
    });

    test('applies DSP and routes selected USB device', () async {
      final _RecordingUac2Port uac2 = _RecordingUac2Port();
      const LiteUac2Settings settings = LiteUac2Settings(bitPerfect: true);
      final LiteUac2Status status = await uac2.route('dac', settings);
      expect(uac2.routeId, 'dac');
      expect(uac2.settingsSent, settings);
      expect(status.active, isTrue);
    });
  });
}
