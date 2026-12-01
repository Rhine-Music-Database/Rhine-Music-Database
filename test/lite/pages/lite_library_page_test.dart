import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/app/lite_shell.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/navigation/lite_navigation.dart';
import 'package:rhine_music_database/lite/pages/lite_library_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';

import '../lite_test_audio.dart';

void main() {
  testWidgets('descriptor lanes, swipe paging and row actions stay aligned', (
    tester,
  ) async {
    final controller = _Controller();
    final navigation = LiteNavigation('library:1');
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
            for (final LiteLibraryTab tab in tabs)
              LitePage(
                'library:${tab.lane}',
                LiteTab.archive,
                (_) => LiteLibraryPage(
                  controller: controller,
                  lane: tab.lane,
                  tabs: tabs,
                  onLaneSelected: (int lane) => navigation.go('library:$lane'),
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
      <String>['喜欢的歌曲', '我的歌单', '全部歌曲', '全部专辑', '搜索结果'],
    );
    expect(find.text('测试艺人 - 测试专辑'), findsOneWidget);
    await tester.tap(find.text('红心单曲'));
    expect(opened.single.id, 'liked-0');

    const body = Offset(320, 330);
    await tester.dragFrom(body, const Offset(260, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:1');

    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:2');
    await tester.tap(find.text('自建内容'));
    expect(opened.last.id, 'mine');

    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:3');
    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:4');
    expect(find.text('普通目录专辑'), findsOneWidget);
    await tester.tap(find.text('普通目录专辑'));
    expect(opened.last.kind, 'album');

    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:0');
    expect(find.text('搜索数据'), findsOneWidget);
    await tester.dragFrom(body, const Offset(-280, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:0');

    await tester.dragFrom(const Offset(220, 360), const Offset(0, -220));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'library:0');
    expect(find.byType(GlowingOverscrollIndicator), findsNothing);
    expect(find.byType(StretchingOverscrollIndicator), findsNothing);
  });
}

class _Controller extends BasicController {
  _Controller() : super(audio: SilentLiteTestAudio());

  @override
  BasicViewState get state => const BasicViewState(
    localCollectionsAvailable: true,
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
