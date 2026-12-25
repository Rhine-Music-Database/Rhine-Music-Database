import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:material_ui/material_ui.dart';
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

/// 1x1 透明 PNG：让 `Image.file` 真的能解码，而不是走 errorBuilder。
const String _tinyPng =
    'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQ'
    'DwAEhQGAhKmMIQAAAABJRU5ErkJggg==';

String _writePng(Directory dir, String name) {
  final File file = File('${dir.path}/$name')
    ..writeAsBytesSync(base64Decode(_tinyPng));
  return file.path;
}

/// 当前上屏的本地文件路径。
String? _shownFile(WidgetTester tester) {
  final ImageProvider<Object> provider = tester
      .widget<Image>(find.byType(Image))
      .image;
  final ImageProvider<Object> inner = provider is ResizeImage
      ? provider.imageProvider
      : provider;
  return inner is FileImage ? inner.file.path : null;
}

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

    final Iterable<ColoredBox> backdrops = tester.widgetList<ColoredBox>(
      find.descendant(
        of: find.byType(LiteCover),
        matching: find.byType(ColoredBox),
      ),
    );
    expect(backdrops, isNotEmpty, reason: '占位块垫底，不留空洞');
    expect(
      backdrops.every(
        (ColoredBox box) => box.color == LitePalette.light.surface,
      ),
      isTrue,
      reason: '垫底与占位同色',
    );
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

    expect(
      cache.urls.first,
      '$_neteaseCover?param=500y500',
      reason: '缩略图先上屏，别让大图把首帧压住',
    );
    expect(cache.urls, contains(_neteaseCover), reason: '缩略图之后要原图');

    await tester.pumpAndSettle();
  });

  testWidgets('detail covers swap the thumbnail for the original in place', (
    tester,
  ) async {
    final Directory dir = Directory.systemTemp.createTempSync('lite-cover');
    addTearDown(() => dir.deleteSync(recursive: true));
    final String thumb = _writePng(dir, 'thumb.png');
    final String original = _writePng(dir, 'original.png');
    final Completer<String?> big = Completer<String?>();
    final _StagedArtCache cache = _StagedArtCache(
      thumbnail: thumb,
      originalPath: big.future,
    );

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

    expect(_shownFile(tester), thumb, reason: '原图没到之前先显示缩略图');

    big.complete(original);
    await tester.pump();
    await tester.pump();

    expect(_shownFile(tester), original, reason: '原图到了替换同一张图');
    await tester.pumpAndSettle();
  });

  // [seed] 展开动画的封面副本靠垫图躲开「占位块 → 淡入」那一次闪：
  // 垫图（条子上已经解码好的那张）从第一帧就在，等本地文件解析出来、
  // 高分辨率版本出帧后再淡入替换。
  testWidgets('seed stands in until the cover resolves, then hands over', (
    tester,
  ) async {
    final Directory dir = Directory.systemTemp.createTempSync('lite-seed');
    addTearDown(() => dir.deleteSync(recursive: true));
    final String path = _writePng(dir, 'cover.png');
    final Completer<String?> pending = Completer<String?>();
    const ValueKey<String> seedKey = ValueKey<String>('seed');

    await tester.pumpWidget(
      _host(
        LiteCover(
          cover: _neteaseCover,
          artCache: _DeferredArtCache(pending.future),
          glyph: LiteGlyph.album,
          seed: const ColoredBox(color: Color(0xFF123456), key: seedKey),
        ),
      ),
    );
    await tester.pump();

    // 路径还没解析出来：垫图顶上，占位块（图标）与空 Image 都不出现。
    expect(find.byKey(seedKey), findsOneWidget);
    expect(find.byType(LiteIcon), findsNothing, reason: '不留占位块空档');
    expect(find.byType(Image), findsNothing);

    pending.complete(path);
    await tester.pump();
    await tester.pump();

    // 本地文件到了：同一位置叠上图片（淡入起点为 0，等它真的出帧才动），
    // 垫图继续托底——这中间没有任何一帧是空的。
    expect(_shownFile(tester), path);
    expect(_fadeOpacity(tester), 0, reason: '出帧前不显示图片');
    expect(find.byKey(seedKey), findsOneWidget, reason: '垫图一直托底');
    expect(find.byType(LiteIcon), findsNothing, reason: '不留占位块空档');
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

    final LitePullToRefreshState indicator = tester
        .state<LitePullToRefreshState>(find.byType(LitePullToRefresh));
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

/// 缩略图立刻可用、原图稍后才回来——详情页首帧用的就是这种时序。
class _StagedArtCache extends BasicArtCache {
  _StagedArtCache({required this.thumbnail, required this.originalPath})
    : super(directory: () async => null, workerFactory: () async => null);

  final String thumbnail;
  final Future<String?> originalPath;

  @override
  Future<String?> localPath(
    String url, {
    BasicArtRequestPriority priority = BasicArtRequestPriority.visible,
    bool original = false,
  }) => original ? originalPath : Future<String?>.value(thumbnail);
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

/// 解析要等外部放行：用来观察「路径还没到」那几帧里垫图是否顶住。
class _DeferredArtCache extends BasicArtCache {
  _DeferredArtCache(this.pending)
    : super(directory: () async => null, workerFactory: () async => null);

  final Future<String?> pending;

  @override
  Future<String?> localPath(
    String url, {
    BasicArtRequestPriority priority = BasicArtRequestPriority.visible,
    bool original = false,
  }) => pending;
}
