import 'package:material_ui/material_ui.dart';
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

  testWidgets('renders ANSI QR blocks as a fitted QR matrix', (tester) async {
    const String white = '\x1B[47m  \x1B[0m';
    const String black = '\x1B[40m  \x1B[0m';
    final List<String> qrLines = <String>[
      for (int row = 0; row < 10; row += 1)
        <String>[
          for (int column = 0; column < 10; column += 1)
            row == 0 || row == 9 || column == 0 || column == 9
                ? white
                : (row + column).isEven
                ? black
                : white,
        ].join(),
    ];
    final String output = '请扫码登录：\n${qrLines.join('\n')}\n等待扫码中...\n';
    final FakeCliPort port = FakeCliPort(
      chunks: <CliTerminalChunk>[
        CliTerminalChunk(
          output: output,
          offset: output.length,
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

    await tester.enterText(
      find.widgetWithText(TextField, '输入命令'),
      'ncm-cli login',
    );
    await tester.tap(find.text('执行'));
    for (int index = 0; index < 4; index += 1) {
      await tester.pump(const Duration(milliseconds: 120));
    }
    await tester.pumpAndSettle();

    final Finder qr = find.byKey(const ValueKey<String>('cli-terminal-qr'));
    expect(qr, findsOneWidget);
    expect(tester.widget<CustomPaint>(qr).painter, isNotNull);
    expect(find.textContaining('等待扫码中'), findsOneWidget);
    expect(find.textContaining('\x1B[47m'), findsNothing);
  });
}
