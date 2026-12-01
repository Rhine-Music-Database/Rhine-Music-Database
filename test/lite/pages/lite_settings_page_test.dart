import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/data/settings/basic_settings_port.dart';
import 'package:rhine_music_database/lite/pages/lite_settings_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';

import '../lite_test_audio.dart';

void main() {
  testWidgets('settings use terminal cards, value boxes and drawn icons', (
    tester,
  ) async {
    final BasicController controller = BasicController(
      audio: SilentLiteTestAudio(),
    );
    addTearDown(controller.dispose);
    final LiteSettingsController settings = LiteSettingsController(
      port: MemoryBasicSettingsPort(
        values: <String, String>{
          '${basicSettingsPreferencePrefix}theme': 'dark',
          '${basicSettingsPreferencePrefix}quality': 'lossless',
        },
        package: const BasicSettingsPackageInfo(
          packageName: 'rhine.music.database.liteqa',
          versionName: '0.799.825',
          versionCode: 799825,
          debuggable: false,
        ),
      ),
      controller: controller,
    );
    addTearDown(settings.dispose);
    await settings.load();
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
    expect(find.byType(LiteSettingRow), findsNWidgets(4));
    expect(find.byType(Card), findsNothing);
    expect(find.byType(ListTile), findsNothing);
    expect(find.byType(Switch), findsNothing);
    expect(find.byType(Icon), findsNothing);
    expect(find.text('ACCESS / 音乐平台'), findsOneWidget);
    expect(find.text('终端偏好'), findsOneWidget);
    expect(find.text('0.799.825'), findsOneWidget);
  });
}
