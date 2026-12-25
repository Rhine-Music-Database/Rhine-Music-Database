import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/pages/lite_library_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';

import '../lite_test_audio.dart';

void main() {
  testWidgets('single tap only selects, double tap also requests scroll top', (
    tester,
  ) async {
    final List<Object> selected = <Object>[];
    final List<Object> doubleTapped = <Object>[];
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Scaffold(
          body: LiteSegmentedTabs(
            items: const <LiteTabItem>[
              LiteTabItem('甲', 'a'),
              LiteTabItem('乙', 'b'),
            ],
            selected: 'a',
            onSelected: selected.add,
            onDoubleTap: doubleTapped.add,
          ),
        ),
      ),
    );

    await tester.tap(find.text('乙'));
    await tester.pump(const Duration(milliseconds: 400));
    expect(selected, <Object>['b']);
    expect(doubleTapped, isEmpty);

    await tester.tap(find.text('甲'));
    await tester.pump(const Duration(milliseconds: 40));
    await tester.tap(find.text('甲'));
    await tester.pump(const Duration(milliseconds: 40));
    expect(selected, <Object>['b', 'a', 'a']);
    expect(doubleTapped, <Object>['a']);
  });

  testWidgets('double tap on the tab returns its lane list to the top', (
    tester,
  ) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    await tester.binding.setSurfaceSize(const Size(393, 650));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        scrollBehavior: const LiteScrollBehavior(),
        home: Scaffold(
          body: LiteLibraryPage(
            controller: controller,
            tabs: const <LiteLibraryTab>[
              LiteLibraryTab(1, '喜欢的歌曲'),
              LiteLibraryTab(3, '全部歌曲'),
            ],
            onOpenItem: (_) {},
            searchResults: const Center(child: Text('搜索数据')),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    final Finder list = find.byKey(
      const PageStorageKey<String>('lite-library-1'),
    );
    expect(list, findsOneWidget);
    final Finder scrollable = find.descendant(
      of: list,
      matching: find.byType(Scrollable),
    );
    await tester.drag(list, const Offset(0, -320));
    await tester.pumpAndSettle();
    final ScrollableState state = tester.state<ScrollableState>(scrollable);
    expect(state.position.pixels, greaterThan(0));

    final Finder tab = find.descendant(
      of: find.byType(LiteSegmentedTabs),
      matching: find.text('红心歌曲'),
    );
    await tester.tap(tab);
    await tester.pump(const Duration(milliseconds: 40));
    await tester.tap(tab);
    await tester.pumpAndSettle();
    expect(state.position.pixels, 0);
  });

  testWidgets('translucent cells drop fills and keep the selected amber', (
    tester,
  ) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Scaffold(
          body: LiteSegmentedTabs(
            items: const <LiteTabItem>[
              LiteTabItem('甲', 'a'),
              LiteTabItem('乙', 'b'),
            ],
            selected: 'a',
            onSelected: (_) {},
            translucent: true,
          ),
        ),
      ),
    );

    // [frost] 亚克力模式：底色交给 LiteFrostedPanel，格子只留分隔线与选中下划线。
    for (final Container container in tester.widgetList<Container>(
      find.descendant(
        of: find.byType(LiteSegmentedTabs),
        matching: find.byType(Container),
      ),
    )) {
      final BoxDecoration decoration = container.decoration! as BoxDecoration;
      expect(decoration.color, Colors.transparent);
    }
    final Container selected = tester.firstWidget<Container>(
      find.descendant(
        of: find.byType(LiteSegmentedTabs),
        matching: find.byType(Container),
      ),
    );
    expect(
      (selected.decoration! as BoxDecoration).border!.bottom.color,
      LitePalette.amber,
    );
  });
}

class _Controller extends BasicController {
  _Controller() : super(audio: SilentLiteTestAudio());

  @override
  BasicViewState get state => BasicViewState(
    localCollectionsAvailable: true,
    selectedLane: 1,
    songs: <SirenSong>[
      for (int i = 0; i < 20; i++)
        SirenSong(
          id: 'liked-$i',
          title: '红心单曲 $i',
          artist: '测试艺人',
          album: '测试专辑',
          albumId: '',
          cover: '',
          sourceUrl: '',
          lyricUrl: '',
          durationMs: 0,
        ),
    ],
  );
}
