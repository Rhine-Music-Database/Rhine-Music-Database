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
    expect(registry.capability('cli', 'account', fallback: false), isTrue);
    expect(registry.capability('cli', 'playback', fallback: false), isTrue);
    expect(registry.capability('cli', 'search', fallback: false), isTrue);
    expect(registry.capability('cli', 'likedSongs', fallback: false), isTrue);
    expect(registry.capability('cli', 'userPlaylists', fallback: false), isTrue);
    expect(registry.capability('cli', 'likedAlbums', fallback: false), isTrue);
    expect(registry.capability('cli', 'lyrics', fallback: false), isTrue);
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

  test('cli descriptor keeps generic copy and terminal-only login', () {
    final Map<String, Object?> raw =
        _load('MusicBridge/lite/descriptors/cli.json');
    final ProviderDescriptor descriptor =
        ProviderDescriptor.parse(raw);
    expect(descriptor.loginMethods, isEmpty);
    expect(descriptor.loginPollIntervalMs, 2000);
    expect(descriptor.columns, <String>[
      '搜索结果',
      '红心歌曲',
      '我的歌单',
      '收藏歌单',
      '收藏专辑',
    ]);
    expect(descriptor.operation('search'), isTrue);
    expect(descriptor.operation('likedIDs'), isTrue);
    expect(descriptor.operation('userPlaylists'), isTrue);
    expect(descriptor.operation('likedAlbums'), isTrue);
    expect(descriptor.operation('lyrics'), isTrue);
    expect(descriptor.operation('playback'), isTrue);
    expect(
      (descriptor.capabilities['mutations'] as Map)['likeSong'],
      isTrue,
    );
    final Map<Object?, Object?> management =
        descriptor.capabilities['playlistManagement'] as Map;
    expect(management['createPlaylist'], isTrue);
    expect(management['renamePlaylist'], isTrue);
    expect(management['deletePlaylist'], isFalse);
    expect(management['updatePlaylistTracks'], isTrue);
    expect(descriptor.text('connectorTitle'), contains('Agent 连接器'));
    expect(descriptor.text('runtimeShell'), contains('OpenClaw'));
    expect(descriptor.text('runtimeShell'), contains('MCP 能力桥'));
    expect(jsonEncode(raw).toLowerCase(), isNot(contains('网易云')));
    expect(jsonEncode(raw).toLowerCase(), isNot(contains('ncm')));
  });
}
