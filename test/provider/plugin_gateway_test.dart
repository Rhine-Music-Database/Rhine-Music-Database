import 'dart:async';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/provider/plugin_bridge.dart';
import 'package:rhine_music_database/provider/plugin_gateway.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';

void main() {
  test(
    'concurrent discover calls with the same page share one bridge request',
    () async {
      final _Bridge bridge = _Bridge();
      final PluginGateway gateway = PluginGateway(
        descriptor: ProviderDescriptor.parse(<String, Object?>{
          'schemaVersion': 2,
          'id': 'fake',
          'display': <String, Object?>{'name': '测试来源'},
          'capabilities': <String, Object?>{},
        }),
        bridge: bridge,
      );

      final Future<Map<String, Object?>> first = gateway.discover(
        tab: 'playlists',
        start: 0,
      );
      final Future<Map<String, Object?>> second = gateway.discover(
        tab: 'playlists',
        start: 0,
      );
      await Future<void>.delayed(Duration.zero);
      expect(bridge.requests, 1);

      bridge.complete(<String, Object?>{
        'items': <Object?>[
          <String, Object?>{'id': 'one'},
        ],
      });
      final Map<String, Object?> firstResult = await first;
      expect(firstResult['items'], isA<List<Object?>>());
      expect(await second, equals(firstResult));

      await gateway.discover(tab: 'playlists', start: 0);
      expect(bridge.requests, 2);
    },
  );
}

class _Bridge extends PluginBridgeClient {
  final Completer<PluginBridgeReply> _reply = Completer<PluginBridgeReply>();
  int requests = 0;

  void complete(Object? value) {
    _reply.complete(PluginBridgeReply(value: value));
  }

  @override
  Future<PluginBridgeReply> request(
    String provider,
    String operation, [
    Object? args = const <Object?>[],
    Map<String, String> cookies = const <String, String>{},
  ]) {
    requests++;
    return _reply.future;
  }
}
