import 'dart:async';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

import '../lite_test_audio.dart';

void main() {
  test(
    'remote liked songs and albums paginate past the transport page',
    () async {
      final _PagingGateway gateway = _PagingGateway();
      final BasicController controller = BasicController(
        audio: SilentLiteTestAudio(),
      );
      addTearDown(controller.dispose);
      controller.attachRemoteSearch(
        gateway,
        providerId: gateway.providerId,
        providerName: '分页测试',
      );

      await controller.refreshServerLiked(uid: 'listener');
      expect(controller.serverLikedSongs, hasLength(100));
      expect(controller.serverLikedHasMore, isTrue);
      await controller.loadMoreServerLiked();
      await controller.loadMoreServerLiked();
      expect(controller.serverLikedSongs, hasLength(250));
      expect(controller.serverLikedHasMore, isFalse);
      expect(gateway.songRequests, <int>[100, 100, 50]);

      await controller.refreshServerAlbums();
      expect(controller.serverAlbums, hasLength(100));
      expect(controller.serverAlbumsHasMore, isTrue);
      await controller.loadMoreServerAlbums();
      await controller.loadMoreServerAlbums();
      expect(controller.serverAlbums, hasLength(230));
      expect(controller.serverAlbumsHasMore, isFalse);
      expect(gateway.albumOffsets, <int>[0, 100, 200]);
    },
  );

  test(
    'remote search continues until the provider reports the last page',
    () async {
      final _PagingGateway gateway = _PagingGateway();
      final BasicController controller = BasicController(
        audio: SilentLiteTestAudio(),
      );
      addTearDown(controller.dispose);
      controller.attachRemoteSearch(
        gateway,
        providerId: gateway.providerId,
        providerName: '分页测试',
      );

      unawaited(controller.setQuery('全部'));
      await pumpEventQueue();
      expect(controller.state.searchRows, hasLength(30));
      expect(controller.remoteSearchHasMore, isTrue);
      await controller.loadMoreRemoteSearch();
      expect(controller.state.searchRows, hasLength(40));
      expect(controller.remoteSearchHasMore, isFalse);
      expect(gateway.searchStarts, <int>[0, 30]);
    },
  );

  test(
    'an in-flight refresh blocks pagination against the old cursor',
    () async {
      final _RefreshRaceGateway gateway = _RefreshRaceGateway();
      final BasicController controller = BasicController(
        audio: SilentLiteTestAudio(),
      );
      addTearDown(controller.dispose);
      controller.attachRemoteSearch(
        gateway,
        providerId: gateway.providerId,
        providerName: '刷新竞态测试',
      );

      await controller.refreshServerLiked(uid: 'listener');
      expect(controller.serverLikedSongs, hasLength(100));
      expect(gateway.songRequests, <int>[100]);

      final Future<void> refreshed = controller.refreshServerLiked(
        uid: 'listener',
      );
      await pumpEventQueue();
      await controller.loadMoreServerLiked();
      expect(gateway.songRequests, <int>[100]);

      gateway.refreshIds.complete(<String>[
        for (int index = 0; index < 120; index++) 'refresh-$index',
      ]);
      await refreshed;
      expect(controller.serverLikedSongs, hasLength(100));
      expect(controller.serverLikedHasMore, isTrue);
      expect(gateway.songRequests, <int>[100, 100]);
    },
  );
}

class _PagingGateway implements ProviderGateway {
  final List<int> songRequests = <int>[];
  final List<int> albumOffsets = <int>[];
  final List<int> searchStarts = <int>[];

  @override
  String get providerId => 'paging';

  @override
  bool operation(String key, {bool fallback = false}) =>
      key == 'likedAlbums' || key == 'likedIDs' || key == 'songs';

  @override
  Future<List<String>> likedTrackIds({String uid = ''}) async => <String>[
    for (int index = 0; index < 250; index++) 'liked-$index',
  ];

  @override
  Future<List<Map<String, Object?>>> songsByIds(List<String> ids) async {
    songRequests.add(ids.length);
    return <Map<String, Object?>>[
      for (final String id in ids)
        <String, Object?>{
          'id': id,
          'title': '歌曲 $id',
          'artist': '艺人',
          'album': '专辑',
          'cover': 'https://example.test/$id.jpg',
        },
    ];
  }

  @override
  Future<List<Map<String, Object?>>> likedAlbums({
    String uid = '',
    int offset = 0,
    int limit = 60,
  }) async {
    albumOffsets.add(offset);
    final int count = (230 - offset).clamp(0, 100);
    return <Map<String, Object?>>[
      for (int index = offset; index < offset + count; index++)
        <String, Object?>{
          'kind': 'album',
          'id': 'album-$index',
          'title': '专辑 $index',
          'artist': '艺人',
          'cover': 'https://example.test/album-$index.jpg',
        },
    ];
  }

  @override
  Future<List<Map<String, Object?>>> search({
    required String query,
    required ProviderSearchKind kind,
    required int start,
  }) async {
    searchStarts.add(start);
    if (start == 0) {
      return <Map<String, Object?>>[
        for (int index = 0; index < 30; index++)
          <String, Object?>{
            'kind': 'song',
            'id': 'search-$index',
            'title': '结果 $index',
          },
      ];
    }
    return <Map<String, Object?>>[
      for (int index = 30; index < 40; index++)
        <String, Object?>{
          'kind': 'song',
          'id': 'search-$index',
          'title': '结果 $index',
        },
    ];
  }

  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}

class _RefreshRaceGateway implements ProviderGateway {
  final List<int> songRequests = <int>[];
  final Completer<List<String>> refreshIds = Completer<List<String>>();
  int _likedIdCalls = 0;

  @override
  String get providerId => 'refresh-race';

  @override
  bool operation(String key, {bool fallback = false}) =>
      key == 'likedIDs' || key == 'songs';

  @override
  Future<List<String>> likedTrackIds({String uid = ''}) {
    if (_likedIdCalls++ == 0) {
      return Future<List<String>>.value(<String>[
        for (int index = 0; index < 250; index++) 'initial-$index',
      ]);
    }
    return refreshIds.future;
  }

  @override
  Future<List<Map<String, Object?>>> songsByIds(List<String> ids) async {
    songRequests.add(ids.length);
    return <Map<String, Object?>>[
      for (final String id in ids) <String, Object?>{'id': id, 'title': id},
    ];
  }

  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}
