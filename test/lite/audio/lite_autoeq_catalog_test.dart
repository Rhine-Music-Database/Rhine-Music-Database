import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/audio/autoeq/lite_autoeq_catalog.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_dsp.dart';
import 'package:rhine_music_database/lite/audio/lite_audio_models.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  test(
    'bundled Flick AutoEQ catalog loads and searches exact models',
    () async {
      final LiteAutoEqCatalog catalog = LiteAutoEqCatalog();
      final List<LiteAutoEqEntry> entries = await catalog.load();
      final List<String> brands = await catalog.brands();
      expect(entries.length, greaterThan(400));
      expect(brands, contains('Moondrop'));

      final List<LiteAutoEqSearchResult> results = catalog.search(
        'Blessing 3',
        brand: 'Moondrop',
        limit: 10,
      );
      expect(results, isNotEmpty);
      expect(results.first.entry.profile.brand, 'Moondrop');
      expect(
        results.first.entry.profile.model.toLowerCase(),
        contains('blessing'),
      );
      expect(results.first.entry.profile.bands, isNotEmpty);
    },
  );

  test(
    'AutoEQ profile becomes the exact native parametric EQ payload',
    () async {
      final LiteAutoEqCatalog catalog = LiteAutoEqCatalog();
      final LiteAutoEqEntry entry = (await catalog.load()).first;
      final LiteAudioConfig config = LiteAudioConfig(
        eq: LiteEqualizerConfig(
          enabled: true,
          preampDb: entry.profile.preampDb,
          autoEq: entry.profile,
        ),
      );
      final LiteAudioPayload payload = buildLiteAudioPayload(
        config,
        audioSessionId: 1,
      );
      expect(payload.enabled, isTrue);
      expect(payload.eq['enabled'], isTrue);
      expect(payload.eq['preampDb'], entry.profile.preampDb);
      expect(payload.parametricEq, hasLength(entry.profile.bands.length));
      expect(payload.parametricEq.first['frequencyHz'], greaterThan(0));
      expect(payload.parametricEq.first['type'], isA<String>());
    },
  );

  test('AutoEQ preserves upstream Q values above the legacy ceiling', () {
    final LiteAutoEqEntry entry = LiteAutoEqEntry.fromJson(<String, Object?>{
      'id': 'high-q',
      'b': 'Demo',
      'm': 'Headphone',
      't': 'over-ear',
      's': 'AutoEq',
      'pa': -3,
      'g': <Object?>[
        <Object?>[1000, 2, 18, 'PK'],
      ],
    });
    expect(entry.profile.bands.single.q, 18);
  });
}
