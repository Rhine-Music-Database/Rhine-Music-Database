import 'dart:async';

import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_shell.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/navigation/lite_navigation.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_infinity_loader.dart';

void main() {
  testWidgets('pull to refresh exposes one refresh completion', (tester) async {
    int requests = 0;
    Completer<void>? pending;
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Scaffold(
          body: LitePullToRefresh(
            name: 'test',
            onRefresh: () {
              requests++;
              pending = Completer<void>();
              return pending!.future;
            },
            child: ListView(
              physics: const AlwaysScrollableScrollPhysics(),
              children: const <Widget>[SizedBox(height: 300)],
            ),
          ),
        ),
      ),
    );

    final LitePullToRefreshState indicator = tester
        .state<LitePullToRefreshState>(find.byType(LitePullToRefresh));
    unawaited(indicator.show());
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 300));
    await tester.pump();
    expect(requests, 1);
    // 刷新圈就是 ∞ 动画本体（不是 Material 的圈）。
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    pending!.complete();
    await tester.pumpAndSettle();
    expect(requests, 1);
    // 收起后 header 消失。
    expect(find.byType(LiteInfinityLoader), findsNothing);
  });

  testWidgets('shell pull gesture refreshes the active page once', (
    tester,
  ) async {
    int refreshes = 0;
    final navigation = LiteNavigation('archive');
    addTearDown(navigation.dispose);
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: LiteShell(
          navigation: navigation,
          pages: <LitePage>[
            LitePage(
              'archive',
              LiteTab.archive,
              (_) => ListView(
                physics: const AlwaysScrollableScrollPhysics(),
                children: const <Widget>[SizedBox(height: 600)],
              ),
              onRefresh: () async {
                refreshes++;
              },
            ),
            LitePage('search', LiteTab.search, (_) => const Text('搜索')),
            LitePage('discover', LiteTab.discover, (_) => const Text('发现')),
            LitePage('settings', LiteTab.settings, (_) => const Text('设置')),
          ],
        ),
      ),
    );

    await tester.drag(find.byType(ListView), const Offset(0, 320));
    await tester.pumpAndSettle();
    expect(refreshes, 1);
  });
}
