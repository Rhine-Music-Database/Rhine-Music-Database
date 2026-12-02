import 'dart:convert';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_shell.dart';
import 'package:rhine_music_database/lite/navigation/lite_navigation.dart';
import 'package:rhine_music_database/lite/pages/lite_discover_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

void main() {
  testWidgets('production Siren descriptor has no discovery tabs', (
    tester,
  ) async {
    final ProviderDescriptor descriptor = ProviderDescriptor.parse(
      jsonDecode(
        File('MusicBridge/plugins/descriptors/siren.json').readAsStringSync(),
      ) as Map<String, Object?>,
    );
    final _DiscoveryGateway gateway = _DiscoveryGateway(descriptor);
    final LiteNavigation navigation = LiteNavigation('discover');
    await _pump(tester, descriptor, navigation, gateway: gateway);

    expect(find.text('${descriptor.name}不提供发现页'), findsOneWidget);
    expect(find.byKey(_tabsKey), findsNothing);
    expect(gateway.requests, isEmpty);
  });

  testWidgets(
    'tab strip owns drag at both edges and leaves edge labels clear',
    (tester) async {
      final LiteNavigation navigation = LiteNavigation('discover');
      final ProviderDescriptor descriptor = _descriptor(<String, String>{
        'top': '榜单',
        'new': '最近上架的歌曲',
        'playlist': '推荐给你的歌单',
        'artists': '收藏歌手',
        'history': '最近播放历史',
      });
      final _DiscoveryGateway gateway = _DiscoveryGateway(descriptor);
      await _pump(tester, descriptor, navigation, gateway: gateway);

      final Finder tabs = find.byKey(_tabsKey);
      final Finder left = find.byKey(
        const ValueKey<String>('lite-discover-left'),
      );
      final Finder right = find.byKey(
        const ValueKey<String>('lite-discover-right'),
      );
      final Rect strip = tester.getRect(tabs);
      expect(left, findsNothing);
      expect(right, findsOneWidget);
      expect(
        tester.getTopLeft(find.text('榜单')).dx,
        greaterThan(strip.left + 18),
      );
      expect(
        tester.getSize(find.text('榜单')).height,
        tester.getSize(find.text('推荐给你的歌单')).height,
      );

      await tester.drag(tabs, const Offset(200, 0));
      await tester.pumpAndSettle();
      expect(navigation.currentId, 'discover');

      // Drag within the strip even when the drag travels beyond its viewport.
      await tester.dragFrom(strip.center, const Offset(-600, 0));
      await tester.pumpAndSettle();
      expect(navigation.currentId, 'discover');
      expect(left, findsOneWidget);
      expect(right, findsNothing);
      expect(
        tester.getTopRight(find.text('最近播放历史')).dx,
        lessThan(strip.right - 18),
      );

      await tester.tap(find.text('最近播放历史'));
      await tester.pumpAndSettle();
      expect(navigation.currentId, 'discover');
      expect(find.text('还没有播放记录'), findsOneWidget);

      await tester.drag(find.text('还没有播放记录'), const Offset(-180, 0));
      await tester.pumpAndSettle();
      expect(navigation.currentId, 'discover');
      expect(find.text('还没有播放记录'), findsOneWidget);
    },
  );

  testWidgets('content swipe turns one page and preserves list position', (
    tester,
  ) async {
    final LiteNavigation navigation = LiteNavigation('discover');
    final ProviderDescriptor descriptor = _descriptor(<String, String>{
      'top': '榜单',
      'new': '新歌',
    });
    final _DiscoveryGateway gateway = _DiscoveryGateway(descriptor);
    final List<String> opened = <String>[];
    await _pump(
      tester,
      descriptor,
      navigation,
      gateway: gateway,
      opened: opened,
    );

    final Finder tabs = find.byKey(_tabsKey);
    expect(
      find.byKey(const ValueKey<String>('lite-discover-right')),
      findsNothing,
    );
    await tester.drag(tabs, const Offset(-150, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'discover');

    final Finder top = find.byKey(
      const PageStorageKey<String>('discover:fake:top:全部:5'),
    );
    final Rect fixedTabs = tester.getRect(tabs);
    await tester.drag(top, const Offset(0, -1280));
    await tester.pumpAndSettle();
    final double offset = _listOffset(tester, top);
    expect(offset, greaterThan(300));

    await tester.drag(top, const Offset(-215, 0));
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'discover');
    expect(tester.getRect(tabs), fixedTabs);
    await tester.tap(find.text('new-0'));
    expect(opened, <String>['new-0']);

    await tester.drag(
      find.byKey(const PageStorageKey<String>('discover:fake:new:全部:5')),
      const Offset(215, 0),
    );
    await tester.pumpAndSettle();
    expect(navigation.currentId, 'discover');
    expect(tester.getRect(tabs), fixedTabs);
    expect(_listOffset(tester, top), offset);
  });

  testWidgets('short tab strip fills width and filters avoid Material menus', (
    tester,
  ) async {
    final LiteNavigation navigation = LiteNavigation('discover');
    final ProviderDescriptor descriptor = _descriptor(<String, String>{
      'top': '榜单',
      'new': '新歌',
    });
    final _DiscoveryGateway gateway = _DiscoveryGateway(
      descriptor,
      categories: const <String>['全部', '电子'],
      areas: const <String>['全部地区', '华语'],
    );
    await _pump(tester, descriptor, navigation, gateway: gateway);

    final Finder tabs = find.byKey(_tabsKey);
    final Rect strip = tester.getRect(tabs);
    expect(tester.getCenter(find.text('榜单')).dx, greaterThan(strip.left + 40));
    expect(tester.getCenter(find.text('新歌')).dx, lessThan(strip.right - 40));
    expect(find.byType(LiteCardTabCell), findsNWidgets(2));
    expect(
      tester
          .widgetList<LiteCardTabCell>(find.byType(LiteCardTabCell))
          .where((LiteCardTabCell cell) => cell.selected),
      hasLength(1),
    );
    expect(strip.height, 43);
    expect(find.byType(DropdownButton<String>), findsNothing);
    final Finder category = find.byKey(
      const ValueKey<String>('lite-discover-filter-分类'),
    );
    expect(category, findsOneWidget);

    await tester.tap(category);
    await tester.pumpAndSettle();
    expect(find.byType(LiteChoiceBox), findsNWidgets(2));
    await tester.tap(find.text('电子'));
    await tester.pumpAndSettle();
    expect(gateway.requests.last, 'top');
  });

  testWidgets('tab selection keeps the feed subtree out of the pager rebuild', (
    tester,
  ) async {
    final LiteNavigation navigation = LiteNavigation('discover');
    final ProviderDescriptor descriptor = _descriptor(<String, String>{
      'top': '榜单',
      'new': '新歌',
    });
    final _DiscoveryGateway gateway = _DiscoveryGateway(descriptor);
    await _pump(tester, descriptor, navigation, gateway: gateway);

    final Finder topList = find.byKey(
      const PageStorageKey<String>('discover:fake:top:全部:5'),
    );
    expect(topList, findsOneWidget);
    final ScrollableState before = tester.state<ScrollableState>(
      find.descendant(of: topList, matching: find.byType(Scrollable)),
    );
    final PageView pagerBefore = tester.widget<PageView>(
      find.byKey(const ValueKey<String>('lite-discover-pager')),
    );

    await tester.tap(find.text('新歌'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('榜单'));
    await tester.pumpAndSettle();

    final ScrollableState after = tester.state<ScrollableState>(
      find.descendant(of: topList, matching: find.byType(Scrollable)),
    );
    final PageView pagerAfter = tester.widget<PageView>(
      find.byKey(const ValueKey<String>('lite-discover-pager')),
    );
    expect(identical(before, after), isTrue);
    expect(identical(pagerBefore, pagerAfter), isTrue);
  });
}

const ValueKey<String> _tabsKey = ValueKey<String>('lite-discover-tabs');

double _listOffset(WidgetTester tester, Finder list) => tester
    .state<ScrollableState>(
      find.descendant(of: list, matching: find.byType(Scrollable)),
    )
    .position
    .pixels;

Future<void> _pump(
  WidgetTester tester,
  ProviderDescriptor descriptor,
  LiteNavigation navigation, {
  required _DiscoveryGateway gateway,
  List<String>? opened,
}) async {
  await tester.binding.setSurfaceSize(const Size(318, 656));
  addTearDown(() => tester.binding.setSurfaceSize(null));
  await tester.pumpWidget(
    MaterialApp(
      home: LiteShell(
        navigation: navigation,
        pages: <LitePage>[
          LitePage('search', LiteTab.search, (_) => const Text('搜索主页')),
          ...liteDiscoveryPages(
            descriptor: descriptor,
            gateway: gateway,
            loggedIn: false,
            history: const [],
            onOpenHistory: (_) {},
            onOpenResult: (row) => opened?.add('${row['id']}'),
          ),
          LitePage('settings', LiteTab.settings, (_) => const Text('设置主页')),
        ],
      ),
    ),
  );
  await tester.pumpAndSettle();
}

ProviderDescriptor _descriptor(Map<String, String> tabs) =>
    ProviderDescriptor.parse(<String, Object?>{
      'schemaVersion': 2,
      'id': 'fake',
      'display': <String, Object?>{'name': '测试来源'},
      'capabilities': <String, Object?>{},
      'discover': <String, Object?>{
        'enabled': true,
        'tabs': <Object?>[
          for (final MapEntry<String, String> entry in tabs.entries)
            <String, Object?>{'id': entry.key, 'label': entry.value},
        ],
      },
    });

class _DiscoveryGateway extends UnavailableProviderGateway {
  _DiscoveryGateway(
    super.descriptor, {
    this.categories = const <String>[],
    this.areas = const <String>[],
  });

  final List<String> requests = <String>[];
  final List<String> categories;
  final List<String> areas;

  @override
  Future<Map<String, Object?>> discover({
    required String tab,
    int start = 0,
    String category = '',
    String area = '',
  }) async {
    requests.add(tab);
    return <String, Object?>{
      'category': categories,
      'areas': areas,
      'items': <Object?>[
        for (int index = 0; index < 50; index++)
          <String, Object?>{
            'kind': 'song',
            'id': '$tab-$index',
            'title': '$tab-$index',
          },
      ],
      'rawCount': 50,
    };
  }
}
