import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/ncm/lite_ncm_terminal_page.dart';

import 'fake_ncm_port.dart';

void main() {
  testWidgets('sends commands to the current ncm service and shows output', (
    tester,
  ) async {
    final FakeNcmPort port = FakeNcmPort()
      ..consoleHandler = (String command) => '{"ok":true,"command":"$command"}';
    await tester.pumpWidget(
      MaterialApp(
        home: LiteNcmTerminalPage(
          target: NcmConsoleTarget(port: port, title: 'ncm-cli 控制台'),
        ),
      ),
    );
    expect(find.textContaining('当前服务'), findsOneWidget);

    await tester.enterText(find.widgetWithText(TextField, '输入 ncm-cli 命令'), 'state');
    await tester.tap(find.text('执行'));
    await tester.pump();
    expect(port.consoleCalls, <String>['state']);
    expect(find.text('> state'), findsOneWidget);
    expect(find.text('{"ok":true,"command":"state"}'), findsOneWidget);

    await tester.tap(find.text('状态'));
    await tester.pump();
    expect(port.consoleCalls, <String>['state', 'state']);
  });
}
