// [file] lite_queue_page_test.dart - 队列页「清空」按钮：标签、可用性与接线。
//
// 「清空」= 停止当前曲目并清空整条队列（原「清空待播」只保留当前首）。
// 控制器接线以计数 fake 验证；clearQueue → MusicPlayer.stop 的域级语义
// （队列清空、播放三键归零、generation 拦截）由
// test/domain/player/music_player_test.dart 的 stop 组覆盖。
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/pages/lite_player_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';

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

/// 快照控制器：update() 语义等同真实 _publish 的通知；clearQueue 换成
/// 计数（页面接线断言，不穿透到真实播放器）。
class _Controller extends BasicController {
  _Controller() : super(audio: _Audio());

  BasicViewState snapshot = const BasicViewState();
  int clears = 0;

  @override
  BasicViewState get state => snapshot;

  void update(BasicViewState value) {
    snapshot = value;
    notifyListeners();
  }

  @override
  void clearQueue() {
    clears++;
  }
}

Widget _page(_Controller controller) => MaterialApp(
  home: Scaffold(
    body: LiteQueuePage(controller: controller),
  ),
);

void main() {
  testWidgets('播放中：按钮「清空」可点，tap 触发停止并清空（clearQueue）', (
    tester,
  ) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(
      BasicViewState(
        queue: <SirenSong>[_songA, _songB],
        queueIndex: 0,
        playingTrack: _songA,
        playing: true,
        song: _songA,
      ),
    );
    await tester.pumpWidget(_page(controller));

    final Finder button = find.text('清空');
    expect(button, findsOneWidget);
    // 旧「清空待播」的语义不再出现。
    expect(find.text('清空待播'), findsNothing);

    await tester.tap(button);
    expect(controller.clears, 1);
  });

  testWidgets('空队列：按钮置灰不可点', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(const BasicViewState());
    await tester.pumpWidget(_page(controller));

    expect(find.text('清空'), findsOneWidget);
    expect(tester.widget<LiteTerminalButton>(
      find.ancestor(
        of: find.text('清空'),
        matching: find.byType(LiteTerminalButton),
      ),
    ).onPressed, isNull);

    // 点了也不触发。
    await tester.tap(find.text('清空'), warnIfMissed: false);
    expect(controller.clears, 0);
  });
}
