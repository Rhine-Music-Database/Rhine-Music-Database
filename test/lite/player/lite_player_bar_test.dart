import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/widgets/lite_frosted.dart';
import 'package:rhine_music_database/lite/widgets/lite_infinity_loader.dart';
import 'package:rhine_music_database/lite/widgets/lite_player_bar.dart';

const SirenSong _song = SirenSong(
  id: 'test-track',
  title: 'Test song',
  artist: 'Test artist',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 120000,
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

class _Controller extends BasicController {
  _Controller() : super(audio: _Audio(), narrowProgressNotify: true);

  BasicViewState snapshot = const BasicViewState();
  int toggles = 0;
  int skips = 0;

  @override
  BasicViewState get state => snapshot;

  void update(BasicViewState value) {
    snapshot = value;
    // 与真实 _publish 相同：进度窄通道与快照同步（进度线只听窄通道）。
    playbackPosition.value = (
      positionMs: value.positionMs,
      durationMs: value.durationMs,
    );
    notifyListeners();
  }

  @override
  Future<void> togglePlay() async {
    toggles++;
  }

  @override
  Future<void> next() async {
    skips++;
  }
}

void main() {
  testWidgets('queue presence controls bar height and track/queue hit areas', (
    tester,
  ) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    SirenSong? openedTrack;
    int openedQueue = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: Column(
            children: [
              LitePlayerBar(
                controller: controller,
                onTrack: (track) => openedTrack = track,
                onQueue: () => openedQueue++,
              ),
            ],
          ),
        ),
      ),
    );
    final Finder bar = find.byType(LitePlayerBar);
    expect(tester.getSize(bar).height, 0);
    expect(find.byTooltip('播放队列'), findsNothing);

    controller.update(const BasicViewState(queue: [_song]));
    await tester.pump();
    expect(find.text('当前没有播放曲目'), findsOneWidget);
    expect(find.text(_song.title), findsNothing);
    // 未知状态（无播放曲目）：主键位显示 ∞ 加载标识，播放/暂停键不存在。
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(find.byTooltip('播放'), findsNothing);
    expect(find.byTooltip('暂停'), findsNothing);
    // 条子浮在页面内容上，各页留白用的就是 `litePlayerBarInset`：
    // 高度必须严格等于它，否则最后一行的安全余量会失准。
    expect(tester.getSize(bar).height, litePlayerBarInset);
    expect(find.byType(LiteFrostedPanel), findsOneWidget);
    await tester.tap(find.byTooltip('播放队列'));
    expect(openedQueue, 1);
    expect(openedTrack, isNull);

    controller.update(
      const BasicViewState(
        queue: [_song],
        queueIndex: 0,
        playingTrack: _song,
        playing: true,
        positionMs: 30000,
        durationMs: 120000,
      ),
    );
    await tester.pump();
    expect(
      tester
          .widget<LinearProgressIndicator>(find.byType(LinearProgressIndicator))
          .value,
      .25,
    );
    expect(find.text(_song.artist), findsOneWidget);
    // 播放态：加载标识退场，主键位无外围圆圈（不存在圆形 DecoratedBox）。
    expect(find.byType(LiteInfinityLoader), findsNothing);
    expect(
      find.descendant(
        of: find.byType(LitePlayerBar),
        matching: find.byWidgetPredicate(
          (Widget widget) =>
              widget is DecoratedBox &&
              widget.decoration is BoxDecoration &&
              (widget.decoration as BoxDecoration).shape == BoxShape.circle,
        ),
      ),
      findsNothing,
    );
    await tester.tap(find.text(_song.title));
    expect(openedTrack, same(_song));
    expect(openedQueue, 1);
    await tester.tap(find.byTooltip('暂停'));
    await tester.tap(find.byTooltip('下一首'));
    expect(controller.toggles, 1);
    expect(controller.skips, 1);

    // 加载状态（缓冲中）：主键位切回 ∞ 加载标识，播放/暂停不可点。
    controller.update(
      const BasicViewState(
        queue: [_song],
        queueIndex: 0,
        playingTrack: _song,
        playing: false,
        buffering: true,
      ),
    );
    await tester.pump();
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(find.byTooltip('播放'), findsNothing);
    expect(find.byTooltip('暂停'), findsNothing);

    controller.update(const BasicViewState());
    await tester.pump();
    expect(tester.getSize(bar).height, 0);
  });
}
