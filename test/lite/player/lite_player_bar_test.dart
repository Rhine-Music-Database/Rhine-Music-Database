import 'package:material_ui/material_ui.dart';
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
  album: 'Test album',
  albumId: 'test-album',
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
  int rewinds = 0;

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
    _advance(1);
  }

  @override
  Future<void> previous() async {
    rewinds++;
    _advance(-1);
  }

  /// 模拟引擎推进：换到队列相邻行并同步发布（真实 next/previous 同步
  /// 发布新状态，播放条同帧完成「槽位归位 + 新曲上屏」）。
  void _advance(int direction) {
    final List<SirenSong> queue = snapshot.queue;
    final int index = snapshot.queueIndex;
    if (queue.isEmpty || index < 0 || index >= queue.length) {
      return;
    }
    final int target = index + direction;
    if (target < 0 || target >= queue.length) {
      return;
    }
    update(
      BasicViewState(
        queue: queue,
        queueIndex: target,
        playingTrack: queue[target],
        queueMode: snapshot.queueMode,
      ),
    );
  }
}

/// 等 settle 动画走完（240ms）：widget test 的动画帧按帧推进，
/// 单帧 pump(duration) 的 elapsed 起点不可靠，分帧累计必完成。
Future<void> _pumpSettle(WidgetTester tester) async {
  await tester.pump(const Duration(milliseconds: 120));
  await tester.pump(const Duration(milliseconds: 120));
  await tester.pump(const Duration(milliseconds: 120));
}

/// 提交阈值 = 信息区宽 692 × 0.35（与实现 `_kSwitchFraction` 对应）。
const double _kSwitchThreshold = 692 * 0.35;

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
    // 副标题与列表行/详情页同式：`艺术家 - 专辑`。
    expect(find.text('Test artist - Test album'), findsOneWidget);
    expect(find.text(_song.artist), findsNothing);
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
    expect(controller.toggles, 1);
    // [swipe] 单歌队列（queue.length < 2）：滑动切歌整体锁死——拖动不产生
    // 位移、不触发换曲，也不误触详情打开。
    await tester.drag(find.text(_song.title), const Offset(-120, 0));
    expect(controller.skips, 0);
    expect(controller.rewinds, 0);
    expect(openedTrack, same(_song));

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

    // [swipe] 乐观换曲：滑动切换同样立即 ∞（无需等缓冲发布）。队尾右滑
    // 切上一首（位移过 35% 阈值松手提交；settle 240ms 分帧等完）。
    await tester.drag(find.text(_song2.title), const Offset(300, 0));
    await _pumpSettle(tester);
    expect(controller.rewinds, 1);
    expect(controller.skips, 0);
    expect(find.byType(LiteInfinityLoader), findsOneWidget);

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

  /// 滑动切歌公用 harness：双歌队列、**顺序模式**（queueIndex 0 → 下一首
  /// 唯一候场 _song2、上一首锁死）、第一首播放中。
  /// 信息区宽 = 800 - (43+5)×2 - 12 = 692（测试窗口固定 800×600）。
  /// 注意：切歌提交后断言 ∞ 要用**固定 pump**——∞ 是无限循环动画，
  /// pumpAndSettle 会步进到上限（grace Timer 早被推完 → ▶）。
  Future<_Controller> pumpSwipeHarness(WidgetTester tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(
      const BasicViewState(
        queue: [_song, _song2],
        queueIndex: 0,
        playingTrack: _song,
        playing: true,
        queueMode: 'off',
      ),
    );
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: Align(
            alignment: Alignment.bottomCenter,
            child: LitePlayerBar(
              controller: controller,
              onTrack: (track, flight) {},
              onQueue: () {},
            ),
          ),
        ),
      ),
    );
    // 出现帧兜底排保持期，过宽限后显示播放键（稳定态再滑）。
    await tester.pump(const Duration(milliseconds: 500));
    expect(find.byTooltip('暂停'), findsOneWidget);
    return controller;
  }

  testWidgets(
    // [swipe] 信息区跟手：timedDrag 分帧推进（每步 move 事件驱动 dx 增长、
    // 每帧重排），松手位移过阈值 → 补完动画 → 乐观 ∞ + 同帧归位显示新曲。
    'swipe follows the finger, commits past the threshold, lands the new track',
    (tester) async {
      final _Controller controller = await pumpSwipeHarness(tester);
      final Rect before = tester.getRect(find.text(_song.title));
      await tester.timedDrag(
        find.text(_song.title),
        const Offset(-300, 0),
        const Duration(milliseconds: 300),
      );
      // 松手瞬间 settle 动画尚未 tick：布局停在拖动终点 → 跟手证明
      // （timedDrag 的每步 update 都驱动了 dx 与布局；timedDrag 分步有
      // 零头，用区间断言：位移越过提交阈值且与手指 1:1 无放大）。
      final double dragged = before.left -
          tester.getRect(find.text(_song.title)).left;
      expect(dragged, greaterThan(_kSwitchThreshold));
      expect(dragged, lessThan(300.1));
      expect(tester.getRect(find.text(_song2.title)).left, lessThan(692));

      // 松手：位移 300 > 35% × 692 → 提交切换（settle 240ms 补完 + 同帧 commit）。
      await _pumpSettle(tester);
      expect(controller.skips, 1);
      expect(controller.rewinds, 0);
      expect(find.byType(LiteInfinityLoader), findsOneWidget);
      // 同帧归位：fake 同步发布新曲 → 当前槽回到原位显示第二首
      // （标题左缘 = padding 20 + 封面 38 + 间距 10 = 68）。
      expect(tester.getRect(find.text(_song2.title)).left, closeTo(68, 1.5));
      expect(find.text(_song.title), findsOneWidget); // 已退为候场槽（屏外）

      // 就绪未起播的发布 → 保持期后切播放键（与点按换曲同一链路）。
      await tester.pump(const Duration(milliseconds: 500));
      expect(find.byType(LiteInfinityLoader), findsNothing);
    },
  );

  testWidgets(
    // [swipe] 不足阈值松手回弹：不换曲，信息区滑回原位。
    'a small swipe bounces back without switching',
    (tester) async {
      final _Controller controller = await pumpSwipeHarness(tester);
      await tester.drag(find.text(_song.title), const Offset(-100, 0));
      await _pumpSettle(tester);
      expect(controller.skips, 0);
      expect(controller.rewinds, 0);
      // 回弹后候场槽完全滑出裁剪边界（left = 692+20，树里仍有、不可见）。
      expect(
        tester.getRect(find.text(_song2.title)).left,
        greaterThanOrEqualTo(692),
      );
      expect(find.byType(LiteInfinityLoader), findsNothing);
    },
  );

  testWidgets(
    // [swipe] 快速轻甩（位移小、速度过阈值）也提交切换。
    'a fling switches even with a small displacement',
    (tester) async {
      final _Controller controller = await pumpSwipeHarness(tester);
      await tester.fling(find.text(_song.title), const Offset(-80, 0), 900);
      await _pumpSettle(tester);
      expect(controller.skips, 1);
      expect(find.byType(LiteInfinityLoader), findsOneWidget);
    },
  );

  testWidgets(
    // [swipe] 模式语义：顺序模式队首右滑锁死（上一首不存在）；单曲循环
    // 双向锁死；随机模式候场为未知占位（无相邻行文字）但可切；列表循环
    // 首尾互通（队首左滑切到队尾）。
    'mode semantics lock or placeholder the neighbor slots',
    (tester) async {
      final _Controller controller = await pumpSwipeHarness(tester);

      // 顺序模式队首：右滑锁死——标题纹丝不动（原位左缘 68 =
      // padding 20 + 封面 38 + 间距 10）。
      await tester.drag(find.text(_song.title), const Offset(200, 0));
      await _pumpSettle(tester);
      expect(controller.rewinds, 0);
      expect(tester.getRect(find.text(_song.title)).left, closeTo(68, 1.5));

      // 单曲循环：navigate 前后皆当前曲 → 双向锁死。
      controller.update(
        const BasicViewState(
          queue: [_song, _song2],
          queueIndex: 0,
          playingTrack: _song,
          queueMode: 'one',
        ),
      );
      await tester.pump();
      await tester.drag(find.text(_song.title), const Offset(-200, 0));
      await _pumpSettle(tester);
      expect(controller.skips, 0);
      expect(controller.rewinds, 0);

      // 随机模式：候场槽为未知占位（无相邻行文字），左滑仍可切。
      controller.update(
        const BasicViewState(
          queue: [_song, _song2],
          queueIndex: 0,
          playingTrack: _song,
          queueMode: 'shuffle',
        ),
      );
      await tester.pump();
      expect(find.text(_song2.title), findsNothing);
      await tester.drag(find.text(_song.title), const Offset(-300, 0));
      await _pumpSettle(tester);
      expect(controller.skips, 1);

      // 列表循环：取模相邻——队首左滑切到队尾。
      controller.update(
        const BasicViewState(
          queue: [_song, _song2],
          queueIndex: 0,
          playingTrack: _song,
          queueMode: 'all',
        ),
      );
      await tester.pump();
      // 'all' 下 prev/next 都解析到 _song2（循环），finder 会有两处——
      // 只断言提交行为。
      await tester.drag(find.text(_song.title), const Offset(-300, 0));
      await _pumpSettle(tester);
      expect(controller.skips, 2);
    },
  );
}
