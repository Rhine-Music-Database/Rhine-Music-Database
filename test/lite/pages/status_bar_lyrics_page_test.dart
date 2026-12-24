import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/audio/widgets/lite_audio_controls.dart';
import 'package:rhine_music_database/lite/pages/status_bar_lyrics_page.dart';
import 'package:rhine_music_database/lite/status_bar_lyrics/status_bar_lyrics_platform.dart';

void main() {
  testWidgets('uses audio settings UI and bounded display controls', (
    tester,
  ) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    await _pumpPage(tester, port);

    expect(find.byType(LiteAudioGuide), findsNothing);
    expect(find.byType(LiteAudioToggleRow), findsOneWidget);
    expect(find.byType(LiteAudioSliderRow), findsNWidgets(6));
    expect(
      tester
          .widgetList<LiteAudioSliderRow>(find.byType(LiteAudioSliderRow))
          .every((LiteAudioSliderRow row) => row.description.isEmpty),
      isTrue,
    );
    expect(
      find.byKey(const ValueKey<String>('status-bar-lyrics-enabled-toggle')),
      findsOneWidget,
    );
    expect(_enableToggle(tester).value, isFalse);
    expect(find.textContaining('授权'), findsNothing);
    expect(find.textContaining('权限'), findsNothing);
    expect(find.textContaining('显示说明'), findsNothing);
    expect(find.textContaining('拖动'), findsNothing);
    expect(find.textContaining('3 秒'), findsNothing);
    expect(find.textContaining('暂无歌词信息'), findsNothing);
    expect(find.textContaining('左右居中'), findsNothing);
    expect(find.textContaining('屏幕顶部'), findsNothing);
    expect(find.textContaining('屏幕宽度的'), findsNothing);
    expect(find.textContaining('10–36 sp'), findsNothing);
    expect(find.textContaining('0–100%'), findsNothing);
    expect(find.textContaining('完全透明'), findsNothing);
    expect(find.text('0 dp · 居中'), findsOneWidget);
    expect(find.text('0 dp · 顶部'), findsOneWidget);
    expect(find.text('70%'), findsOneWidget);
    expect(find.text('16 sp'), findsOneWidget);
    expect(find.text('#000000'), findsOneWidget);
    expect(find.text('#FFFFFF'), findsOneWidget);
    expect(find.text('文字颜色'), findsOneWidget);
    expect(find.text('文字不透明度'), findsOneWidget);
    expect(find.text('背景遮罩颜色'), findsOneWidget);
    expect(find.text('遮罩不透明度'), findsOneWidget);
    expect(find.text('100%'), findsOneWidget);
    expect(find.text('0%'), findsOneWidget);

    final Slider xSlider = tester.widget<Slider>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-x-slider')),
    );
    final Slider ySlider = tester.widget<Slider>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-y-slider')),
    );
    final Slider widthSlider = tester.widget<Slider>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-width-slider')),
    );
    final Slider fontSlider = tester.widget<Slider>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-font-slider')),
    );
    final Slider textOpacitySlider = tester.widget<Slider>(
      find.byKey(
        const ValueKey<String>('status-bar-lyrics-text-opacity-slider'),
      ),
    );
    final Slider backgroundOpacitySlider = tester.widget<Slider>(
      find.byKey(
        const ValueKey<String>('status-bar-lyrics-background-opacity-slider'),
      ),
    );
    expect(xSlider.min, -100);
    expect(xSlider.max, 100);
    expect(ySlider.min, 0);
    expect(ySlider.max, 80);
    expect(widthSlider.min, 10);
    expect(widthSlider.max, 100);
    expect(fontSlider.min, 10);
    expect(fontSlider.max, 36);
    expect(textOpacitySlider.min, 0);
    expect(textOpacitySlider.max, 100);
    expect(textOpacitySlider.value, 100);
    expect(backgroundOpacitySlider.min, 0);
    expect(backgroundOpacitySlider.max, 100);
    expect(backgroundOpacitySlider.value, 0);
  });

  testWidgets('toggle result and permission failures keep native error text', (
    tester,
  ) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    await _pumpPage(tester, port);
    final Finder toggleFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-enabled-toggle'),
    );

    port.enableError = PlatformException(
      code: 'permission_settings_unavailable',
      message: '无法发起悬浮窗权限申请：ActivityNotFoundException: No Activity found to handle Intent',
      details: <String, Object?>{
        'exception': 'android.content.ActivityNotFoundException',
      },
    );
    await tester.ensureVisible(toggleFinder);
    await tester.tap(toggleFinder);
    await tester.pumpAndSettle();

    expect(
      find.byKey(const ValueKey<String>('status-bar-lyrics-error')),
      findsOneWidget,
    );
    final String firstError = tester
        .widget<Text>(
          find.byKey(const ValueKey<String>('status-bar-lyrics-error-message')),
        )
        .data!;
    expect(
      firstError,
      contains('ActivityNotFoundException: No Activity found to handle Intent'),
    );
    expect(firstError, contains('permission_settings_unavailable'));
    expect(_enableToggle(tester).value, isFalse);

    port.enableError = PlatformException(
      code: 'overlay_permission_denied',
      message: '悬浮窗权限申请未通过：用户返回时仍未授予（Settings.canDrawOverlays=false）',
    );
    await tester.ensureVisible(toggleFinder);
    await tester.tap(toggleFinder);
    await tester.pumpAndSettle();
    final String secondError = tester
        .widget<Text>(
          find.byKey(const ValueKey<String>('status-bar-lyrics-error-message')),
        )
        .data!;
    expect(secondError, contains('用户返回时仍未授予'));
    expect(secondError, isNot(firstError));

    port.enableError = null;
    await tester.ensureVisible(toggleFinder);
    await tester.tap(toggleFinder);
    await tester.pumpAndSettle();
    expect(port.enableCalls, <bool>[true, true, true]);
    expect(_enableToggle(tester).value, isTrue);
    expect(find.textContaining('授权'), findsNothing);
  });

  testWidgets('X/Y/width/font edits commit exact bounded values', (
    tester,
  ) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    await _pumpPage(tester, port);

    final Finder xFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-x-slider'),
    );
    Slider slider = tester.widget<Slider>(xFinder);
    slider.onChanged!(40);
    await tester.pump();
    expect(find.text('+40 dp'), findsOneWidget);
    slider = tester.widget<Slider>(xFinder);
    slider.onChangeEnd!(40);
    await tester.pumpAndSettle();
    expect(port.configUpdates.last['x'], 40.0);

    final Finder yFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-y-slider'),
    );
    slider = tester.widget<Slider>(yFinder);
    slider.onChanged!(60);
    await tester.pump();
    expect(find.text('60 dp'), findsOneWidget);
    slider = tester.widget<Slider>(yFinder);
    slider.onChangeEnd!(60);
    await tester.pumpAndSettle();
    expect(port.configUpdates.last['y'], 60.0);

    slider = tester.widget<Slider>(yFinder);
    slider.onChanged!(999);
    await tester.pump();
    expect(find.text('80 dp'), findsOneWidget);
    slider = tester.widget<Slider>(yFinder);
    slider.onChangeEnd!(999);
    await tester.pumpAndSettle();
    expect(port.configUpdates.last['y'], 80.0);

    final Finder widthFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-width-slider'),
    );
    slider = tester.widget<Slider>(widthFinder);
    slider.onChanged!(10);
    await tester.pump();
    expect(find.text('10%'), findsOneWidget);
    slider = tester.widget<Slider>(widthFinder);
    slider.onChangeEnd!(10);
    await tester.pumpAndSettle();
    expect(port.configUpdates.last['widthPercent'], 10);

    slider = tester.widget<Slider>(widthFinder);
    slider.onChanged!(100);
    await tester.pump();
    expect(tester.widget<Slider>(widthFinder).value, 100);
    slider = tester.widget<Slider>(widthFinder);
    slider.onChangeEnd!(100);
    await tester.pumpAndSettle();
    expect(port.configUpdates.last['widthPercent'], 100);
    expect(port.config.x, 0);

    final Finder fontFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-font-slider'),
    );
    slider = tester.widget<Slider>(fontFinder);
    slider.onChanged!(24);
    await tester.pump();
    expect(find.text('24 sp'), findsOneWidget);
    slider = tester.widget<Slider>(fontFinder);
    slider.onChangeEnd!(24);
    await tester.pumpAndSettle();
    expect(port.configUpdates.last['fontSize'], 24.0);
  });

  testWidgets('native config events update the settings page', (tester) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    await _pumpPage(tester, port);

    port.emit(
      port.config.copyWith(
        enabled: true,
        permissionGranted: true,
        x: -32,
        y: 77,
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('-32 dp'), findsOneWidget);
    expect(find.text('77 dp'), findsOneWidget);
    expect(find.textContaining('授权'), findsNothing);
    expect(find.textContaining('拖动'), findsNothing);
    expect(_enableToggle(tester).value, isTrue);
  });

  testWidgets('text/background colors and opacity controls persist values', (
    tester,
  ) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    await _pumpPage(tester, port);

    final Finder textColorRow = find.byKey(
      const ValueKey<String>('status-bar-lyrics-text-color-row'),
    );
    await tester.ensureVisible(textColorRow);
    await tester.tap(textColorRow);
    await tester.pumpAndSettle();
    expect(find.text('文字颜色'), findsWidgets);
    expect(find.text('0–255'), findsNothing);
    expect(
      tester
          .widgetList<LiteAudioSliderRow>(find.byType(LiteAudioSliderRow))
          .every((LiteAudioSliderRow row) => row.description.isEmpty),
      isTrue,
    );
    Slider channelSlider = tester.widget<Slider>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-color-red-slider')),
    );
    channelSlider.onChanged!(0x12);
    await tester.pump();
    channelSlider = tester.widget<Slider>(
      find.byKey(
        const ValueKey<String>('status-bar-lyrics-color-green-slider'),
      ),
    );
    channelSlider.onChanged!(0x34);
    await tester.pump();
    channelSlider = tester.widget<Slider>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-color-blue-slider')),
    );
    channelSlider.onChanged!(0x56);
    await tester.pump();
    expect(find.text('#123456'), findsOneWidget);
    await tester.tap(find.text('确定'));
    await tester.pumpAndSettle();
    expect(port.config.textColor, 0x123456);
    expect(port.configUpdates.last['textColor'], 0x123456);
    expect(find.text('#123456'), findsOneWidget);

    final Finder backgroundRow = find.byKey(
      const ValueKey<String>('status-bar-lyrics-background-color-row'),
    );
    await tester.ensureVisible(backgroundRow);
    await tester.tap(backgroundRow);
    await tester.pumpAndSettle();
    await tester.tap(
      find.byKey(
        const ValueKey<String>('status-bar-lyrics-color-preset-007AFF'),
      ),
    );
    await tester.pump();
    await tester.tap(find.text('确定'));
    await tester.pumpAndSettle();
    expect(port.config.backgroundColor, 0x007AFF);
    expect(port.configUpdates.last['backgroundColor'], 0x007AFF);
    expect(find.text('#007AFF'), findsOneWidget);

    final Finder textOpacityFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-text-opacity-slider'),
    );
    Slider opacitySlider = tester.widget<Slider>(textOpacityFinder);
    opacitySlider.onChanged!(65);
    await tester.pump();
    expect(find.text('65%'), findsOneWidget);
    opacitySlider = tester.widget<Slider>(textOpacityFinder);
    opacitySlider.onChangeEnd!(65);
    await tester.pumpAndSettle();
    expect(port.config.textOpacityPercent, 65);
    expect(port.configUpdates.last['textOpacityPercent'], 65);

    final Finder backgroundOpacityFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-background-opacity-slider'),
    );
    opacitySlider = tester.widget<Slider>(backgroundOpacityFinder);
    opacitySlider.onChanged!(35);
    await tester.pump();
    expect(find.text('35%'), findsOneWidget);
    opacitySlider = tester.widget<Slider>(backgroundOpacityFinder);
    opacitySlider.onChangeEnd!(35);
    await tester.pumpAndSettle();
    expect(port.config.backgroundOpacityPercent, 35);
    expect(port.configUpdates.last['backgroundOpacityPercent'], 35);
  });

  testWidgets('config write failures revert the draft and show exact error', (
    tester,
  ) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    await _pumpPage(tester, port);

    port.saveError = PlatformException(
      code: 'config_write_failed',
      message: '无法保存状态栏歌词设置（SharedPreferences.commit 未写入）',
      details: <String, Object?>{'preferences': 'rhine_status_bar_lyrics'},
    );
    final Finder widthFinder = find.byKey(
      const ValueKey<String>('status-bar-lyrics-width-slider'),
    );
    Slider slider = tester.widget<Slider>(widthFinder);
    slider.onChanged!(100);
    await tester.pump();
    slider = tester.widget<Slider>(widthFinder);
    slider.onChangeEnd!(100);
    await tester.pumpAndSettle();

    expect(tester.widget<Slider>(widthFinder).value, 70);
    final String error = tester
        .widget<Text>(
          find.byKey(const ValueKey<String>('status-bar-lyrics-error-message')),
        )
        .data!;
    expect(error, contains('SharedPreferences.commit 未写入'));
    expect(error, contains('config_write_failed'));
    expect(error, contains('rhine_status_bar_lyrics'));
  });

  testWidgets('keeps the audio settings layout stable on a compact screen', (
    tester,
  ) async {
    final _MemoryPort port = _MemoryPort(_initialConfig());
    addTearDown(port.dispose);
    tester.view.physicalSize = const Size(360, 720);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: StatusBarLyricsPage(port: port),
      ),
    );
    await tester.pumpAndSettle();
    expect(tester.takeException(), isNull);

    await tester.drag(find.byType(ListView), const Offset(0, -900));
    await tester.pumpAndSettle();
    expect(tester.takeException(), isNull);
  });
}

StatusBarLyricsConfig _initialConfig() => const StatusBarLyricsConfig(
  enabled: false,
  permissionGranted: false,
  x: 0,
  y: 0,
  widthPercent: 70,
  fontSize: 16,
  screenWidth: 400,
  screenHeight: 800,
  overlayWidth: 280,
  overlayHeight: 28,
  maxX: 100,
  maxY: 400,
);

Future<void> _pumpPage(WidgetTester tester, _MemoryPort port) async {
  tester.view.physicalSize = const Size(393, 1650);
  tester.view.devicePixelRatio = 1;
  addTearDown(tester.view.reset);
  await tester.pumpWidget(
    MaterialApp(
      theme: LitePalette.light.theme(Brightness.light),
      home: StatusBarLyricsPage(port: port),
    ),
  );
  await tester.pumpAndSettle();
}

LiteAudioToggleRow _enableToggle(WidgetTester tester) =>
    tester.widget<LiteAudioToggleRow>(
      find.byKey(const ValueKey<String>('status-bar-lyrics-enabled-toggle')),
    );

class _MemoryPort implements StatusBarLyricsPort {
  _MemoryPort(this.config);

  StatusBarLyricsConfig config;
  final StreamController<StatusBarLyricsConfig> _changes =
      StreamController<StatusBarLyricsConfig>.broadcast();
  final List<bool> enableCalls = <bool>[];
  final List<Map<String, Object?>> configUpdates = <Map<String, Object?>>[];
  final List<List<String>> lyricsUpdates = <List<String>>[];
  int openSettingsCalls = 0;
  Object? enableError;
  Object? saveError;

  @override
  Stream<StatusBarLyricsConfig> get configChanges => _changes.stream;

  @override
  Future<StatusBarLyricsConfig> readConfig() async => config;

  @override
  Future<StatusBarLyricsConfig> setEnabled(bool enabled) async {
    enableCalls.add(enabled);
    final Object? error = enableError;
    if (error != null) {
      throw error;
    }
    config = config.copyWith(enabled: enabled, permissionGranted: enabled);
    emit(config);
    return config;
  }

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
  }) async {
    configUpdates.add(<String, Object?>{
      'x': x,
      'y': y,
      'widthPercent': widthPercent,
      'fontSize': fontSize,
      'textColor': textColor,
      'textOpacityPercent': textOpacityPercent,
      'backgroundColor': backgroundColor,
      'backgroundOpacityPercent': backgroundOpacityPercent,
    });
    final Object? error = saveError;
    if (error != null) {
      throw error;
    }
    final int width = widthPercent ?? config.widthPercent;
    final double screenWidth = config.screenWidth;
    final double overlayWidth = screenWidth * width / 100;
    final double maxX = (screenWidth - overlayWidth) / 2;
    final double maxY = math.min(
      config.maxY,
      config.screenHeight * statusBarLyricsMaxYPercent / 100,
    );
    config = config.copyWith(
      x: (x ?? config.x).clamp(-maxX, maxX).toDouble(),
      y: (y ?? config.y).clamp(0, maxY).toDouble(),
      widthPercent: width,
      fontSize: fontSize ?? config.fontSize,
      textColor: textColor ?? config.textColor,
      textOpacityPercent: textOpacityPercent ?? config.textOpacityPercent,
      backgroundColor: backgroundColor ?? config.backgroundColor,
      backgroundOpacityPercent:
          backgroundOpacityPercent ?? config.backgroundOpacityPercent,
      overlayWidth: overlayWidth,
      maxX: maxX,
    );
    return config;
  }

  @override
  Future<void> updateLyrics(
    String primary,
    String translation, {
    required bool playing,
  }) async {
    lyricsUpdates.add(<String>[primary, translation, '$playing']);
  }

  @override
  Future<void> openSettings() async {
    openSettingsCalls++;
  }

  void emit(StatusBarLyricsConfig next) {
    config = next;
    _changes.add(next);
  }

  Future<void> dispose() => _changes.close();
}
