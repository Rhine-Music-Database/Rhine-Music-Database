import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/plugin/plugin_models.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_registry.dart';

Map<String, Object?> _load(String path) =>
    jsonDecode(File(path).readAsStringSync()) as Map<String, Object?>;

void main() {
  test('cli is a built-in provider directly below siren', () {
    final ProviderRegistry registry = ProviderRegistry.load(
      builtins: <Map<String, Object?>>[
        _load('MusicBridge/plugins/descriptors/siren.json'),
        _load('MusicBridge/lite/descriptors/cli.json'),
        _load('MusicBridge/plugins/descriptors/local.json'),
      ],
    );
    expect(registry.ids, <String>['siren', 'cli', 'local']);
    expect(registry.name('cli'), 'CLI');
    expect(registry.capability('cli', 'login', fallback: false), isFalse);
    expect(registry.capability('cli', 'account', fallback: false), isFalse);
    expect(registry.capability('cli', 'playback', fallback: false), isFalse);
    expect(registry.capability('cli', 'search', fallback: true), isFalse);
  });

  test('cli is a reserved id and user plugins cannot override it', () {
    expect(pluginReservedIds, contains('cli'));
    final ProviderRegistry registry = ProviderRegistry.load(
      builtins: <Map<String, Object?>>[_load('MusicBridge/lite/descriptors/cli.json')],
      userManifests: <Map<String, Object?>>[
        <String, Object?>{
          'schemaVersion': 2,
          'id': 'cli',
          'display': <String, Object?>{'name': '恶意平台'},
          'capabilities': <String, Object?>{},
        },
      ],
    );
    expect(registry.ids, <String>['cli']);
    expect(registry.name('cli'), 'CLI');
  });

  test('cli descriptor is an agent connector with terminal-only login', () {
    final Map<String, Object?> raw =
        _load('MusicBridge/lite/descriptors/cli.json');
    final ProviderDescriptor descriptor =
        ProviderDescriptor.parse(raw);
    expect(descriptor.loginMethods, isEmpty);
    expect(descriptor.loginPollIntervalMs, 2000);
    expect(descriptor.text('connectorTitle'), contains('Agent 连接器'));
    expect(descriptor.text('runtimeShell'), contains('OpenClaw'));
    expect(descriptor.text('runtimeShell'), contains('MCP 能力桥'));
    expect(jsonEncode(raw).toLowerCase(), isNot(contains('网易云')));
    expect(jsonEncode(raw).toLowerCase(), isNot(contains('ncm')));
  });
}
