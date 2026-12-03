import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/pages/lite_player_page.dart';

const SirenSong _songA = SirenSong(
  id: 'track-a',
  title: '曲目甲',
  artist: '歌手',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 90000,
);

const SirenSong _songB = SirenSong(
  id: 'track-b',
  title: '曲目乙',
  artist: '歌手',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 90000,
);

class _Audio implements BasicAudioPort {
  @override
  BasicAudioState get state => const BasicAudioState();

  @override
  void addListener(void Function(BasicAudioState) listener) {}

  @override
  void removeListener(void Function(BasicAudioState) listener) {}

  @override
  Future<void> prepare(String url, {required int generation}) async {}

  @override
  Future<void> play({required int generation}) async {}

  @override
  Future<void> pause({required int generation}) async {}

  @override
  Future<void> seekTo(double positionMs, {required int generation}) async {}

  @override
  Future<void> stop() async {}

  @override
  Future<void> dispose() async {}
}

/// 快照控制器：update() 语义等同真实 _publish 的通知（页面只依赖 state）。
class _Controller extends BasicController {
  _Controller() : super(audio: _Audio());

  BasicViewState snapshot = const BasicViewState();

  @override
  BasicViewState get state => snapshot;

  void update(BasicViewState value) {
    snapshot = value;
    notifyListeners();
  }
}

BasicViewState _playing(SirenSong song) =>
    BasicViewState(playingTrack: song, playing: true, song: song);

Widget _page(_Controller controller, SirenSong song, {required bool follow}) =>
    MaterialApp(
      home: Scaffold(
        body: LiteSongPage(
          controller: controller,
          song: song,
          followPlaying: follow,
        ),
      ),
    );

void main() {
  testWidgets('跟随模式（播放条进入）：切歌时详情整体换曲', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(_playing(_songA));
    await tester.pumpWidget(_page(controller, _songA, follow: true));
    expect(find.text('曲目甲'), findsOneWidget);

    // 播放器切到下一首：跟随详情换成新曲。
    controller.update(_playing(_songB));
    await tester.pumpAndSettle();
    expect(find.text('曲目乙'), findsOneWidget);
    expect(find.text('曲目甲'), findsNothing);
  });

  testWidgets('固定模式（点条目进入）：切歌不换详情', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(_playing(_songA));
    await tester.pumpWidget(_page(controller, _songA, follow: false));
    expect(find.text('曲目甲'), findsOneWidget);

    // 播放器切到下一首：点条目进来的详情保持原曲（原逻辑）。
    controller.update(_playing(_songB));
    await tester.pumpAndSettle();
    expect(find.text('曲目甲'), findsOneWidget);
    expect(find.text('曲目乙'), findsNothing);
  });
}
