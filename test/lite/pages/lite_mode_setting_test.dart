import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/core/mode/mode_settings_controller.dart';
import 'package:rhine_music_database/core/mode/mode_store.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_mode_setting.dart';

class _Store implements ModeStore {
  ModeSelection selection = ModeSelection.lite;
  bool failWrite = false;
  final List<RhineMode> writes = <RhineMode>[];

  @override
  Future<ModeSelection> read() async => selection;

  @override
  Future<void> write(RhineMode mode) async {
    writes.add(mode);
    if (failWrite) throw StateError('write failed');
    selection = switch (mode) {
      RhineMode.full => ModeSelection.full,
      RhineMode.lite => ModeSelection.lite,
    };
  }
}

Future<void> _mount(WidgetTester tester, _Store store) async {
  await tester.pumpWidget(
    MaterialApp(
      home: Scaffold(body: LiteModeSetting(store: store)),
    ),
  );
  await tester.pumpAndSettle();
}

Future<void> _chooseFull(WidgetTester tester) async {
  await tester.tap(find.widgetWithText(LiteSettingRow, '模式切换'));
  await tester.pumpAndSettle();
  await tester.tap(find.text('完全模式（过时）').last);
  await tester.pumpAndSettle();
}

void main() {
  testWidgets('stores the next launch mode and leaves Lite settings active', (
    tester,
  ) async {
    final _Store store = _Store();
    await _mount(tester, store);
    expect(find.text('行动模式'), findsOneWidget);

    await _chooseFull(tester);

    expect(store.writes, <RhineMode>[RhineMode.full]);
    expect(store.selection, ModeSelection.full);
    expect(find.byType(LiteModeSetting), findsOneWidget);
    expect(find.text('完全模式（过时）'), findsOneWidget);
    expect(find.text('完全退出后从桌面图标冷启生效'), findsOneWidget);
    expect(find.text(modeRestartHint), findsOneWidget);
  });

  testWidgets('write failure preserves the choice and shows a retry hint', (
    tester,
  ) async {
    final _Store store = _Store()..failWrite = true;
    await _mount(tester, store);

    await _chooseFull(tester);

    expect(store.writes, <RhineMode>[RhineMode.full]);
    expect(store.selection, ModeSelection.lite);
    expect(find.text('行动模式'), findsOneWidget);
    expect(find.text('未保存模式，请重试。'), findsOneWidget);
    expect(find.text(modeRestartHint), findsNothing);
  });

  testWidgets('invalid mode is not overwritten by the settings UI', (
    tester,
  ) async {
    final _Store store = _Store()..selection = ModeSelection.invalid;
    await _mount(tester, store);
    expect(find.text('无法读取已保存的模式。请重试。'), findsOneWidget);

    await tester.tap(find.widgetWithText(LiteSettingRow, '模式切换'));
    await tester.pumpAndSettle();
    expect(find.text('模式切换'), findsOneWidget);
    expect(store.writes, isEmpty);

    store.selection = ModeSelection.lite;
    await tester.tap(find.widgetWithText(LiteSettingRow, '模式切换'));
    await tester.pumpAndSettle();
    expect(find.text('行动模式'), findsOneWidget);
  });
}
