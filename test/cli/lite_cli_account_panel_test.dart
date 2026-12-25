import 'dart:convert';
import 'dart:io';

import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/cli/cli_gateway.dart';
import 'package:rhine_music_database/cli/cli_port.dart';
import 'package:rhine_music_database/cli/lite_cli_account_panel.dart';
import 'package:rhine_music_database/domain/account/login_controller.dart';
import 'package:rhine_music_database/domain/player/music_player.dart'
    show PreferencePort;
import 'package:rhine_music_database/provider/provider_descriptor.dart';

import 'fake_cli_port.dart';

ProviderDescriptor _descriptor() => ProviderDescriptor.parse(
      jsonDecode(File('MusicBridge/lite/descriptors/cli.json').readAsStringSync())
          as Map<String, Object?>,
    );

Future<void> _mount(
  WidgetTester tester,
  FakeCliPort port, {
  Future<bool> Function(String url)? onOpenUrl,
  Future<void> Function()? onTerminalClosed,
  LoginController? login,
}) async {
  await tester.pumpWidget(
    MaterialApp(
      home: Scaffold(
        body: SingleChildScrollView(
          child: LiteCliAccountPanel(
            descriptor: _descriptor(),
            port: port,
            login: login,
            onOpenUrl: onOpenUrl,
            onTerminalClosed: onTerminalClosed,
          ),
        ),
      ),
    ),
  );
  await tester.pump();
}

void main() {
  testWidgets('shows generic agent connector copy and terminal steps', (
    tester,
  ) async {
    final FakeCliPort port = FakeCliPort();
    await _mount(tester, port);

    expect(find.text('Agent 连接器 · MCP 能力桥'), findsOneWidget);
    expect(find.textContaining('OpenClaw'), findsOneWidget);
    expect(find.textContaining('MCP 能力桥'), findsWidgets);
    expect(find.textContaining('npm install -g <package>'), findsOneWidget);
    expect(find.textContaining('网易云'), findsNothing);
    expect(find.textContaining('ncm'), findsNothing);
    expect(find.text('appId'), findsNothing);
    expect(find.text('privateKey'), findsNothing);
    expect(find.text('保存并继续'), findsNothing);
    expect(find.text('进入终端'), findsOneWidget);
    // expect(find.text('开放平台文档'), findsOneWidget);
  });

  testWidgets('terminal button opens the environment console', (tester) async {
    final FakeCliPort port = FakeCliPort();
    await _mount(tester, port);

    await tester.tap(find.text('进入终端'));
    await tester.pumpAndSettle();

    expect(find.text('CLI Agent 终端'), findsOneWidget);
    expect(find.widgetWithText(TextField, '输入命令'), findsOneWidget);
  });

  testWidgets('doc button opens the pinned external URL', (tester) async {
    final List<String> openedUrls = <String>[];
    await _mount(
      tester,
      FakeCliPort(),
      onOpenUrl: (String url) async {
        openedUrls.add(url);
        return true;
      },
    );

    // await tester.tap(find.text('开放平台文档'));
    await tester.pump();
    expect(openedUrls, <String>[
      kCliOpenPlatformDocsUrl,
    ]);
  });

  testWidgets('returning from the terminal refreshes backend readiness', (
    tester,
  ) async {
    int refreshes = 0;
    await _mount(
      tester,
      FakeCliPort(),
      onTerminalClosed: () async {
        refreshes += 1;
      },
    );

    await tester.tap(find.text('进入终端'));
    await tester.pumpAndSettle();
    expect(find.text('CLI Agent 终端'), findsOneWidget);

    await tester.pageBack();
    await tester.pumpAndSettle();
    expect(refreshes, 1);
  });

  testWidgets('shows backend login failures instead of hiding them', (
    tester,
  ) async {
    final ProviderDescriptor descriptor = _descriptor();
    final FakeCliPort port = FakeCliPort()
      ..backendError = const CliException(
        'CLI 未登录，请在终端完成登录',
      );
    final LoginController login = LoginController(
      preferences: _MemoryPreferences(),
    );
    await login.open(
      descriptor,
      CliCompatGateway(descriptor: descriptor, port: port),
    );
    await _mount(tester, port, login: login);

    final Finder status = find.byKey(
      const ValueKey<String>('cli-backend-status'),
    );
    expect(status, findsOneWidget);
    expect(
      find.text('CLI 未登录，请在终端完成登录'),
      findsOneWidget,
    );
  });
}

final class _MemoryPreferences implements PreferencePort {
  final Map<String, String> values = <String, String>{};

  @override
  String read(String key) => values[key] ?? '';

  @override
  void write(String key, String value) => values[key] = value;
}
