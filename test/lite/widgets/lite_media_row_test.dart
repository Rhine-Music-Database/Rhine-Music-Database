import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_art_cache.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_image_fade.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

const String _neteaseCover =
    'https://p4.music.126.net/L2cxltzGZH5qf3W1Xn2HxA==/109951174236656026.jpg';

Widget _host(Widget child) => MaterialApp(
  theme: LitePalette.light.theme(Brightness.light),
  home: Center(child: child),
);

double _fadeOpacity(WidgetTester tester) => tester
    .widget<FadeTransition>(
      find.descendant(
        of: find.byType(LiteCover),
        matching: find.byType(FadeTransition),
      ),
    )
    .opacity
    .value;

void main() {
  testWidgets('list covers go through the cache with the 500x500 variant', (
    tester,
  ) async {
    final _RecordingArtCache cache = _RecordingArtCache();
    await tester.pumpWidget(
      _host(
        LiteCover(
          cover: _neteaseCover,
          artCache: cache,
          glyph: LiteGlyph.album,
        ),
      ),
    );
    await tester.pump();

    expect(cache.urls, <String>['$_neteaseCover?param=500y500']);
    expect(find.byType(Image), findsNothing, reason: '还没拿到本地文件');
    expect(find.byType(LiteIcon), findsOneWidget);
    expect(liteImageFadeDuration, const Duration(milliseconds: 200));

    await tester.pumpAndSettle();
  });

  testWidgets('covers reveal only after the first frame, over 200ms', (
    tester,
  ) async {
    await tester.pumpWidget(
      _host(
        const LiteCover(
          cover: 'https://example.test/cover.jpg',
          artCache: null,
          glyph: LiteGlyph.album,
        ),
      ),
    );
    await tester.pump();

    expect(
      tester.widget<Image>(find.byType(Image)).frameBuilder,
      isNotNull,
      reason: '封面靠 frameBuilder 报告出帧',
    );
    expect(_fadeOpacity(tester), 0, reason: '没出帧就不显示');

    final ColoredBox backdrop = tester.widget<ColoredBox>(
      find.descendant(
        of: find.byType(LiteCover),
        matching: find.byType(ColoredBox),
      ),
    );
    expect(backdrop.color, LitePalette.light.surface, reason: '占位块垫底，不留空洞');
  });

  testWidgets('detail covers ask the cache for the original image', (
    tester,
  ) async {
    final _RecordingArtCache cache = _RecordingArtCache();
    await tester.pumpWidget(
      _host(
        LiteCover(
          cover: _neteaseCover,
          artCache: cache,
          glyph: LiteGlyph.album,
          dimension: 210,
          source: LiteCoverSource.original,
        ),
      ),
    );
    await tester.pump();
    await tester.pump();

    expect(cache.urls.first, _neteaseCover, reason: '详情页要原图，不改 500x500 变体');
    expect(
      cache.urls,
      contains('$_neteaseCover?param=500y500'),
      reason: '原图取不到时回落到缩略图',
    );

    await tester.pumpAndSettle();
  });

  testWidgets('protocol-relative covers are normalized before cache lookup', (
    tester,
  ) async {
    final _RecordingArtCache cache = _RecordingArtCache();
    await tester.pumpWidget(
      _host(
        LiteCover(
          cover: '//example.test/cover.jpg',
          artCache: cache,
          glyph: LiteGlyph.album,
        ),
      ),
    );
    await tester.pump();

    expect(cache.urls, <String>['https://example.test/cover.jpg']);

    await tester.pumpAndSettle();
  });

  testWidgets('data-URI covers render directly without entering the cache', (
    tester,
  ) async {
    final _RecordingArtCache cache = _RecordingArtCache();
    await tester.pumpWidget(
      _host(
        LiteCover(
          cover: UriData.fromBytes(<int>[
            1,
            2,
            3,
          ], mimeType: 'image/png').toString(),
          artCache: cache,
          glyph: LiteGlyph.album,
        ),
      ),
    );
    await tester.pump();

    expect(cache.urls, isEmpty);
    expect(find.byType(Image), findsOneWidget);
  });

  testWidgets('failed detail covers retry with bounded backoff', (
    tester,
  ) async {
    final _FailingArtCache cache = _FailingArtCache();
    await tester.pumpWidget(
      _host(
        LiteCover(
          cover: 'https://example.test/retry.jpg',
          artCache: cache,
          glyph: LiteGlyph.album,
          source: LiteCoverSource.original,
        ),
      ),
    );
    await tester.pump();
    // 每次尝试 = 原图 + 缩略图回落。
    expect(cache.requests, 2);

    await tester.pump(const Duration(seconds: 1));
    await tester.pump();
    expect(cache.requests, 4);
    await tester.pump(const Duration(seconds: 3));
    await tester.pump();
    expect(cache.requests, 6);
    await tester.pump(const Duration(seconds: 8));
    await tester.pump();
    expect(cache.requests, 8);
    await tester.pump(const Duration(seconds: 20));
    expect(cache.requests, 8, reason: '重试必须有上界');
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
                    source: LiteCoverSource.original,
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
    await tester.pump();
    expect(cache.requests, 2);

    final RefreshIndicatorState indicator = tester.state<RefreshIndicatorState>(
      find.byType(RefreshIndicator),
    );
    unawaited(indicator.show());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    await tester.pump();
    await tester.pump();
    expect(cache.requests, 4);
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
    bool original = false,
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
    bool original = false,
  }) {
    urls.add(url);
    return Future<String?>.value();
  }
}
