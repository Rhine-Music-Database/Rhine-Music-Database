import 'dart:convert';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/ncm/lite_ncm_account_panel.dart';
import 'package:rhine_music_database/ncm/ncm_cli_models.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';

import 'fake_ncm_port.dart';

ProviderDescriptor _descriptor() => ProviderDescriptor.parse(
      jsonDecode(File('MusicBridge/lite/descriptors/ncm.json').readAsStringSync())
          as Map<String, Object?>,
    );

Future<void> _mount(WidgetTester tester, FakeNcmPort port) async {
  final List<String> openedUrls = <String>[];
  await tester.pumpWidget(
    MaterialApp(
      home: Scaffold(
        body: SingleChildScrollView(
          child: LiteNcmAccountPanel(
            descriptor: _descriptor(),
            port: port,
            onOpenUrl: (String url) async {
              openedUrls.add(url);
              return true;
            },
          ),
        ),
      ),
    ),
  );
  await tester.pump();
  openedUrls.clear();
}

void main() {
  testWidgets('shows the runtime shell notice and credential fields first', (
    tester,
  ) async {
    final FakeNcmPort port = FakeNcmPort();
    await _mount(tester, port);
    expect(find.text('仅作为 ncm-cli 运行环境外壳'), findsOneWidget);
    expect(find.textContaining('ncm-cli 执行'), findsOneWidget);
    expect(find.text('appId'), findsOneWidget);
    expect(find.text('privateKey'), findsOneWidget);
    expect(find.text('保存并继续'), findsOneWidget);
    expect(find.text('ncm-cli 终端'), findsOneWidget);
    expect(find.text('开放平台文档'), findsOneWidget);
  });

  testWidgets('saving credentials starts the qr login flow without links', (
    tester,
  ) async {
    final FakeNcmPort port = FakeNcmPort();
    await _mount(tester, port);
    await tester.enterText(find.widgetWithText(TextField, 'appId'), 'example-id');
    await tester.enterText(find.widgetWithText(TextField, 'privateKey'), 'example-key');
    await tester.tap(find.text('保存并继续'));
    await tester.pumpAndSettle();

    expect(port.configureCalls, <String>['example-id:example-key']);
    expect(port.beginLoginCalls, 1);
    expect(find.text('等待扫码…'), findsOneWidget);
    expect(find.text('https://163cn.tv/example'), findsNothing);

    port.poll = const NcmLoginPoll(
      status: 'confirmed',
      accountId: '123',
      nickname: '示例用户',
      message: '登录成功',
    );
    port.current = const NcmCliStatus(
      version: '0.1.7',
      runtimeReady: true,
      configured: true,
      loggedIn: true,
      accountId: '123',
      nickname: '示例用户',
    );
    await tester.pump(const Duration(seconds: 2));
    await tester.pump();

    expect(find.text('示例用户'), findsOneWidget);
    expect(find.text('123'), findsOneWidget);
  });

  testWidgets('doc button opens the pinned open-platform URL', (tester) async {
    final FakeNcmPort port = FakeNcmPort();
    final List<String> openedUrls = <String>[];
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SingleChildScrollView(
            child: LiteNcmAccountPanel(
              descriptor: _descriptor(),
              port: port,
              onOpenUrl: (String url) async {
                openedUrls.add(url);
                return true;
              },
            ),
          ),
        ),
      ),
    );
    await tester.pump();
    await tester.tap(find.text('开放平台文档'));
    await tester.pump();
    expect(openedUrls, <String>[
      'https://developer.music.163.com/st/developer/document?docId=f29d362acaa7459ab6ce050eb4d34e26',
    ]);
  });
}
