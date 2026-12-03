import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_art_cache.dart';
import 'package:rhine_music_database/lite/app/lite_shell.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/navigation/lite_navigation.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_frosted.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

const _content = ValueKey<String>('page-content');
const _bar = ValueKey<String>('player');

void main() {
  test('bottom tab selection always chooses the first page in its group', () {
    final navigation = LiteNavigation('discover-first')
      ..updatePages(<LitePage>[
        LitePage('archive', LiteTab.archive, (_) => const Text('档案')),
        LitePage('search', LiteTab.search, (_) => const Text('搜索')),
        LitePage('discover-first', LiteTab.discover, (_) => const Text('发现一')),
        LitePage('discover-last', LiteTab.discover, (_) => const Text('发现二')),
        LitePage('settings', LiteTab.settings, (_) => const Text('设置')),
      ]);
    addTearDown(navigation.dispose);

    navigation.go('discover-last');
    navigation.selectTab(LiteTab.discover);
    expect(navigation.currentId, 'discover-first');
  });

  testWidgets(
    'bottom tab jump updates navigation immediately and ignores stale page events',
    (tester) async {
      final navigation = LiteNavigation('search');
      addTearDown(navigation.dispose);
      await tester.pumpWidget(_app(navigation));

      await tester.tap(find.text('发现'));
      await tester.pump();
      expect(navigation.currentId, 'discover');

      await tester.tap(find.text('搜索'));
      await tester.pump();
      await tester.tap(find.text('设置'));
      await tester.pump();
      expect(navigation.currentId, 'settings');
    },
  );

  testWidgets('brand, bottom tabs and detail stay inside the portrait insets', (
    tester,
  ) async {
    tester.view.physicalSize = const Size(393, 560);
    tester.view.devicePixelRatio = 1;
    tester.view.padding = const FakeViewPadding(top: 26, bottom: 24);
    addTearDown(tester.view.reset);
    final navigation = LiteNavigation('archive');
    addTearDown(navigation.dispose);
    await tester.pumpWidget(_app(navigation));

    final brand = find.text('RHINE LAB');
    expect(tester.getTopLeft(brand).dy, greaterThan(26));
    expect(find.text('MUSIC ARCHIVE / 音乐资料库'), findsOneWidget);
    expect(find.text('AUDIO TERMINAL / RL-004'), findsOneWidget);
    final tabXs = [
      for (final label in ['资料库', '搜索', '发现', '设置'])
        tester.getCenter(find.text(label)).dx,
    ];
    expect(tabXs, orderedEquals([...tabXs]..sort()));
    expect(tester.getBottomLeft(find.text('ARCHIVE')).dy, lessThan(560 - 24));

    await tester.tap(find.text('设置'));
    await tester.pumpAndSettle();
    expect(navigation.group, LiteTab.settings);
    navigation.openDetail(const SizedBox.expand(key: _content));
    await tester.pumpAndSettle();
    // [detail] 详情全屏化：顶栏（RHINE LAB）、公告块、播放条与底部导航都让位，
    // 详情独占整个安全区（上沿贴状态栏、下沿贴手势条）。
    expect(find.text('RHINE LAB'), findsNothing);
    expect(find.text('MUSIC ARCHIVE / 音乐资料库'), findsNothing);
    expect(find.byKey(_bar), findsNothing);
    expect(find.text('ARCHIVE'), findsNothing);
    final Rect detail = tester.getRect(find.byKey(_content));
    expect(detail.top, 26);
    expect(detail.bottom, 560 - 24);
    expect(find.byType(GlowingOverscrollIndicator), findsNothing);
    expect(find.byType(StretchingOverscrollIndicator), findsNothing);

    await tester.binding.handlePopRoute();
    await tester.pumpAndSettle();
    expect(navigation.detail, isNull);
    expect(navigation.currentId, 'settings');
    // 详情关闭后顶栏、播放条与底部导航全部恢复。
    expect(find.text('RHINE LAB'), findsOneWidget);
    expect(find.byKey(_bar), findsOneWidget);
    expect(find.text('ARCHIVE'), findsOneWidget);
  });

  testWidgets('keyboard hides the footer and sideways swipe moves one page', (
    tester,
  ) async {
    tester.view.physicalSize = const Size(393, 620);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
    final navigation = LiteNavigation('search');
    addTearDown(navigation.dispose);
    await tester.pumpWidget(_app(navigation));

    await tester.tap(find.byType(TextField));
    tester.view.viewInsets = const FakeViewPadding(bottom: 240);
    await tester.pumpAndSettle();
    expect(tester.testTextInput.isVisible, isTrue);
    expect(find.byKey(_bar), findsNothing);
    expect(find.text('发现'), findsNothing);

    await tester.dragFrom(const Offset(350, 230), const Offset(-330, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'discover');
    expect(find.byKey(_bar), findsNothing);

    tester.view.resetViewInsets();
    await tester.pumpAndSettle();
    expect(find.byKey(_bar), findsOneWidget);
    await tester.dragFrom(const Offset(350, 230), const Offset(-330, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'settings');
  });

  testWidgets('navigation updates the shell without rebuilding cached pages', (
    tester,
  ) async {
    final navigation = LiteNavigation('archive');
    addTearDown(navigation.dispose);
    final Map<String, int> builds = <String, int>{};
    LitePage page(String id, LiteTab group, String label) =>
        LitePage(id, group, (_) {
          builds.update(id, (value) => value + 1, ifAbsent: () => 1);
          return Text(label);
        }, revision: id);
    await tester.pumpWidget(
      MaterialApp(
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            page('archive', LiteTab.archive, '档案列表'),
            page('search', LiteTab.search, '搜索内容'),
            page('discover', LiteTab.discover, '发现内容'),
            page('settings', LiteTab.settings, '设置内容'),
          ],
        ),
      ),
    );
    await tester.pumpAndSettle();
    final int archiveBuilds = builds['archive']!;

    await tester.tap(find.text('搜索'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('资料库'));
    await tester.pumpAndSettle();

    expect(builds['archive'], archiveBuilds);
  });

  testWidgets('a page revision refreshes cached content', (tester) async {
    final navigation = LiteNavigation('archive');
    addTearDown(navigation.dispose);

    Widget shell(String label, Object revision) => MaterialApp(
      home: LiteShell(
        navigation: navigation,
        pages: <LitePage>[
          LitePage(
            'archive',
            LiteTab.archive,
            (_) => Text(label),
            revision: revision,
          ),
        ],
      ),
    );

    await tester.pumpWidget(shell('旧内容', 1));
    expect(find.text('旧内容'), findsOneWidget);

    await tester.pumpWidget(shell('新内容', 2));
    await tester.pumpAndSettle();
    expect(find.text('旧内容'), findsNothing);
    expect(find.text('新内容'), findsOneWidget);
  });

  testWidgets('cover loading starts after a newly active page becomes idle', (
    tester,
  ) async {
    final LiteNavigation navigation = LiteNavigation('archive');
    addTearDown(navigation.dispose);
    final _CountingCache cache = _CountingCache();
    await tester.pumpWidget(
      MaterialApp(
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            LitePage('archive', LiteTab.archive, (_) => const Text('档案')),
            LitePage(
              'search',
              LiteTab.search,
              (_) => Center(
                child: LiteCover(
                  cover: 'https://example.test/cover.jpg',
                  artCache: cache,
                  glyph: LiteGlyph.album,
                ),
              ),
            ),
          ],
        ),
      ),
    );
    navigation.selectTab(LiteTab.search);
    await tester.pump();

    for (int i = 0; i < 31; i += 1) {
      await tester.pump(const Duration(milliseconds: 16));
    }
    expect(cache.requests, 0);
    // [motion] 换页动画（~280ms）里目标页随视口渐入才被构建，门控激活比
    // 瞬跳晚一帧；多泵几帧覆盖位移——空闲计时照样在激活后 500ms 放行。
    for (int i = 0; i < 3; i += 1) {
      await tester.pump(const Duration(milliseconds: 16));
    }
    expect(cache.requests, 1);
  });
}

Widget _app(LiteNavigation navigation) => MaterialApp(
  scrollBehavior: const LiteScrollBehavior(),
  home: LiteShell(
    navigation: navigation,
    playerBar: const SizedBox(height: litePlayerBarInset, key: _bar),
    pages: [
      LitePage('archive', LiteTab.archive, (_) => const Text('档案列表')),
      LitePage(
        'search',
        LiteTab.search,
        (_) => const Column(
          children: [
            TextField(),
            Expanded(child: SizedBox.expand()),
          ],
        ),
      ),
      LitePage('discover', LiteTab.discover, (_) => const Text('发现内容')),
      LitePage('settings', LiteTab.settings, (_) => const Text('设置内容')),
    ],
  ),
);

class _CountingCache extends BasicArtCache {
  _CountingCache()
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
