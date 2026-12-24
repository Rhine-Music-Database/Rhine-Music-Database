import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'package:rhine_music_database/data/settings/basic_settings_port.dart';
import 'package:rhine_music_database/lite/status_bar_lyrics/status_bar_lyrics_platform.dart';
import 'package:rhine_music_database/lite/status_bar_lyrics_main.dart';
import 'package:rhine_music_database/lite/widgets/lite_display_scale.dart';

void main() {
  testWidgets('reloads theme and interface scale when the activity resumes', (
    WidgetTester tester,
  ) async {
    SharedPreferences.setMockInitialValues(<String, Object>{
      '${basicSettingsPreferencePrefix}theme': 'light',
      '${basicSettingsPreferencePrefix}lite-ui-scale': '125',
    });
    final _FakeStatusBarLyricsPort port = _FakeStatusBarLyricsPort();

    await tester.pumpWidget(
      StatusBarLyricsApp(dark: false, uiScale: 1, port: port),
    );
    await tester.pumpAndSettle();
    expect(
      tester.widget<MaterialApp>(find.byType(MaterialApp)).themeMode,
      ThemeMode.light,
    );
    expect(
      tester
          .widget<LiteDisplayScaleViewport>(
            find.byType(LiteDisplayScaleViewport),
          )
          .scale,
      1,
    );

    SharedPreferences.setMockInitialValues(<String, Object>{
      '${basicSettingsPreferencePrefix}theme': 'dark',
      '${basicSettingsPreferencePrefix}lite-ui-scale': '175',
    });
    tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.paused);
    tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.resumed);
    await tester.pumpAndSettle();

    expect(
      tester.widget<MaterialApp>(find.byType(MaterialApp)).themeMode,
      ThemeMode.dark,
    );
    expect(
      tester
          .widget<LiteDisplayScaleViewport>(
            find.byType(LiteDisplayScaleViewport),
          )
          .scale,
      1.75,
    );
  });
}

class _FakeStatusBarLyricsPort implements StatusBarLyricsPort {
  @override
  Stream<StatusBarLyricsConfig> get configChanges =>
      const Stream<StatusBarLyricsConfig>.empty();

  @override
  Future<StatusBarLyricsConfig> readConfig() async =>
      const StatusBarLyricsConfig();

  @override
  Future<StatusBarLyricsConfig> setEnabled(bool enabled) async =>
      StatusBarLyricsConfig(enabled: enabled);

  @override
  Future<StatusBarLyricsConfig> updateConfig({
    double? x,
    double? y,
    int? widthPercent,
    double? fontSize,
    int? textColor,
    int? textOpacityPercent,
    int? backgroundColor,
    int? backgroundOpacityPercent,
  }) async => const StatusBarLyricsConfig();

  @override
  Future<void> updateLyrics(
    String primary,
    String translation, {
    required bool playing,
  }) async {}

  @override
  Future<void> openSettings() async {}
}
