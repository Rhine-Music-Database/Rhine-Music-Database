import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_mode_setting.dart';
import 'package:rhine_music_database/core/mode/mode_settings_controller.dart';
import 'package:rhine_music_database/core/mode/mode_store.dart';

class _Store implements ModeStore {
  ModeSelection selection = ModeSelection.full;
  final List<RhineMode> writes = <RhineMode>[];

  @override
  Future<ModeSelection> read() async => selection;

  @override
  Future<void> write(RhineMode mode) async {
    writes.add(mode);
    selection = switch (mode) {
      RhineMode.full => ModeSelection.full,
      RhineMode.lite => ModeSelection.lite,
    };
  }
}

void main() {
  testWidgets('Full setting persists Lite for the next cold launch', (
    WidgetTester tester,
  ) async {
    final _Store store = _Store();
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: BasicModeSetting(
            foreground: Colors.black,
            background: Colors.white,
            store: store,
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('驻派模式'), findsOneWidget);
    await tester.tap(find.widgetWithText(ListTile, '模式切换'));
    await tester.pumpAndSettle();
    await tester.tap(find.widgetWithText(SimpleDialogOption, '行动模式'));
    await tester.pumpAndSettle();

    expect(store.writes, <RhineMode>[RhineMode.lite]);
    expect(store.selection, ModeSelection.lite);
    expect(find.byType(BasicModeSetting), findsOneWidget);
    expect(find.textContaining('下次启动：行动模式'), findsOneWidget);
    expect(find.text(modeRestartHint), findsOneWidget);
  });
}
