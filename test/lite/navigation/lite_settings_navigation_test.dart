import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_app.dart';
import 'package:rhine_music_database/lite/pages/lite_account_page.dart';
import 'package:rhine_music_database/lite/pages/lite_plugins_page.dart';
import 'package:rhine_music_database/lite/pages/lite_settings_page.dart';
import 'package:rhine_music_database/lite/audio/pages/lite_audio_settings_page.dart';
import 'package:rhine_music_database/plugin/plugin_manager.dart';
import 'package:rhine_music_database/plugin/plugin_models.dart';
import 'package:shared_preferences/shared_preferences.dart';

void main() {
  testWidgets(
    'account and plugins are settings detail pages with system back navigation',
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

      await tester.tap(settingsTab);
      await tester.pumpAndSettle();
      expect(visible(LiteSettingsPage), findsOneWidget);
      expect(visible(LiteAccountPage), findsNothing);
      expect(visible(LitePluginsPage), findsNothing);
      await tester.dragFrom(const Offset(320, 340), const Offset(-280, 0));
      await tester.pumpAndSettle();
      expect(visible(LiteSettingsPage), findsOneWidget);
      expect(visible(LiteAccountPage), findsNothing);
      expect(visible(LitePluginsPage), findsNothing);

      Future<void> tapSettingsRow(String label) async {
        final Finder row = find.text(label);
        await tester.ensureVisible(row);
        await tester.pumpAndSettle();
        await tester.tap(row.hitTestable());
        await tester.pumpAndSettle();
      }

      await tapSettingsRow('我的');
      expect(visible(LiteAccountPage), findsOneWidget);
      expect(
        find.byKey(const ValueKey<String>('lite-detail-back')),
        findsNothing,
      );
      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(visible(LiteAccountPage), findsNothing);
      expect(visible(LiteSettingsPage), findsOneWidget);

      await tapSettingsRow('插件管理');
      expect(visible(LitePluginsPage), findsOneWidget);
      expect(find.text('导航验证插件').hitTestable(), findsOneWidget);

      await tester.tap(find.text('导航验证插件').hitTestable());
      await tester.pumpAndSettle();
      expect(visible(LitePluginDetailPage), findsOneWidget);
      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(visible(LitePluginDetailPage), findsNothing);
      expect(visible(LitePluginsPage), findsOneWidget);

      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(visible(LitePluginsPage), findsNothing);
      expect(visible(LiteSettingsPage), findsOneWidget);

      await tapSettingsRow('高级音频设置');
      expect(visible(LiteAudioSettingsPage), findsOneWidget);
      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(visible(LiteAudioSettingsPage), findsNothing);
      expect(visible(LiteSettingsPage), findsOneWidget);
      // [detail] 全屏化后详情期间底部导航整体隐藏，系统返回键是唯一出口。
      await tapSettingsRow('我的');
      expect(visible(LiteAccountPage), findsOneWidget);
      expect(find.text('ARCHIVE').hitTestable(), findsNothing);
      await tester.binding.handlePopRoute();
      await tester.pumpAndSettle();
      expect(visible(LiteAccountPage), findsNothing);
      expect(visible(LiteSettingsPage), findsOneWidget);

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
