import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/ncm/ncm_cli_models.dart';
import 'package:rhine_music_database/ncm/ncm_cli_port.dart';
import 'package:rhine_music_database/ncm/ncm_gateway.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

class _FakePort implements NcmCliPort {
  _FakePort();

  NcmCliStatus current = const NcmCliStatus(version: '0.1.7', runtimeReady: true);
  String lastToken = '';
  NcmLoginTicket ticket = const NcmLoginTicket(token: 't1', qrText: 'https://163cn.tv/example');
  NcmLoginPoll poll = const NcmLoginPoll(status: 'waiting');
  final List<String> configured = <String>[];
  final List<String> canceled = <String>[];
  final List<String> loggedOut = <String>[];

  @override
  @override
  Future<NcmCliStatus> status() async => current;

  @override
  Future<void> configure({required String appId, required String privateKey}) async {
    configured.add('$appId:$privateKey');
    current = const NcmCliStatus(version: '0.1.7', runtimeReady: true, configured: true);
  }

  @override
  Future<NcmLoginTicket> beginLogin() async => ticket;

  @override
  Future<NcmLoginPoll> pollLogin(String token) async => poll;

  @override
  Future<void> cancelLogin() async {
    lastToken = ticket.token;
    canceled.add(ticket.token);
  }

  @override
  Future<void> logout() async {
    loggedOut.add('logout');
    current = const NcmCliStatus(version: '0.1.7', runtimeReady: true, configured: true);
  }

  @override
  Future<NcmPlaybackSource> playback(String encryptedId, {String quality = ''}) async =>
      const NcmPlaybackSource(url: 'https://example.invalid/audio.mp3');

  @override
  Future<void> reportPlaybackState(NcmPlaybackState state) async {}

  @override
  Future<String> console(String command) async => '{"text":"ok: $command"}';
}

ProviderDescriptor _descriptor() => ProviderDescriptor.parse(
      jsonDecode(File('MusicBridge/lite/descriptors/ncm.json').readAsStringSync())
          as Map<String, Object?>,
    );

void main() {
  test('exposes account and qr login through the compat layer', () async {
    final _FakePort port = _FakePort();
    final NcmCompatGateway gateway = NcmCompatGateway(descriptor: _descriptor(), port: port);
    expect(gateway.providerId, 'ncm');
    expect(gateway.loginMethods.single.id, 'qr');

    final ProviderAccount account = await gateway.account();
    expect(account.loggedIn, isFalse);

    final ProviderLoginSession session = await gateway.beginLogin('qr');
    expect(session.qrText, 'https://163cn.tv/example');
    expect(session.pollIntervalMs, 2000);

    expect(
      () => gateway.beginLogin('sms'),
      throwsA(isA<ProviderUnavailableError>()),
    );
    await gateway.cancelLogin();
    expect(port.canceled, <String>['t1']);
  });

  test('reports confirmed login and logout', () async {
    final _FakePort port = _FakePort();
    final NcmCompatGateway gateway = NcmCompatGateway(descriptor: _descriptor(), port: port);
    port.poll = const NcmLoginPoll(
      status: 'confirmed',
      accountId: '123',
      nickname: '示例用户',
    );
    final ProviderLoginPoll poll = await gateway.pollLogin('t1');
    expect(poll.status, 'confirmed');
    expect(poll.nickname, '示例用户');

    port.current = const NcmCliStatus(
      version: '0.1.7',
      runtimeReady: true,
      configured: true,
      loggedIn: true,
      accountId: '123',
      nickname: '示例用户',
    );
    final ProviderAccount account = await gateway.account();
    expect(account.loggedIn, isTrue);
    expect(account.nickname, '示例用户');
    await gateway.logout();
    expect(port.loggedOut, <String>['logout']);
  });

  test('honest failures for unimplemented data paths', () async {
    final _FakePort port = _FakePort();
    final NcmCompatGateway gateway = NcmCompatGateway(descriptor: _descriptor(), port: port);
    expect(
      () => gateway.search(query: 'x', kind: ProviderSearchKind.song, start: 0),
      throwsA(isA<ProviderUnavailableError>()),
    );
    final String playback = await gateway.playback(trackId: 'x');
    expect(playback, 'https://example.invalid/audio.mp3');
  });
}
