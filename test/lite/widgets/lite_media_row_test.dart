import 'dart:async';

import 'package:clarity_flutter/clarity_flutter.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_art_cache.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_image_fade.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

void main() {
  testWidgets('a provider cover URL is rendered when no cache is available', (
    tester,
  ) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: const Center(
          child: LiteCover(
            cover: 'https://example.test/cover.jpg',
            artCache: null,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pump();

    final Image image = tester.widget<Image>(find.byType(Image));
    final ImageProvider<Object> provider = image.image;
    expect(
      provider is ResizeImage ? provider.imageProvider : provider,
      isA<NetworkImage>(),
    );
    expect(image.filterQuality, FilterQuality.low);
    // [fade] 出帧之前占位块要一直垫着：图片此时是透明层，不能把格子留空。
    expect(find.byType(LiteIcon), findsOneWidget);
    expect(
      tester
          .widget<FadeTransition>(
            find.descendant(
              of: find.byType(LiteCover),
              matching: find.byType(FadeTransition),
            ),
          )
          .opacity
          .value,
      0,
    );
    expect(find.byType(ClarityMask), findsOneWidget);
  });

  testWidgets('covers reveal only after the first frame, over 200ms', (
    tester,
  ) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: const Center(
          child: LiteCover(
            cover: 'https://example.test/cover.jpg',
            artCache: null,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pump();

    final Image image = tester.widget<Image>(find.byType(Image));
    expect(image.frameBuilder, isNotNull, reason: '封面靠 frameBuilder 报告出帧');

    final FadeTransition fade = tester.widget<FadeTransition>(
      find.descendant(
        of: find.byType(LiteCover),
        matching: find.byType(FadeTransition),
      ),
    );
    expect(fade.opacity.value, 0, reason: '没出帧就不显示');
    expect(liteImageFadeDuration, const Duration(milliseconds: 200));

    final ColoredBox backdrop = tester.widget<ColoredBox>(
      find.descendant(
        of: find.byType(LiteCover),
        matching: find.byType(ColoredBox),
      ),
    );
    expect(backdrop.color, LitePalette.light.surface, reason: '占位块垫底，不留空洞');
  });

  testWidgets(
    'a failed cache lookup does not bypass cache with a direct fetch',
    (tester) async {
      final _FailingArtCache cache = _FailingArtCache();
      await tester.pumpWidget(
        MaterialApp(
          theme: LitePalette.light.theme(Brightness.light),
          home: Center(
            child: LiteCover(
              cover: 'https://example.test/unavailable.jpg',
              artCache: cache,
              glyph: LiteGlyph.album,
            ),
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(cache.requests, 1);
      expect(find.byType(Image), findsNothing);
      expect(find.byType(LiteIcon), findsOneWidget);
    },
  );

  testWidgets('protocol-relative covers are normalized before cache lookup', (
    tester,
  ) async {
    final _RecordingArtCache cache = _RecordingArtCache();
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Center(
          child: LiteCover(
            cover: '//example.test/cover.jpg',
            artCache: cache,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(cache.urls, <String>['https://example.test/cover.jpg']);
  });

  testWidgets('netease covers use the bounded thumbnail variant', (
    tester,
  ) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: const Center(
          child: LiteCover(
            cover: 'https://p4.music.126.net/L2cxltzGZH5qf3W1Xn2HxA==/109951174236656026.jpg',
            artCache: null,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pump();

    final Image image = tester.widget<Image>(find.byType(Image));
    final ImageProvider<Object> provider = image.image;
    final NetworkImage network =
        (provider is ResizeImage ? provider.imageProvider : provider)
            as NetworkImage;
    expect(network.url, endsWith('?param=500y500'));
  });

  testWidgets('data-URI covers render directly without entering the cache', (
    tester,
  ) async {
    final _RecordingArtCache cache = _RecordingArtCache();
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Center(
          child: LiteCover(
            cover: UriData.fromBytes(<int>[
              1,
              2,
              3,
            ], mimeType: 'image/png').toString(),
            artCache: cache,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pump();

    expect(cache.urls, isEmpty);
    expect(find.byType(Image), findsOneWidget);
  });

  testWidgets('failed cache lookups retry with bounded backoff', (
    tester,
  ) async {
    final _FailingArtCache cache = _FailingArtCache();
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Center(
          child: LiteCover(
            cover: 'https://example.test/retry.jpg',
            artCache: cache,
            glyph: LiteGlyph.album,
          ),
        ),
      ),
    );
    await tester.pump();
    expect(cache.requests, 1);

    await tester.pump(const Duration(seconds: 1));
    await tester.pump();
    expect(cache.requests, 2);
    await tester.pump(const Duration(seconds: 3));
    await tester.pump();
    expect(cache.requests, 3);
    await tester.pump(const Duration(seconds: 8));
    await tester.pump();
    expect(cache.requests, 4);
    await tester.pump(const Duration(seconds: 20));
    expect(cache.requests, 4, reason: '重试必须有上界');
  });

  testWidgets('pull refresh requeues failed covers', (tester) async {
    final _FailingArtCache cache = _FailingArtCache();
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Scaffold(
          body: LitePullToRefresh(
            name: 'cover-refresh',
            onRefresh: () async {},
            child: ListView(
              physics: const AlwaysScrollableScrollPhysics(),
              children: <Widget>[
                Center(
                  child: LiteCover(
                    cover: 'https://example.test/refresh.jpg',
                    artCache: cache,
                    glyph: LiteGlyph.album,
                  ),
                ),
                const SizedBox(height: 300),
              ],
            ),
          ),
        ),
      ),
    );
    await tester.pump();
    expect(cache.requests, 1);

    final RefreshIndicatorState indicator = tester.state<RefreshIndicatorState>(
      find.byType(RefreshIndicator),
    );
    unawaited(indicator.show());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    await tester.pump();
    expect(cache.requests, 2);
  });
}

class _FailingArtCache extends BasicArtCache {
  _FailingArtCache()
    : super(directory: () async => null, workerFactory: () async => null);

  int requests = 0;

  @override
  Future<String?> localPath(
    String url, {
    BasicArtRequestPriority priority = BasicArtRequestPriority.visible,
  }) {
    requests++;
    return Future<String?>.value();
  }
}

class _RecordingArtCache extends BasicArtCache {
  _RecordingArtCache()
    : super(directory: () async => null, workerFactory: () async => null);

  final List<String> urls = <String>[];

  @override
  Future<String?> localPath(
    String url, {
    BasicArtRequestPriority priority = BasicArtRequestPriority.visible,
  }) {
    urls.add(url);
    return Future<String?>.value();
  }
}
