import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/cli/cli_gateway.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

ProviderDescriptor _descriptor() => ProviderDescriptor.parse(
      jsonDecode(File('MusicBridge/lite/descriptors/cli.json').readAsStringSync())
          as Map<String, Object?>,
    );

void main() {
  test('cli is a terminal-only agent connector', () async {
    final CliCompatGateway gateway = CliCompatGateway(descriptor: _descriptor());
    expect(gateway.providerId, 'cli');
    expect(gateway.loginMethods, isEmpty);

    final ProviderAccount account = await gateway.account();
    expect(account.loggedIn, isFalse);
  });

  test('all music and graphical login paths fail honestly', () {
    final CliCompatGateway gateway = CliCompatGateway(descriptor: _descriptor());
    expect(
      () => gateway.beginLogin('qr'),
      throwsA(isA<ProviderUnavailableError>()),
    );
    expect(
      () => gateway.pollLogin('t1'),
      throwsA(isA<ProviderUnavailableError>()),
    );
    expect(
      () => gateway.logout(),
      throwsA(isA<ProviderUnavailableError>()),
    );
    expect(
      () => gateway.playback(trackId: 'x'),
      throwsA(isA<ProviderUnavailableError>()),
    );
    expect(
      () => gateway.search(query: 'x', kind: ProviderSearchKind.song, start: 0),
      throwsA(isA<ProviderUnavailableError>()),
    );
  });
}
