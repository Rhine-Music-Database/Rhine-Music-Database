import 'dart:async';

import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/data/storage/preference_store.dart';
import 'package:rhine_music_database/domain/search/catalog_search.dart';
import 'package:rhine_music_database/lite/app/lite_shell.dart';
import 'package:rhine_music_database/lite/navigation/lite_navigation.dart';
import 'package:rhine_music_database/lite/pages/lite_library_page.dart';
import 'package:rhine_music_database/lite/pages/lite_search_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';
import 'package:rhine_music_database/provider/plugin_gateway.dart'
    show ProviderRequestError;
import 'package:rhine_music_database/provider/provider_gateway.dart';

import '../lite_test_audio.dart';

void main() {
  testWidgets('search category tabs stay fixed while results scroll', (
    tester,
  ) async {
    final _StaticSearchController controller = _StaticSearchController();
    addTearDown(controller.dispose);
    await tester.binding.setSurfaceSize(const Size(393, 650));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: LiteSearchResults(
            controller: controller,
            onOpenResult: (_) {},
            storageId: 'fixed-tabs',
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    final Finder tabs = find.byType(LiteSegmentedTabs).first;
    final Rect fixed = tester.getRect(tabs);
    await tester.drag(find.byType(CustomScrollView), const Offset(0, -900));
    await tester.pumpAndSettle();
    expect(tester.getRect(tabs), fixed);
    expect(find.text('结果 0').hitTestable(), findsNothing);
  });

  testWidgets(
    'IME search stays on search and shares results with the library',
    (tester) async {
      final fixture = await _mount(tester);
      final field = find.byKey(const ValueKey<String>('lite-search-input'));
      expect(find.text('搜索歌曲、歌手、专辑或歌单'), findsOneWidget);
      await tester.enterText(field, '  北极星  ');
      expect(fixture.gateway.requests, isEmpty);
      await tester.testTextInput.receiveAction(TextInputAction.search);
      await tester.pump();
      expect(fixture.navigation.currentId, 'search');
      expect(find.text('检索中…'), findsOneWidget);
      expect(tester.widget<TextField>(field).controller!.text, '北极星');
      expect(fixture.gateway.requests.single.query, '北极星');

      fixture.gateway.requests.single.succeedAs('歌曲甲');
      await tester.pumpAndSettle();
      expect(find.text('检索中…'), findsNothing);
      expect(find.text('歌曲甲').hitTestable(), findsOneWidget);
      await tester.tap(find.text('歌曲甲').hitTestable());
      expect(fixture.opened.single, containsPair('kind', 'song'));

      for (final (label, title, kind) in <(String, String, ProviderSearchKind)>[
        ('歌手', '歌手甲', ProviderSearchKind.artist),
        ('专辑', '专辑甲', ProviderSearchKind.album),
        ('歌单', '歌单甲', ProviderSearchKind.playlist),
      ]) {
        await tester.tap(find.text(label).hitTestable());
        await tester.pump();
        final request = fixture.gateway.requests.last;
        expect(request.query, '北极星');
        expect(request.kind, kind);
        request.succeedAs(title);
        await tester.pumpAndSettle();
        await tester.tap(find.text(title).hitTestable());
        expect(fixture.opened.last, containsPair('kind', kind.id));
      }

      // Result kinds are pages; the final page hands the edge to the group.
      await tester.drag(
        find.byKey(const ValueKey<String>('lite-search-filter-pager')),
        const Offset(260, 0),
      );
      await tester.pump(const Duration(milliseconds: 500));
      expect(fixture.gateway.requests.last.kind, ProviderSearchKind.album);
      fixture.gateway.requests.last.succeedAs('专辑回滑');
      await tester.pumpAndSettle();
      await tester.drag(
        find.byKey(const ValueKey<String>('lite-search-filter-pager')),
        const Offset(-260, 0),
      );
      await tester.pump(const Duration(milliseconds: 500));
      expect(fixture.gateway.requests.last.kind, ProviderSearchKind.playlist);
      fixture.gateway.requests.last.succeedAs('歌单回滑');
      await tester.pumpAndSettle();
      await tester.drag(
        find.byKey(const ValueKey<String>('lite-search-filter-pager')),
        const Offset(-260, 0),
      );
      await tester.pump();
      expect(fixture.nextGroupCalls, 1);
    },
  );

  testWidgets(
    'shows a provider error and empty results, then recalls history',
    (tester) async {
      final fixture = await _mount(tester, previousQuery: '旧关键词');
      final field = find.byKey(const ValueKey<String>('lite-search-input'));
      final submit = find.byTooltip('检索');
      expect(find.text('旧关键词'), findsOneWidget);
      await tester.enterText(field, '失败测试');
      await tester.tap(submit);
      await tester.pump();
      fixture.gateway.requests.single.reply.completeError(
        const ProviderRequestError('测试来源暂时不可用'),
      );
      await tester.pumpAndSettle();
      expect(find.text('测试来源暂时不可用'), findsOneWidget);
      expect(fixture.opened, isEmpty);

      await tester.enterText(field, '空结果');
      await tester.tap(submit);
      await tester.pump();
      fixture.gateway.requests.last.reply.complete(const []);
      await tester.pumpAndSettle();
      expect(find.text('没有匹配的音乐'), findsOneWidget);
      expect(find.text('测试来源暂时不可用'), findsNothing);

      await tester.enterText(field, '   ');
      await tester.tap(submit);
      await tester.pumpAndSettle();
      expect(fixture.gateway.requests, hasLength(2));
      expect(await fixture.history.load(), ['空结果', '失败测试', '旧关键词']);
      await tester.tap(find.text('失败测试'));
      await tester.pump();
      expect(fixture.gateway.requests, hasLength(3));
      expect(fixture.gateway.requests.last.query, '失败测试');
      fixture.gateway.requests.last.succeedAs('重试结果');
      await tester.pumpAndSettle();
      expect(find.text('重试结果'), findsOneWidget);
      expect(await fixture.history.load(), ['失败测试', '空结果', '旧关键词']);
    },
  );

  testWidgets('archive result filters hand the final edge to search', (
    tester,
  ) async {
    await tester.binding.setSurfaceSize(const Size(393, 800));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    final fixture = _Fixture();
    addTearDown(fixture.controller.dispose);
    addTearDown(fixture.navigation.dispose);
    fixture.controller.attachRemoteSearch(
      fixture.gateway,
      providerId: fixture.gateway.providerId,
    );
    final Future<void> query = fixture.controller.setQuery('北极星');
    await tester.pump();
    fixture.gateway.requests.single.succeedAs('歌曲结果');
    await query;
    await fixture.controller.selectLane(0);

    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: LiteLibraryPage(
            controller: fixture.controller,
            tabs: const <LiteLibraryTab>[
              LiteLibraryTab(1, '红心歌曲'),
              LiteLibraryTab(2, '我的歌单'),
              LiteLibraryTab(3, '全部歌曲'),
              LiteLibraryTab(4, '全部专辑'),
              LiteLibraryTab(0, '搜索结果'),
            ],
            onOpenItem: (item) => fixture.opened.add(item.toResult()),
            requestedLane: 0,
            searchResults: LiteSearchResults(
              controller: fixture.controller,
              onOpenResult: fixture.opened.add,
              storageId: 'archive',
              onNext: () => fixture.navigation.go('search'),
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    for (final (kind, title) in <(ProviderSearchKind, String)>[
      (ProviderSearchKind.artist, '歌手结果'),
      (ProviderSearchKind.album, '专辑结果'),
      (ProviderSearchKind.playlist, '歌单结果'),
    ]) {
      await tester.drag(
        find.byKey(const ValueKey<String>('lite-search-filter-pager')),
        const Offset(-260, 0),
      );
      await tester.pump(const Duration(milliseconds: 500));
      expect(fixture.gateway.requests.last.kind, kind);
      fixture.gateway.requests.last.succeedAs(title);
      await tester.pumpAndSettle();
    }

    await tester.drag(
      find.byKey(const ValueKey<String>('lite-search-filter-pager')),
      const Offset(-260, 0),
    );
    await tester.pumpAndSettle();
    expect(fixture.navigation.currentId, 'search');
  });

  testWidgets('only displays the current remote query results', (tester) async {
    final fixture = await _mount(tester);
    final field = find.byKey(const ValueKey<String>('lite-search-input'));
    final submit = find.byTooltip('检索');

    Future<_SearchRequest> search(String query) async {
      await tester.enterText(field, query);
      await tester.tap(submit);
      await tester.pump();
      return fixture.gateway.requests.last;
    }

    (await search('第一批')).succeedAs('旧结果');
    await tester.pumpAndSettle();
    expect(find.text('旧结果').hitTestable(), findsOneWidget);

    final superseded = await search('第二批');
    expect(find.text('检索中…').hitTestable(), findsOneWidget);
    expect(find.text('旧结果').hitTestable(), findsNothing);

    final current = await search('第三批');
    current.succeedAs('当前结果');
    await tester.pumpAndSettle();
    superseded.succeedAs('迟到结果');
    await tester.pumpAndSettle();
    expect(find.text('当前结果').hitTestable(), findsOneWidget);
    expect(find.text('迟到结果').hitTestable(), findsNothing);

    final cleared = await search('第四批');
    await tester.enterText(field, '  ');
    await tester.tap(submit);
    await tester.pumpAndSettle();
    cleared.succeedAs('清空后迟到');
    await tester.pumpAndSettle();
    expect(fixture.gateway.requests, hasLength(4));
    expect(fixture.controller.state.query, isEmpty);
    expect(fixture.controller.state.searchRows, isEmpty);
    expect(find.text('搜索歌曲、歌手、专辑或歌单'), findsOneWidget);
    expect(find.text('清空后迟到'), findsNothing);
    expect(fixture.opened, isEmpty);
  });
}

Future<_Fixture> _mount(WidgetTester tester, {String? previousQuery}) async {
  await tester.binding.setSurfaceSize(const Size(393, 800));
  addTearDown(() => tester.binding.setSurfaceSize(null));
  final fixture = _Fixture();
  addTearDown(fixture.controller.dispose);
  addTearDown(fixture.navigation.dispose);
  fixture.controller.attachRemoteSearch(
    fixture.gateway,
    providerId: fixture.gateway.providerId,
  );
  if (previousQuery != null) {
    await fixture.history.remember(previousQuery);
  }
  await tester.pumpWidget(
    MaterialApp(
      home: LiteShell(
        navigation: fixture.navigation,
        onSwipePageSelected: (LiteTab tab) {
          if (tab == LiteTab.archive) {
            fixture.requestedLane = 0;
            unawaited(fixture.controller.selectLane(0));
          }
        },
        pages: [
          LitePage(
            'archive',
            LiteTab.archive,
            (_) => LiteLibraryPage(
              controller: fixture.controller,
              tabs: const [
                LiteLibraryTab(1, '红心歌曲'),
                LiteLibraryTab(2, '我的歌单'),
                LiteLibraryTab(3, '全部歌曲'),
                LiteLibraryTab(4, '全部专辑'),
                LiteLibraryTab(0, '搜索结果'),
              ],
              onOpenItem: (item) => fixture.opened.add(item.toResult()),
              requestedLane: fixture.requestedLane,
              searchResults: LiteSearchResults(
                controller: fixture.controller,
                onOpenResult: fixture.opened.add,
                storageId: 'archive',
                onNext: () => fixture.navigation.go('search'),
              ),
            ),
          ),
          LitePage(
            'search',
            LiteTab.search,
            (_) => LiteSearchPage(
              controller: fixture.controller,
              history: fixture.history,
              onOpenResult: fixture.opened.add,
              onPreviousGroup: () {
                fixture.requestedLane = 0;
                unawaited(fixture.controller.selectLane(0));
                fixture.navigation.go('archive');
              },
              onNextGroup: () => fixture.nextGroupCalls++,
            ),
          ),
        ],
      ),
    ),
  );
  await tester.pumpAndSettle();
  return fixture;
}

class _Fixture {
  final controller = BasicController(audio: SilentLiteTestAudio());
  final gateway = _SearchGateway();
  final history = CatalogSearchHistory(PreferenceStore(port: _MemoryPort()));
  final navigation = LiteNavigation('search');
  final opened = <Map<String, Object?>>[];
  int requestedLane = 1;
  int nextGroupCalls = 0;
}

class _MemoryPort implements PreferencePort {
  final _values = <String, String>{};

  @override
  Future<String?> read(String key) async => _values[key];

  @override
  Future<void> write(String key, String value) async {
    _values[key] = value;
  }

  @override
  Future<void> remove(String key) async {
    _values.remove(key);
  }
}

class _SearchGateway implements ProviderGateway {
  final requests = <_SearchRequest>[];

  @override
  String get providerId => 'search-test';

  @override
  Future<List<Map<String, Object?>>> search({
    required String query,
    required ProviderSearchKind kind,
    required int start,
  }) {
    final request = _SearchRequest(query, kind);
    requests.add(request);
    return request.reply.future;
  }

  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}

class _SearchRequest {
  _SearchRequest(this.query, this.kind);

  final String query;
  final ProviderSearchKind kind;
  final reply = Completer<List<Map<String, Object?>>>();

  void succeedAs(String title) => reply.complete([
    {'kind': kind.id, 'id': '${kind.id}-result', 'title': title},
  ]);
}

class _StaticSearchController extends BasicController {
  _StaticSearchController() : super(audio: SilentLiteTestAudio());

  @override
  BasicViewState get state => BasicViewState(
    query: '固定标签',
    searchKind: 'song',
    searchRows: <Map<String, Object?>>[
      for (int index = 0; index < 30; index++)
        <String, Object?>{
          'kind': 'song',
          'id': 'static-$index',
          'title': '结果 $index',
        },
    ],
    searchTotal: 30,
    searchStatus: '找到 30 条结果',
  );
}
