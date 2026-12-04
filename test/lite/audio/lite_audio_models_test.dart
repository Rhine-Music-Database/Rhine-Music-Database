import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';

void main() {
  group('LiteAudioConfig', () {
    test('uses safe defaults', () {
      const LiteAudioConfig config = LiteAudioConfig();
      expect(config.engine, LiteAudioEngine.androidManaged);
      expect(config.eq.enabled, isFalse);
      expect(config.eq.preampDb, 0);
      expect(config.eq.tone, const LiteToneControl());
      expect(config.graphicEq, isEmpty);
      expect(config.compressor.enabled, isFalse);
      expect(config.limiter.enabled, isFalse);
      expect(config.fx.enabled, isFalse);
      expect(config.convolver.enabled, isFalse);
      expect(config.fade.durationMs, 240);
      expect(config.antlClip, isFalse);
      expect(config.uac2.bitPerfect, isFalse);
      expect(config.uac2.experimental, isFalse);
    });

    test('clamps nested numeric values', () {
      final LiteAudioConfig config = const LiteAudioConfig().copyWith(
        eq: const LiteEqualizerConfig(
          enabled: true,
          preampDb: 20,
          tone: LiteToneControl(lowDb: -30, midDb: 40, highDb: -99),
        ),
        graphicEq: const <double>[99, -99, 0],
        compressor: const LiteCompressorConfig(
          thresholdDb: -80,
          ratio: 99,
          attackMs: -1,
          releaseMs: 5000,
          makeupGainDb: 99,
        ),
        limiter: const LiteLimiterConfig(
          inputGainDb: 99,
          ceilingDb: 9,
          releaseMs: -5,
        ),
        fx: const LiteFxConfig(balance: 9, width: 0, mix: 9, feedback: 9),
        extendedVolume: 9,
        antlClip: true,
        fade: const LiteFadeConfig(durationMs: 9999),
      );
      expect(config.eq.preampDb, 12);
      expect(config.eq.tone.lowDb, -12);
      expect(config.eq.tone.midDb, 12);
      expect(config.eq.tone.highDb, -12);
      expect(config.graphicEq, const <double>[12, -12, 0]);
      expect(config.compressor.thresholdDb, -60);
      expect(config.compressor.attackMs, 0);
      expect(config.extendedVolume, 2);
      expect(config.fade.durationMs, 1000);
    });

    test('round trips through json', () {
      const LiteAudioConfig source = LiteAudioConfig(
        engine: LiteAudioEngine.lowLatency,
        eq: LiteEqualizerConfig(
          enabled: true,
          preampDb: -3,
          tone: LiteToneControl(lowDb: 2, midDb: -1, highDb: 3),
        ),
        graphicEq: <double>[1, -2, 3],
      );
      expect(LiteAudioConfig.fromJson(source.toJson()), source);
    });

    test('changed only replaces supplied values', () {
      const LiteAudioConfig source = LiteAudioConfig(
        engine: LiteAudioEngine.usbDac,
        fade: LiteFadeConfig(durationMs: 320),
      );
      final LiteAudioConfig changed = source.copyWith(antlClip: true);
      expect(changed.engine, LiteAudioEngine.usbDac);
      expect(changed.antlClip, isTrue);
      expect(changed.fade.durationMs, 320);
    });
  });

  group('UAC2', () {
    test('parses device map', () {
      final LiteUac2Device device = LiteUac2Device.fromMap(<String, Object?>{
        'id': 'dac',
        'name': 'Rhine DAC',
        'manufacturer': 'Rhine',
        'productName': 'DAC',
        'serial': '123',
        'vendorId': 0x1234,
        'productId': 0x5678,
        'sampleRates': <int>[44100, 96000],
        'bitDepths': <int>[16, 24],
        'channels': 2,
        'volumeFraction': 0.75,
        'active': true,
      });
      expect(device.id, 'dac');
      expect(device.manufacturer, 'Rhine');
      expect(device.sampleRates, const <int>[44100, 96000]);
      expect(device.bitDepths, const <int>[16, 24]);
      expect(device.active, isTrue);
    });

    test('status parses route errors and unknown devices', () {
      expect(LiteUac2Status.fromMap(null).connected, isFalse);
      final LiteUac2Status status = LiteUac2Status.fromMap(<String, Object?>{
        'deviceId': 'dac',
        'connected': true,
        'error': 'permission denied',
      });
      expect(status.connected, isTrue);
      expect(status.error, 'permission denied');
    });
  });
}
