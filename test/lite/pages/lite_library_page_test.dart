import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/app/lite_shell.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/navigation/lite_navigation.dart';
import 'package:rhine_music_database/lite/pages/lite_library_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';

import '../lite_test_audio.dart';

void main() {
  test('playlist rows recover their own provider cover', () {
    const BasicViewState state = BasicViewState(
      searchRemote: true,
      selectedLane: 2,
      serverPlaylists: <BasicLocalPlaylist>[
        BasicLocalPlaylist(
          id: 'owned',
          title: '自己的歌单',
          cover: 'https://example.test/owned.jpg',
        ),
      ],
      serverCollectedPlaylists: <BasicLocalPlaylist>[
        BasicLocalPlaylist(
          id: 'saved',
          title: '收藏歌单',
          cover: 'https://example.test/saved.jpg',
        ),
      ],
    );
    const BasicListItem owned = BasicListItem(
      title: '自己的歌单',
      kind: 'playlist',
      index: 0,
      id: 'owned',
    );
    const BasicListItem saved = BasicListItem(
      title: '收藏歌单',
      kind: 'playlist',
      index: 0,
      id: 'saved',
    );

    expect(liteItemCover(state, owned), 'https://example.test/owned.jpg');
    expect(
      liteItemCover(state.copyWith(selectedLane: 3), saved),
      'https://example.test/saved.jpg',
    );
  });

  testWidgets('descriptor lanes page below a fixed card tab strip', (
    tester,
  ) async {
    final controller = _Controller();
    final navigation = LiteNavigation('archive');
    addTearDown(controller.dispose);
    addTearDown(navigation.dispose);
    await tester.binding.setSurfaceSize(const Size(393, 650));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    final opened = <BasicListItem>[];
    const tabs = <LiteLibraryTab>[
      LiteLibraryTab(1, '喜欢的歌曲'),
      LiteLibraryTab(2, '我的歌单'),
      LiteLibraryTab(3, '全部歌曲'),
      LiteLibraryTab(4, '全部专辑'),
      LiteLibraryTab(0, '搜索结果'),
    ];
    await tester.pumpWidget(
      MaterialApp(
        scrollBehavior: const LiteScrollBehavior(),
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            LitePage(
              'archive',
              LiteTab.archive,
              (_) => LiteLibraryPage(
                controller: controller,
                tabs: tabs,
                onOpenItem: opened.add,
                searchResults: const Center(child: Text('搜索数据')),
              ),
            ),
          ],
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.byType(LiteSegmentedTabs), findsOneWidget);
    expect(find.byType(ChoiceChip), findsNothing);
    expect(
      tester
          .widgetList<Text>(
            find.descendant(
              of: find.byType(LiteSegmentedTabs),
              matching: find.byType(Text),
            ),
          )
          .map((Text text) => text.data),
      <String>['红心歌曲', '我的歌单', '全部歌曲', '全部专辑', '搜索结果'],
    );
    final Finder tabStrip = find.byType(LiteSegmentedTabs);
    final Rect fixedTabs = tester.getRect(tabStrip);
    expect(fixedTabs.left, 0);
    expect(fixedTabs.right, 393);
    expect(find.text('测试艺人 - 测试专辑'), findsOneWidget);
    await tester.tap(find.text('红心单曲'));
    expect(opened.single.id, 'liked-0');

    const body = Offset(320, 330);
    await tester.dragFrom(body, const Offset(280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'archive');
    expect(tester.getRect(tabStrip), fixedTabs);

    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'archive');
    expect(tester.getRect(tabStrip), fixedTabs);
    await tester.tap(find.text('自建内容'));
    expect(opened.last.id, 'mine');

    for (final String label in <String>['全部歌曲', '全部专辑']) {
      await tester.tap(
        find.descendant(of: tabStrip, matching: find.text(label)),
      );
      await tester.pumpAndSettle();
      expect(tester.getRect(tabStrip), fixedTabs);
    }
    expect(find.text('普通目录专辑'), findsOneWidget);
    await tester.tap(find.text('普通目录专辑'));
    expect(opened.last.kind, 'album');

    await tester.tap(
      find.descendant(of: tabStrip, matching: find.text('搜索结果')),
    );
    await tester.pumpAndSettle();
    expect(find.text('搜索数据'), findsOneWidget);
    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'archive');
    expect(find.text('搜索数据'), findsOneWidget);

    await tester.dragFrom(const Offset(220, 360), const Offset(0, -220));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'archive');
    expect(find.byType(GlowingOverscrollIndicator), findsNothing);
    expect(find.byType(StretchingOverscrollIndicator), findsNothing);
  });

  testWidgets('song rows play on tap and park details in the more menu', (
    tester,
  ) async {
    final _Controller controller = _Controller();
    final LiteNavigation navigation = LiteNavigation('archive');
    addTearDown(controller.dispose);
    addTearDown(navigation.dispose);
    await tester.binding.setSurfaceSize(const Size(393, 650));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    final List<BasicListItem> opened = <BasicListItem>[];
    final List<SirenSong> details = <SirenSong>[];
    await tester.pumpWidget(
      MaterialApp(
        scrollBehavior: const LiteScrollBehavior(),
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            LitePage(
              'archive',
              LiteTab.archive,
              (_) => LiteLibraryPage(
                controller: controller,
                tabs: const <LiteLibraryTab>[LiteLibraryTab(1, '喜欢的歌曲')],
                onOpenItem: opened.add,
                onOpenDetails: details.add,
                searchResults: const Center(child: Text('搜索数据')),
              ),
            ),
          ],
        ),
      ),
    );
    await tester.pumpAndSettle();

    await tester.tap(find.text('红心单曲'));
    expect(opened.single.id, 'liked-0');
    expect(details, isEmpty);

    final Finder more = find.byWidgetPredicate(
      (Widget widget) => widget is LiteIcon && widget.glyph == LiteGlyph.more,
    );
    await tester.tap(more.first);
    await tester.pumpAndSettle();
    expect(find.text('查看详情'), findsOneWidget);
    expect(find.text('播放'), findsNothing);
    await tester.tap(find.text('查看详情'));
    await tester.pumpAndSettle();
    expect(details.single.id, 'liked-0');
  });

  testWidgets('empty library keeps pull-to-refresh available', (tester) async {
    final _EmptyController controller = _EmptyController();
    final LiteNavigation navigation = LiteNavigation('archive');
    addTearDown(controller.dispose);
    addTearDown(navigation.dispose);
    int refreshes = 0;
    await tester.pumpWidget(
      MaterialApp(
        scrollBehavior: const LiteScrollBehavior(),
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            LitePage(
              'archive',
              LiteTab.archive,
              (_) => LiteLibraryPage(
                controller: controller,
                tabs: const <LiteLibraryTab>[LiteLibraryTab(3, '全部歌曲')],
                onOpenItem: (_) {},
                searchResults: const Center(child: Text('搜索数据')),
              ),
              onRefresh: () async {
                refreshes++;
              },
            ),
          ],
        ),
      ),
    );
    await tester.pumpAndSettle();

    final Finder list = find.byKey(
      const PageStorageKey<String>('lite-library-3'),
    );
    expect(list, findsOneWidget);
    expect(find.byType(LitePullToRefresh), findsOneWidget);
    await tester.drag(list, const Offset(0, 800));
    await tester.pumpAndSettle();
    expect(refreshes, 1);
  });

  testWidgets('remote library shows loading before its empty state', (
    tester,
  ) async {
    final _LoadingRemoteController controller = _LoadingRemoteController();
    final LiteNavigation navigation = LiteNavigation('archive');
    addTearDown(controller.dispose);
    addTearDown(navigation.dispose);
    await tester.pumpWidget(
      MaterialApp(
        scrollBehavior: const LiteScrollBehavior(),
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            LitePage(
              'archive',
              LiteTab.archive,
              (_) => LiteLibraryPage(
                controller: controller,
                tabs: const <LiteLibraryTab>[LiteLibraryTab(1, '喜欢的歌曲')],
                onOpenItem: (_) {},
                searchResults: const Center(child: Text('搜索数据')),
              ),
            ),
          ],
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('正在读取喜欢的歌曲…'), findsOneWidget);
    expect(find.text('暂无喜欢的歌曲'), findsNothing);

    controller.finishLoading();
    await tester.pump();
    expect(find.text('正在读取喜欢的歌曲…'), findsNothing);
    expect(find.text('暂无喜欢的歌曲'), findsOneWidget);
  });
}

class _Controller extends BasicController {
  _Controller() : super(audio: SilentLiteTestAudio());

  @override
  BasicViewState get state => const BasicViewState(
    localCollectionsAvailable: true,
    selectedLane: 3,
    songs: [
      SirenSong(
        id: 'liked-0',
        title: '红心单曲',
        artist: '测试艺人',
        album: '测试专辑',
        albumId: '',
        cover: '',
        sourceUrl: '',
        lyricUrl: '',
        durationMs: 0,
      ),
    ],
    localPlaylists: [BasicLocalPlaylist(id: 'mine', title: '自建内容')],
    albums: [
      SirenAlbum(
        id: 'album',
        name: '普通目录专辑',
        artist: '',
        cover: '',
        songCount: 0,
        songs: [],
      ),
    ],
  );

  @override
  SirenSong? resolveResultSong(Map<String, Object?> row) {
    final String id = '${row['id'] ?? ''}';
    for (final SirenSong song in state.songs) {
      if (song.id == id) return song;
    }
    return null;
  }

  @override
  List<SirenSong> get likedSongs => [
    for (int i = 0; i < 20; i++)
      SirenSong(
        id: 'liked-$i',
        title: i == 0 ? '红心单曲' : '红心单曲 $i',
        artist: i == 0 ? '测试艺人' : '',
        album: i == 0 ? '测试专辑' : '',
        albumId: '',
        cover: '',
        sourceUrl: '',
        lyricUrl: '',
        durationMs: 0,
      ),
  ];
}

class _EmptyController extends BasicController {
  _EmptyController() : super(audio: SilentLiteTestAudio());

  @override
  BasicViewState get state =>
      const BasicViewState(localCollectionsAvailable: true, selectedLane: 3);

  @override
  List<SirenSong> get likedSongs => const <SirenSong>[];
}

class _LoadingRemoteController extends BasicController {
  _LoadingRemoteController() : super(audio: SilentLiteTestAudio());

  BasicViewState _state = const BasicViewState(
    searchRemote: true,
    remoteCollectionsLoading: true,
    selectedLane: 1,
  );

  @override
  BasicViewState get state => _state;

  void finishLoading() {
    _state = _state.copyWith(remoteCollectionsLoading: false);
    notifyListeners();
  }
}
