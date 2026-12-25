import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_art_cache.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_cover_load_gate.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

void main() {
  testWidgets('covers start only after the page idle delay', (tester) async {
    final _CountingArtCache cache = _CountingArtCache();
    await tester.pumpWidget(_app(cache: cache, active: true));

    await _pumpTicks(tester, 31);
    expect(cache.requests, 0);
    await _pumpTicks(tester, 1);
    expect(cache.requests, 1);
  });

  testWidgets(
    'touch pauses the idle countdown and resumes from the remainder',
    (tester) async {
      final _CountingArtCache cache = _CountingArtCache();
      await tester.pumpWidget(_app(cache: cache, active: true));
      await _pumpTicks(tester, 19);
      expect(cache.requests, 0);

      final TestGesture gesture = await tester.startGesture(
        tester.getCenter(find.byType(LiteCover)),
      );
      await _pumpTicks(tester, 44);
      expect(cache.requests, 0, reason: '按住期间不得开始封面加载');

      await gesture.up();
      await _pumpTicks(tester, 9);
      expect(cache.requests, 0, reason: '只走完剩余约 200ms 的一部分');
      await _pumpTicks(tester, 4);
      expect(cache.requests, 1);
    },
  );

  testWidgets('inactive pages do not start covers until activated', (
    tester,
  ) async {
    final _CountingArtCache cache = _CountingArtCache();
    await tester.pumpWidget(_app(cache: cache, active: false));
    await _pumpTicks(tester, 64);
    expect(cache.requests, 0);

    await tester.pumpWidget(_app(cache: cache, active: true));
    await _pumpTicks(tester, 32);
    expect(cache.requests, 1);
  });
}

Future<void> _pumpTicks(WidgetTester tester, int count) async {
  for (int i = 0; i < count; i += 1) {
    await tester.pump(const Duration(milliseconds: 16));
  }
}

Widget _app({required _CountingArtCache cache, required bool active}) =>
    MaterialApp(
      theme: LitePalette.light.theme(Brightness.light),
      home: Scaffold(
        body: LiteCoverLoadGate(
          active: active,
          child: Center(
            child: SizedBox(
              width: 100,
              height: 100,
              child: ColoredBox(
                color: Colors.white,
                child: LiteCover(
                  cover: 'https://example.test/cover.jpg',
                  artCache: cache,
                  glyph: LiteGlyph.album,
                ),
              ),
            ),
          ),
        ),
      ),
    );

class _CountingArtCache extends BasicArtCache {
  _CountingArtCache()
    : super(directory: () async => null, workerFactory: () async => null);

  int requests = 0;

  @override
  Future<String?> localPath(
    String url, {
    BasicArtRequestPriority priority = BasicArtRequestPriority.visible,
    bool original = false,
  }) {
    requests++;
    return Future<String?>.value();
  }
}
