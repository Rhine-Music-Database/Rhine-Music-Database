import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_dsp.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';

void main() {
  test('disabled DSP becomes bypass payload', () {
    final LiteAudioPayload payload = buildLiteAudioPayload(
      const LiteAudioConfig(),
      audioSessionId: 42,
    );
    expect(payload.enabled, isFalse);
    expect(payload.audioSessionId, 42);
    expect(payload.extendedVolumeMb, 0);
    expect(payload.eq['enabled'], isFalse);
  });

  test('tone controls merge into graphic bands', () {
    final LiteAudioPayload payload = buildLiteAudioPayload(
      const LiteAudioConfig(
        eq: LiteEqualizerConfig(
          enabled: true,
          preampDb: -2,
          tone: LiteToneControl(lowDb: 3, midDb: -2, highDb: 1),
        ),
        graphicEq: <double>[0, 4, -4],
      ),
      audioSessionId: 1,
    );
    expect(payload.enabled, isTrue);
    expect(payload.eq['preampDb'], -2);
    expect(payload.graphicEq, <double>[3, 0, 4, -4, -2, 1]);
  });

  test('extended volume and anti-clipping share one session', () {
    final LiteAudioPayload payload = buildLiteAudioPayload(
      const LiteAudioConfig(extendedVolume: 2, antlClip: true),
      audioSessionId: null,
    );
    expect(payload.requiresSession, isTrue);
    expect(payload.extendedVolumeMb, 602);
    expect(payload.limiter['enabled'], isTrue);
    expect(payload.audioSessionId, isNull);
  });
}
