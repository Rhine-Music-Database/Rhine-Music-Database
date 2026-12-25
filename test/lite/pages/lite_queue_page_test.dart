// [file] lite_queue_page_test.dart - 队列页「清空」按钮：标签、可用性与接线。
//
// 「清空」= 停止当前曲目并清空整条队列（原「清空待播」只保留当前首）。
// 控制器接线以计数 fake 验证；clearQueue → MusicPlayer.stop 的域级语义
// （队列清空、播放三键归零、generation 拦截）由
// test/domain/player/music_player_test.dart 的 stop 组覆盖。
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/basic/platform_playback.dart';
import 'package:rhine_music_database/basic/siren_controller.dart';
import 'package:rhine_music_database/lite/pages/lite_player_page.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';
import 'package:rhine_music_database/lite/widgets/lite_media_row.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';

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

/// 快照控制器：update() 语义等同真实 _publish 的通知；clearQueue/moveQueueItem
/// 换成计数（页面接线断言，不穿透到真实播放器）。
class _Controller extends BasicController {
  _Controller() : super(audio: _Audio());

  BasicViewState snapshot = const BasicViewState();
  int clears = 0;
  final List<List<int>> moves = <List<int>>[];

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

  @override
  void moveQueueItem(int from, int to) {
    moves.add(<int>[from, to]);
  }
}

Widget _page(_Controller controller) => MaterialApp(
  home: Scaffold(
    body: LiteQueuePage(controller: controller),
  ),
);

/// 生成 [count] 首标题唯一的歌（曲目 01…曲目 NN）。
List<SirenSong> _songs(int count) => List<SirenSong>.generate(
  count,
  (int i) => SirenSong(
    id: 'track-$i',
    title: '曲目${i.toString().padLeft(2, '0')}',
    artist: '歌手',
    album: '',
    albumId: '',
    cover: '',
    sourceUrl: '',
    lyricUrl: '',
    durationMs: 90000,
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

  testWidgets('当前曲目行高亮：整行凸起底色 + 标题强调色，其余行无', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> songs = _songs(6);
    controller.update(
      BasicViewState(
        queue: songs,
        queueIndex: 2,
        playingTrack: songs[2],
        playing: true,
        song: songs[2],
      ),
    );
    await tester.pumpWidget(_page(controller));

    Color titleColor(String title) =>
        tester.widget<Text>(find.text(title)).style!.color!;

    // 当前曲（index 2）：amber 强调色；非当前：常规 ink。
    expect(titleColor('曲目02'), LitePalette.amber);
    expect(titleColor('曲目00'), isNot(LitePalette.amber));
    expect(titleColor('曲目05'), isNot(LitePalette.amber));

    // 当前曲整行凸起底色（surface）；其余行透明底。
    final LitePalette palette = LitePalette.of(
      tester.element(find.text('曲目02')),
    );
    BoxDecoration decorationOf(String title) =>
        tester.widget<Container>(
          find.ancestor(of: find.text(title), matching: find.byType(Container)),
        ).decoration! as BoxDecoration;
    expect(decorationOf('曲目02').color, palette.surface);
    expect(decorationOf('曲目00').color, isNull);
    expect(decorationOf('曲目05').color, isNull);
  });

  testWidgets('打开队列页自动定位：当前行落在屏幕内，首屏之外的行不构建', (
    tester,
  ) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> songs = _songs(40);
    controller.update(
      BasicViewState(
        queue: songs,
        queueIndex: 25,
        playingTrack: songs[25],
        playing: true,
        song: songs[25],
      ),
    );
    await tester.pumpWidget(_page(controller));

    // 定位偏移 = 25 × 58 − 80 = 1370（Full 语义：当前行接近内容区顶部）。
    // 当前行必须在屏幕内，且距列表视口顶部 ≈ 80（定位余量）+ 行内文本偏移 10。
    final Rect current = tester.getRect(find.text('曲目25'));
    final double viewportTop = tester.getTopLeft(
      find.byType(ListView).first,
    ).dy;
    expect(current.top, greaterThanOrEqualTo(viewportTop));
    expect(current.bottom, lessThan(600));
    expect(current.top, closeTo(viewportTop + 90, 4)); // 80 定位 + 10 行内
    // 远处的第一首不构建（itemExtent builder 只建视口+缓存范围）。
    expect(find.text('曲目00'), findsNothing);
  });

  testWidgets('无当前项（queueIndex=-1）：从顶部开始', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> songs = _songs(30);
    controller.update(
      BasicViewState(queue: songs, playingTrack: null, playing: false),
    );
    await tester.pumpWidget(_page(controller));

    // 第一行可见且贴视口顶（未定位）。
    final double viewportTop = tester.getTopLeft(
      find.byType(ListView).first,
    ).dy;
    expect(find.text('曲目00'), findsOneWidget);
    expect(
      tester.getRect(find.text('曲目00')).top,
      closeTo(viewportTop + 10, 4),
    );

    // [queue] 封面左侧间距生效：行框（含 margin 20）到封面 = 20 + 9。
    final double rowLeft = tester.getTopLeft(
      find.byType(LiteMediaRow).first,
    ).dx;
    final double coverLeft = tester.getTopLeft(
      find.byType(LiteCover).first,
    ).dx;
    expect(coverLeft - rowLeft, closeTo(29, 1));
  });

  testWidgets('长按拖动：手指所在行即时让位，松手副本落位后再提交', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> songs = _songs(8);
    controller.update(
      BasicViewState(
        queue: songs,
        queueIndex: 0,
        playingTrack: songs[0],
        playing: true,
        song: songs[0],
      ),
    );
    await tester.pumpWidget(_page(controller));

    // 当前曲在第 0 行（无定位偏移），拖第二行（曲目01，位于视口内）下移。
    final Offset start = tester.getCenter(find.text('曲目01'));
    final TestGesture gesture = await tester.startGesture(start);
    await tester.pump(const Duration(milliseconds: 600));
    await gesture.moveBy(const Offset(0, 58));
    await tester.pump(const Duration(milliseconds: 150));
    await gesture.moveBy(const Offset(0, 58));
    await tester.pump(const Duration(milliseconds: 150));
    // 副本行框所在行即时让位（零额外位移）：曲目02 顶到曲目01 原位、
    // 曲目03 顶到曲目02 原位（两行让位合围出「洞」，洞在副本所在行）。
    // （曲目01 ≥1 份：真身在 Visibility 内 element 保留不重载；快照就绪时
    // feedback 是 RawImage 无文本，快照未就绪的 fallback 有副本文本。）
    expect(find.text('曲目01'), findsAtLeastNWidgets(1));
    expect(
      tester.getCenter(find.text('曲目02')).dy,
      closeTo(start.dy, 1.5),
    );
    expect(
      tester.getCenter(find.text('曲目03')).dy,
      closeTo(start.dy + 58, 1.5),
    );

    await gesture.up();
    // 松手直接提交（判定走副本行框，副本与「洞」已对齐——无滑回动画、
    // 零位移、零闪烁）。
    await tester.pump();
    expect(controller.moves, hasLength(1));
    expect(controller.moves.first, <int>[1, 3]);
    // 提交帧瞬切：让位偏移零动画归零——曲目02 已回原位。
    await tester.pump(const Duration(milliseconds: 1));
    expect(tester.getCenter(find.text('曲目02')).dy, closeTo(301.15, 1.5));
    // 播放状态不受重排影响（fake 未发布新状态）。
    expect(controller.state.queueIndex, 0);
  });

  testWidgets('长按前指针漂移（<slop）：判定锚点取按下点，不随 pending 位移偏移', (
    tester,
  ) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> songs = _songs(8);
    controller.update(
      BasicViewState(
        queue: songs,
        queueIndex: 0,
        playingTrack: songs[0],
        playing: true,
        song: songs[0],
      ),
    );
    await tester.pumpWidget(_page(controller));

    final Offset start = tester.getCenter(find.text('曲目01'));
    // 按下后、长按计时器到点前小幅移动（16px < kTouchSlop，不惊动滚动）：
    // 这段 pending 位移会在拖起瞬间派发（delta=16 且 globalPosition=按下点，
    // 见 MultiDragPointerState._startDrag）。
    final TestGesture gesture = await tester.startGesture(start);
    await gesture.moveBy(const Offset(0, 16));
    await tester.pump(const Duration(milliseconds: 600));
    await gesture.moveBy(const Offset(0, 58));
    await tester.pump(const Duration(milliseconds: 150));

    // 判定行 = 副本行框所在行（锚点取 dragAnchorStrategy 的返回值，与 SDK
    // 副本同源）：指针在曲目01 中心下方 74px → 落点行 2。
    // （曾用「首个 update 的 global − 累计 delta」反推锚点——首个 update
    // 携带的是当前指针位置 + 累计 pending delta，批次语义下锚点漂移，
    // 判定行偏到 3，即「目标位置比手指下移」。）
    await gesture.up();
    await tester.pump();
    expect(controller.moves, hasLength(1));
    expect(controller.moves.first, <int>[1, 2]);
  });

  testWidgets('显示缩放 125%：判定行与副本行框一致（不随缩放偏移）', (tester) async {
    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> songs = _songs(8);
    controller.update(
      BasicViewState(
        queue: songs,
        queueIndex: 0,
        playingTrack: songs[0],
        playing: true,
        song: songs[0],
      ),
    );
    // 与设备一致的显示缩放：整树 Transform.scale(1.25)，内容按 640×480
    // 逻辑布局。旧实现把「两全局原点相减」当局部距离用，缩放单位与
    // scroll.offset 混算 → 拖动距离越大判定行越偏下。
    await tester.pumpWidget(
      MaterialApp(
        home: Align(
          alignment: Alignment.topLeft,
          child: Transform.scale(
            scale: 1.25,
            alignment: Alignment.topLeft,
            child: SizedBox(
              width: 800 / 1.25,
              height: 600 / 1.25,
              child: _page(controller),
            ),
          ),
        ),
      ),
    );

    final Offset start = tester.getCenter(find.text('曲目01'));
    final TestGesture gesture = await tester.startGesture(start);
    await tester.pump(const Duration(milliseconds: 600));
    // 每次 72.5 全局像素 = 58 逻辑像素 = 恰好一行。
    await gesture.moveBy(const Offset(0, 72.5));
    await tester.pump(const Duration(milliseconds: 150));
    await gesture.moveBy(const Offset(0, 72.5));
    await tester.pump(const Duration(milliseconds: 150));

    await gesture.up();
    await tester.pump();
    // 缩放无关：判定行仍 = 副本所在行 3（旧实现给 4）。
    expect(controller.moves, hasLength(1));
    expect(controller.moves.first, <int>[1, 3]);
  });
}
