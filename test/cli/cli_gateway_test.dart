import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/cli/cli_gateway.dart';
import 'package:rhine_music_database/provider/provider_descriptor.dart';
import 'package:rhine_music_database/provider/provider_gateway.dart';

import 'fake_cli_port.dart';
import '../lite/lite_test_audio.dart';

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

  test('missing terminal and graphical login paths fail honestly', () {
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
      throwsA(
        isA<ProviderUnavailableError>().having(
          (ProviderUnavailableError error) => error.message,
          'message',
          'CLI 终端环境不可用',
        ),
      ),
    );
    expect(
      () => gateway.search(query: 'x', kind: ProviderSearchKind.song, start: 0),
      throwsA(isA<ProviderUnavailableError>()),
    );
  });

  test('delegates account and library operations to the CLI backend', () async {
    final FakeCliPort port = FakeCliPort();
    port.backendResponses.addAll(<String, Object?>{
      'account': <String, Object?>{
        'id': 'user-1',
        'nickname': 'Tester',
        'vipLevel': 'vip',
      },
      'search': <String, Object?>{
        'items': <Object?>[
          <String, Object?>{
            'kind': 'song',
            'id': 'song-1',
            'title': 'First',
          },
        ],
      },
      'likedIDs': <String, Object?>{
        'items': <Object?>['song-1', 'song-2'],
      },
      'songs': <String, Object?>{
        'items': <Object?>[
          <String, Object?>{'kind': 'song', 'id': 'song-1'},
        ],
      },
      'userPlaylists': <String, Object?>{
        'items': <Object?>[
          <String, Object?>{
            'kind': 'playlist',
            'id': 'playlist-1',
            'title': 'Owned',
            'creatorID': 'user-1',
          },
        ],
      },
      'likedAlbums': <String, Object?>{
        'items': <Object?>[
          <String, Object?>{'kind': 'album', 'id': 'album-1'},
        ],
      },
      'detail': <String, Object?>{
        'items': <Object?>[
          <String, Object?>{'kind': 'song', 'id': 'song-2'},
        ],
      },
      'lyrics': <String, Object?>{
        'version': 1,
        'timing': 'line',
        'lines': <Object?>[
          <String, Object?>{'startMs': 0, 'text': 'Hello'},
        ],
      },
      'mutate': <String, Object?>{'state': 'subscribed'},
      'playback': <String, Object?>{'url': 'https://audio.test/song-1.mp3'},
    });
    final CliCompatGateway gateway = CliCompatGateway(
      descriptor: _descriptor(),
      port: port,
    );

    final ProviderAccount account = await gateway.account();
    expect(account.id, 'user-1');
    expect(account.nickname, 'Tester');
    expect(account.vipLevel, 'vip');

    final List<Map<String, Object?>> searched = await gateway.search(
      query: 'First',
      kind: ProviderSearchKind.song,
      start: 0,
    );
    expect(searched.single['id'], 'song-1');
    expect(await gateway.likedTrackIds(uid: 'user-1'), <String>[
      'song-1',
      'song-2',
    ]);
    expect((await gateway.songsByIds(<String>['song-1'])).single['id'], 'song-1');
    expect(
      (await gateway.userPlaylists(uid: 'user-1')).single['title'],
      'Owned',
    );
    expect((await gateway.likedAlbums()).single['id'], 'album-1');
    expect(
      (await gateway.detailSongs(<String, Object?>{
        'kind': 'playlist',
        'id': 'playlist-1',
      })).single['id'],
      'song-2',
    );
    expect(
      (await gateway.lyricsByTrack(<String, Object?>{
        'id': 'song-1',
      }))['timing'],
      'line',
    );
    expect(
      await gateway.setTrackLiked(trackId: 'song-1', liked: true),
      isTrue,
    );
    expect(
      (await gateway.mutate('/playlist/create', <String, Object?>{
        'name': 'Mine',
      }))['state'],
      'subscribed',
    );
    expect(
      await gateway.playback(trackId: 'song-1', quality: 'standard'),
      'https://audio.test/song-1.mp3',
    );
    expect(port.backendCalls, containsAllInOrder(<String>[
      'account',
      'search',
      'likedIDs',
      'songs',
      'userPlaylists',
      'likedAlbums',
      'detail',
      'lyrics',
      'mutate',
      'mutate',
      'playback',
    ]));
  });

  test('playback failures retain the backend reason and reject invalid urls', () async {
    final FakeCliPort port = FakeCliPort();
    final CliCompatGateway gateway = CliCompatGateway(
      descriptor: _descriptor(),
      port: port,
    );

    port.backendResponses['playback'] = <String, Object?>{
      'message': '当前曲目暂无可用音源',
    };
    await expectLater(
      gateway.playback(trackId: 'song-1'),
      throwsA(
        isA<ProviderUnavailableError>().having(
          (ProviderUnavailableError error) => error.message,
          'message',
          'CLI 播放未返回有效地址：当前曲目暂无可用音源',
        ),
      ),
    );

    port.backendResponses['playback'] = 'file:///restricted/audio.mp3';
    await expectLater(
      gateway.playback(trackId: 'song-1'),
      throwsA(
        isA<ProviderUnavailableError>().having(
          (ProviderUnavailableError error) => error.message,
          'message',
          'CLI 播放未返回有效地址：后端返回的内容不是 HTTP(S) 媒体链接',
        ),
      ),
    );

    port.backendResponses['playback'] = const <String, Object?>{};
    await expectLater(
      gateway.playback(trackId: 'song-1'),
      throwsA(
        isA<ProviderUnavailableError>().having(
          (ProviderUnavailableError error) => error.message,
          'message',
          'CLI 播放未返回有效地址：后端响应缺少 url/src/source 字段',
        ),
      ),
    );
  });

  test('controller surfaces the detailed playback failure without a wrapper', () async {
    final FakeCliPort port = FakeCliPort();
    final BasicController controller = BasicController(
      audio: SilentLiteTestAudio(),
    );
    addTearDown(controller.dispose);
    final CliCompatGateway gateway = CliCompatGateway(
      descriptor: _descriptor(),
      port: port,
    );
    controller.attachRemoteSearch(
      gateway,
      providerId: 'cli',
      providerName: 'CLI',
    );
    port.backendResponses['playback'] = <String, Object?>{
      'message': '当前曲目暂无可用音源',
    };

    await controller.openSong(
      const SirenSong(
        id: 'song-1',
        title: 'Test Song',
        artist: 'A',
        album: '',
        albumId: '',
        cover: '',
        sourceUrl: '',
        lyricUrl: '',
        durationMs: 0,
      ),
    );
    for (int i = 0; i < 16; i += 1) {
      await Future<void>.delayed(Duration.zero);
    }

    expect(
      controller.state.playerStatus,
      'CLI 播放未返回有效地址：当前曲目暂无可用音源',
    );
    expect(
      controller.state.playerStatus,
      isNot(contains('ProviderUnavailableError')),
    );
  });
}
