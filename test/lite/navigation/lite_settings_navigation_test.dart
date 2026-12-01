import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_app.dart';
import 'package:rhine_music_database/lite/pages/lite_account_page.dart';
import 'package:rhine_music_database/lite/pages/lite_plugins_page.dart';
import 'package:rhine_music_database/lite/pages/lite_settings_page.dart';
import 'package:rhine_music_database/plugin/plugin_manager.dart';
import 'package:rhine_music_database/plugin/plugin_models.dart';
import 'package:shared_preferences/shared_preferences.dart';

void main() {
  testWidgets(
    'settings, account and plugins are adjacent pages; plugin details return to the list',
    (tester) async {
      SharedPreferences.setMockInitialValues(<String, Object>{});
      tester.view.physicalSize = const Size(393, 760);
      tester.view.devicePixelRatio = 1;
      addTearDown(tester.view.reset);
      final plugins = _Plugins();
      addTearDown(plugins.dispose);
      await tester.pumpWidget(LiteApp(pluginManager: plugins));
      await tester.pumpAndSettle();

      Finder visible(Type type) => find.byType(type).hitTestable();
      final settingsTab = find.widgetWithText(InkWell, '设置').hitTestable();
      Future<void> swipe(double dx) async {
        await tester.dragFrom(const Offset(220, 355), Offset(dx, 0));
        await tester.pumpAndSettle();
      }

      await tester.tap(settingsTab);
      await tester.pumpAndSettle();
      expect(visible(LiteSettingsPage), findsOneWidget);
      await swipe(-300);
      expect(visible(LiteAccountPage), findsOneWidget);
      await swipe(-300);
      expect(visible(LitePluginsPage), findsOneWidget);
      await swipe(-300);
      expect(visible(LitePluginsPage), findsOneWidget);

      await tester.tap(find.text('导航验证插件').hitTestable());
      await tester.pumpAndSettle();
      expect(visible(LitePluginDetailPage), findsOneWidget);
      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(visible(LitePluginDetailPage), findsNothing);
      expect(visible(LitePluginsPage), findsOneWidget);

      await swipe(300);
      expect(visible(LiteAccountPage), findsOneWidget);
      await swipe(300);
      expect(visible(LiteSettingsPage), findsOneWidget);
      await tester.tap(find.text('我的').hitTestable());
      await tester.pumpAndSettle();
      expect(visible(LiteAccountPage), findsOneWidget);
      await tester.tap(settingsTab);
      await tester.pumpAndSettle();
      expect(visible(LiteSettingsPage), findsOneWidget);
      await tester.tap(find.text('插件管理').hitTestable());
      await tester.pumpAndSettle();
      expect(visible(LitePluginsPage), findsOneWidget);

      await tester.pumpWidget(const SizedBox.shrink());
    },
  );
}

class _Plugins extends PluginManager {
  _Plugins() : super(rootResolver: () async => null);

  @override
  List<MarketPluginEntry> get market => const <MarketPluginEntry>[
    MarketPluginEntry(
      id: 'navigation-fixture',
      name: '导航验证插件',
      description: '',
      version: '1.0',
      publisher: '',
      license: '',
      path: '',
      entryFile: '',
      files: [],
      raw: {},
    ),
  ];
}
