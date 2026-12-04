import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/widgets/lite_detail_flight.dart';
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

const SirenSong _song2 = SirenSong(
  id: 'test-track-2',
  title: 'Test song 2',
  artist: 'Test artist 2',
  album: '',
  albumId: '',
  cover: '',
  sourceUrl: '',
  lyricUrl: '',
  durationMs: 180000,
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
    LiteFlightSource? openedFlight;
    int openedQueue = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: Column(
            children: [
              LitePlayerBar(
                controller: controller,
                onTrack: (track, flight) {
                  openedTrack = track;
                  openedFlight = flight;
                },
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

    // [boot] 出现即默认 ∞ 加载动画——即使当帧状态已可判定为暂停。
    controller.update(
      const BasicViewState(queue: [_song], queueIndex: 0, playingTrack: _song),
    );
    await tester.pump();
    expect(tester.getSize(bar).height, litePlayerBarInset);
    expect(find.byType(LiteFrostedPanel), findsOneWidget);
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(find.byTooltip('播放'), findsNothing);

    // 稳定暂停帧：宽限期内保持 ∞，宽限过后才切播放键（防瞬时帧闪键）。
    await tester.pump(const Duration(milliseconds: 100));
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    await tester.pump(const Duration(milliseconds: 500));
    expect(find.byType(LiteInfinityLoader), findsNothing);
    expect(find.byTooltip('播放'), findsOneWidget);

    // 状态更新（开始播放）→ 切到正确的暂停键。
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
    expect(find.byType(LiteInfinityLoader), findsNothing);
    expect(find.byTooltip('暂停'), findsOneWidget);
    // 主键位无外围圆圈（不存在圆形 DecoratedBox）。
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
    expect(openedQueue, 0);
    // [flight] 点曲目信息区捕获到入场起点：面板/封面/标题/艺术家矩形齐全
    // 且都在面板矩形内（展开式入场的素材）。
    final LiteFlightSource flight = openedFlight!;
    expect(flight.panel.height, greaterThan(0));
    expect(flight.cover.height, 38);
    expect(flight.title.top, greaterThanOrEqualTo(flight.panel.top));
    expect(flight.artist.bottom, lessThanOrEqualTo(flight.panel.bottom));
    expect(flight.song, same(_song));
    await tester.tap(find.byTooltip('暂停'));
    await tester.tap(find.byTooltip('下一首'));
    expect(controller.toggles, 1);
    expect(controller.skips, 1);

    // 换曲边沿：播放中直接换成新曲（尚未缓冲）→ 立即 ∞，II 不停留。
    controller.update(
      const BasicViewState(
        queue: [_song, _song2],
        queueIndex: 1,
        playingTrack: _song2,
        playing: true,
      ),
    );
    await tester.pump();
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(find.byTooltip('暂停'), findsNothing);
    final Element loaderElement = tester.element(
      find.byType(LiteInfinityLoader),
    );

    // 准备中的暂停帧（status「正在准备」）→ ∞ 保持，元素不重建。
    controller.update(
      const BasicViewState(
        queue: [_song, _song2],
        queueIndex: 1,
        playingTrack: _song2,
        playerStatus: '正在准备：Test song 2',
      ),
    );
    await tester.pump(const Duration(milliseconds: 100));
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(
      tester.element(find.byType(LiteInfinityLoader)),
      same(loaderElement),
    );

    // 就绪未起播的瞬时暂停帧（status 复位）→ 宽限保持 ∞；
    // 期间缓冲到达 → 取消切键，∞ 无缝续转。
    controller.update(
      const BasicViewState(
        queue: [_song, _song2],
        queueIndex: 1,
        playingTrack: _song2,
      ),
    );
    await tester.pump(const Duration(milliseconds: 100));
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(
      tester.element(find.byType(LiteInfinityLoader)),
      same(loaderElement),
    );
    controller.update(
      const BasicViewState(
        queue: [_song, _song2],
        queueIndex: 1,
        playingTrack: _song2,
        buffering: true,
      ),
    );
    await tester.pump(const Duration(milliseconds: 50));
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(
      tester.element(find.byType(LiteInfinityLoader)),
      same(loaderElement),
    );

    // 起播 → 立即播放键；之后泵过宽限时长也不闪 ▶。
    controller.update(
      const BasicViewState(
        queue: [_song, _song2],
        queueIndex: 1,
        playingTrack: _song2,
        playing: true,
        positionMs: 5000,
        durationMs: 180000,
      ),
    );
    await tester.pump();
    expect(find.byType(LiteInfinityLoader), findsNothing);
    expect(find.byTooltip('暂停'), findsOneWidget);
    await tester.pump(const Duration(milliseconds: 600));
    expect(find.byTooltip('暂停'), findsOneWidget);

    // 乐观下一首：点按后立即 ∞（无需等缓冲发布）。
    await tester.tap(find.byTooltip('下一首'));
    await tester.pump();
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(controller.skips, 2);

    // 队列清空 → 隐藏。
    controller.update(const BasicViewState());
    await tester.pump();
    expect(tester.getSize(bar).height, 0);

    // 再次出现（状态已是播放中）→ 仍先默认 ∞，播放键等下一次状态更新。
    controller.update(
      const BasicViewState(
        queue: [_song],
        queueIndex: 0,
        playingTrack: _song,
        playing: true,
      ),
    );
    await tester.pump();
    expect(find.byType(LiteInfinityLoader), findsOneWidget);
    expect(find.byTooltip('暂停'), findsNothing);
    // [boot] 无后续发布也要自纠：保持期过后切到播放键——narrow notify 下
    // 播放中控制器不广播，不能等通知纠正（详情开关重挂同理）。
    await tester.pump(const Duration(milliseconds: 500));
    expect(find.byType(LiteInfinityLoader), findsNothing);
    expect(find.byTooltip('暂停'), findsOneWidget);
  });

  testWidgets(
    // [flight] 显示缩放视口（LiteDisplayScaleViewport 的整树 Transform.scale）：
    // 捕获矩形必须经完整变换映射到全局——只拼 localToGlobal(origin)+本地
    // size 会得到「缩放原点+未缩放尺寸」的混合矩形，播放条起点整体缩小
    // 1/缩放系数（表面右缘缺口、共享元素错位的另一半根源）。
    'capture maps rects through the full display-scale transform',
    (tester) async {
      const double kScale = 1.25;
      final _Controller controller = _Controller();
      addTearDown(controller.dispose);
      controller.update(
        const BasicViewState(queue: [_song], queueIndex: 0, playingTrack: _song),
      );
      LiteFlightSource? captured;
      // 复刻 LiteDisplayScaleViewport 结构：外层 800×600，逻辑视口 640×480。
      await tester.pumpWidget(
        MaterialApp(
          home: Scaffold(
            body: SizedBox(
              width: 800,
              height: 600,
              child: OverflowBox(
                alignment: Alignment.topLeft,
                minWidth: 0,
                maxWidth: double.infinity,
                minHeight: 0,
                maxHeight: double.infinity,
                child: Transform.scale(
                  scale: kScale,
                  alignment: Alignment.topLeft,
                  child: SizedBox(
                    width: 800 / kScale,
                    height: 600 / kScale,
                    child: Align(
                      alignment: Alignment.bottomCenter,
                      child: LitePlayerBar(
                        controller: controller,
                        onTrack: (track, flight) => captured = flight,
                        onQueue: () {},
                      ),
                    ),
                  ),
                ),
              ),
            ),
          ),
        ),
      );
      await tester.pump(const Duration(milliseconds: 600));
      await tester.tap(find.text(_song.title));

      final LiteFlightSource? flight = captured;
      expect(flight, isNotNull);
      // 面板宽 = 逻辑宽 × 缩放（旧实现只给 640）。
      expect(flight!.panel.width, closeTo(800, 1.5));
      // 封面高 = 38 × 缩放（旧实现只给 38）。
      expect(flight.cover.height, closeTo(38 * kScale, 1.5));
      // 面板底应达屏幕底（全局坐标下 = 600）。
      expect(flight.panel.bottom, closeTo(600, 1.5));
    },
  );
}
