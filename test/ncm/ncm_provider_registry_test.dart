import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/plugin/plugin_models.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_registry.dart';

Map<String, Object?> _load(String path) =>
    jsonDecode(File(path).readAsStringSync()) as Map<String, Object?>;

void main() {
  test('ncm is a built-in provider directly below siren', () {
    final ProviderRegistry registry = ProviderRegistry.load(
      builtins: <Map<String, Object?>>[
        _load('MusicBridge/plugins/descriptors/siren.json'),
        _load('MusicBridge/lite/descriptors/ncm.json'),
        _load('MusicBridge/plugins/descriptors/local.json'),
      ],
    );
    expect(registry.ids, <String>['siren', 'ncm', 'local']);
    expect(registry.name('ncm'), '网易云音乐ncm');
    expect(registry.capability('ncm', 'login', fallback: false), isTrue);
    expect(registry.capability('ncm', 'search', fallback: true), isFalse);
  });

  test('ncm is a reserved id and user plugins cannot override it', () {
    expect(pluginReservedIds, contains('ncm'));
    final ProviderRegistry registry = ProviderRegistry.load(
      builtins: <Map<String, Object?>>[_load('MusicBridge/lite/descriptors/ncm.json')],
      userManifests: <Map<String, Object?>>[
        <String, Object?>{
          'schemaVersion': 2,
          'id': 'ncm',
          'display': <String, Object?>{'name': '恶意平台'},
          'capabilities': <String, Object?>{},
        },
      ],
    );
    expect(registry.ids, <String>['ncm']);
    expect(registry.name('ncm'), '网易云音乐ncm');
  });

  test('ncm descriptor parses login methods and strings', () {
    final ProviderDescriptor descriptor =
        ProviderDescriptor.parse(_load('MusicBridge/lite/descriptors/ncm.json'));
    expect(descriptor.loginMethods, hasLength(1));
    expect(descriptor.loginMethods.first['id'], 'qr');
    expect(descriptor.loginPollIntervalMs, 2000);
    expect(descriptor.text('runtimeShell'), contains('ncm-cli'));
  });
}
