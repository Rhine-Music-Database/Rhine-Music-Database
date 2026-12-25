import 'dart:async';

import 'package:material_ui/material_ui.dart';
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
    tester.view.physicalSize = const Size(393, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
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
    bool statusBarTapped = false;
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: LiteSettingsPage(
            controller: controller,
            descriptor: null,
            settings: settings,
            onPlugins: () {},
            onAccount: () {},
            onAudioSettings: () {},
            onStatusBarLyrics: () => statusBarTapped = true,
            modeControl: null,
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.byType(LiteSurfaceCard), findsOneWidget);
    expect(find.byType(LiteSettingRow), findsNWidgets(7));
    expect(find.byType(Card), findsNothing);
    expect(find.byType(ListTile), findsNothing);
    expect(find.byType(Switch), findsNothing);
    expect(find.byType(Icon), findsNothing);
    expect(find.text('ACCESS / 音乐平台'), findsOneWidget);
    expect(find.text('终端偏好'), findsOneWidget);
    expect(find.text('高级音频设置'), findsOneWidget);
    expect(find.text('状态栏歌词'), findsOneWidget);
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

    final Finder statusRow = find.byKey(
      const ValueKey<String>('lite-setting-status-bar-lyrics'),
    );
    await tester.ensureVisible(statusRow);
    await tester.pumpAndSettle();
    await tester.tap(statusRow.hitTestable());
    await tester.pumpAndSettle();
    expect(statusBarTapped, isTrue);
  });

  testWidgets('theme toggle keeps row structure during save (busy 窗口不闪变)', (
    tester,
  ) async {
    final BasicController controller = BasicController(
      audio: SilentLiteTestAudio(),
    );
    addTearDown(controller.dispose);
    final _GatedSettingsPort port = _GatedSettingsPort();
    final LiteSettingsController settings = LiteSettingsController(
      port: port,
      controller: controller,
    );
    addTearDown(settings.dispose);
    await settings.load();
    expect(controller.dark, isFalse);

    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: Scaffold(
          body: LiteSettingsPage(
            controller: controller,
            descriptor: null,
            settings: settings,
            onPlugins: () {},
            onAudioSettings: () {},
            onAccount: () {},
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.text('亮色'), findsOneWidget);

    // 挂住写盘：点击后停在 busy 窗口里做断言。
    final Completer<void> gate = Completer<void>();
    port.gate = gate;
    await tester.tap(find.text('界面配色').hitTestable());
    await tester.pump();

    // busy 窗口里行结构必须原样：onTap 仍在（尾件值盒子、标题色都不闪变）。
    // 旧实现 busy 时把 onTap 翻 null，LiteSettingRow 尾件从「值盒子+箭头」
    // 整个换成纯文本，列表闪烁位移。
    final InkWell row = tester.widget<InkWell>(
      find
          .ancestor(of: find.text('界面配色'), matching: find.byType(InkWell))
          .first,
    );
    expect(row.onTap, isNotNull, reason: 'busy 窗口不得拆行结构');

    gate.complete();
    await tester.pumpAndSettle();
    expect(controller.dark, isTrue);
    expect(find.text('暗色'), findsOneWidget);
  });
}

/// 写盘可挂起的内存端口：把保存卡在 busy 窗口里做断言。
class _GatedSettingsPort extends MemoryBasicSettingsPort {
  _GatedSettingsPort();

  Completer<void>? gate;

  @override
  Future<bool> write(String key, String value) async {
    final Completer<void>? held = gate;
    if (held != null) {
      await held.future;
    }
    return super.write(key, value);
  }
}
