import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/cli/cli_models.dart';
import 'package:rhine_music_database/cli/cli_port.dart';
import 'package:rhine_music_database/cli/lite_cli_terminal_page.dart';

import 'fake_cli_port.dart';

void main() {
  testWidgets('provides only an environment terminal without quick commands', (
    tester,
  ) async {
    final FakeCliPort port = FakeCliPort(
      chunks: <CliTerminalChunk>[
        const CliTerminalChunk(output: 'added 1 package\n', offset: 17),
        const CliTerminalChunk(
          output: 'done\n',
          offset: 22,
          done: true,
          exitCode: 0,
          cwd: '/env',
        ),
      ],
    );
    await tester.pumpWidget(
      MaterialApp(
        home: LiteCliTerminalPage(
          target: CliConsoleTarget(port: port, title: 'CLI Agent 终端'),
        ),
      ),
    );

    expect(find.textContaining('Rhine Agent 终端环境'), findsOneWidget);
    expect(find.byType(SelectionArea), findsOneWidget);
    expect(find.text('复制'), findsOneWidget);
    for (final String label in <String>['状态', '暂停', '继续', '下一首', '停止']) {
      expect(find.text(label), findsNothing);
    }

    await tester.enterText(
      find.widgetWithText(TextField, '输入命令'),
      'npm install -g demo-cli',
    );
    await tester.tap(find.text('执行'));
    await tester.pump();
    expect(port.startedCommands, <String>['npm install -g demo-cli']);
    expect(find.textContaining('> npm install -g demo-cli'), findsOneWidget);

    for (int index = 0; index < 6; index += 1) {
      await tester.pump(const Duration(milliseconds: 130));
    }
    await tester.pump();

    final Text output = tester.widget<Text>(
      find.byKey(const ValueKey<String>('cli-terminal-output')),
    );
    final String plain = output.textSpan?.toPlainText() ?? '';
    expect(
      plain,
      contains('> npm install -g demo-cli\nadded 1 package\ndone\n'),
    );
    expect(find.text('执行'), findsOneWidget);
    expect(find.text('中断'), findsNothing);
  });

  testWidgets('shows terminal start errors clearly', (tester) async {
    final FakeCliPort port = FakeCliPort()
      ..startError = const CliException('终端环境不可用');
    await tester.pumpWidget(
      MaterialApp(
        home: LiteCliTerminalPage(
          target: CliConsoleTarget(port: port, title: 'CLI Agent 终端'),
        ),
      ),
    );

    await tester.enterText(
      find.widgetWithText(TextField, '输入命令'),
      'npm --version',
    );
    await tester.tap(find.text('执行'));
    await tester.pump();
    await tester.pump();

    expect(find.textContaining('错误：终端环境不可用'), findsOneWidget);
    expect(find.text('执行'), findsOneWidget);
  });
}
