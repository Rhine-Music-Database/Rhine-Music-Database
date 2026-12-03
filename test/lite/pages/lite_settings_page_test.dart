import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/data/settings/basic_settings_port.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/pages/lite_settings_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';

import '../lite_test_audio.dart';

void main() {
  testWidgets('long read-only setting values stay inside the portrait row', (
    tester,
  ) async {
    await tester.binding.setSurfaceSize(const Size(393, 700));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: const Scaffold(
          body: LiteSettingRow(
            title: '功能',
            value:
                'account · alternativeSource · categories · comments · detail · '
                'discover · likedAlbums · likedSongs · login · lyrics · mv',
          ),
        ),
      ),
    );

    expect(tester.takeException(), isNull);
  });

  test('Lite UI scale is clamped and snapped to 25 percent steps', () async {
    final BasicController controller = BasicController(
      audio: SilentLiteTestAudio(),
    );
    addTearDown(controller.dispose);
    final MemoryBasicSettingsPort port = MemoryBasicSettingsPort();
    final LiteSettingsController settings = LiteSettingsController(
      port: port,
      controller: controller,
    );
    addTearDown(settings.dispose);
    await settings.load();

    expect(settings.uiScale, 1);
    expect(await settings.setUiScale(312), isTrue);
    expect(settings.uiScale, 3);
    expect(await settings.setUiScale(62), isTrue);
    expect(settings.uiScale, .5);
    expect(port.values['${basicSettingsPreferencePrefix}lite-ui-scale'], '50');
    final LiteSettingsController reloaded = LiteSettingsController(
      port: port,
      controller: controller,
    );
    addTearDown(reloaded.dispose);
    await reloaded.load();
    expect(reloaded.uiScale, .5);
  });

  testWidgets('settings use terminal cards, value boxes and drawn icons', (
    tester,
  ) async {
    final BasicController controller = BasicController(
      audio: SilentLiteTestAudio(),
    );
    addTearDown(controller.dispose);
    final MemoryBasicSettingsPort port = MemoryBasicSettingsPort(
      values: <String, String>{
        '${basicSettingsPreferencePrefix}theme': 'dark',
        '${basicSettingsPreferencePrefix}quality': 'lossless',
        '${basicSettingsPreferencePrefix}lite-ui-scale': '100',
      },
      package: const BasicSettingsPackageInfo(
        packageName: 'rhine.music.database',
        versionName: '0.799.825',
        versionCode: 799825,
        debuggable: false,
      ),
    );
    final LiteSettingsController settings = LiteSettingsController(
      port: port,
      controller: controller,
    );
    addTearDown(settings.dispose);
    await settings.load();
    // [frost] 列表顶部让出了品牌顶栏的高度（liteTopBarInset），默认 600 高的
    // 测试面里第 5 行会被懒加载裁掉，换更高的测试面。
    await tester.binding.setSurfaceSize(const Size(800, 900));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: LiteSettingsPage(
            controller: controller,
            descriptor: null,
            settings: settings,
            onAccount: () {},
            onPlugins: () {},
            modeControl: null,
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.byType(LiteSurfaceCard), findsOneWidget);
    expect(find.byType(LiteSettingRow), findsNWidgets(5));
    expect(find.byType(Card), findsNothing);
    expect(find.byType(ListTile), findsNothing);
    expect(find.byType(Switch), findsNothing);
    expect(find.byType(Icon), findsNothing);
    expect(find.text('ACCESS / 音乐平台'), findsOneWidget);
    expect(find.text('终端偏好'), findsOneWidget);
    expect(find.text('0.799.825'), findsOneWidget);
    expect(
      find.descendant(
        of: find.byKey(const ValueKey<String>('lite-setting-update')),
        matching: find.byType(LiteIcon),
      ),
      findsNothing,
    );

    await tester.tap(
      find.byKey(const ValueKey<String>('lite-setting-ui-scale')).hitTestable(),
    );
    await tester.pumpAndSettle();
    await tester.tap(find.text('150%'));
    await tester.pumpAndSettle();
    expect(settings.uiScale, 1.5);
    expect(port.values['${basicSettingsPreferencePrefix}lite-ui-scale'], '150');
  });
}
