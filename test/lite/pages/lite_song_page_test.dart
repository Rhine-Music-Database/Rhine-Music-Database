import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lucide_icons_flutter/lucide_icons.dart';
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

Widget _page(
  _Controller controller,
  SirenSong song, {
  required bool follow,
  VoidCallback? onOpenQueue,
  void Function(SirenSong song)? onOpenComments,
  VoidCallback? onOpenAudioSettings,
}) => MaterialApp(
  home: Scaffold(
    body: LiteSongPage(
      controller: controller,
      song: song,
      followPlaying: follow,
      onOpenQueue: onOpenQueue,
      onOpenComments: onOpenComments,
      onOpenAudioSettings: onOpenAudioSettings,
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

  testWidgets('播放详情使用双行歌词摘要并提供五项底部工具', (tester) async {
    tester.view.physicalSize = const Size(400, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    int queueOpens = 0;
    controller.update(
      const BasicViewState(
        playingTrack: _songA,
        song: _songA,
        playing: true,
        lyricIndex: 0,
        lyrics: <BasicLyricLine>[
          BasicLyricLine(startMs: 0, text: '第一句'),
          BasicLyricLine(startMs: 1000, text: '第二句'),
        ],
      ),
    );
    await tester.pumpWidget(
      _page(controller, _songA, follow: true, onOpenQueue: () => queueOpens++),
    );

    expect(
      find.byKey(const ValueKey<String>('lite-detail-orb')),
      findsOneWidget,
    );
    expect(
      find.byKey(const ValueKey<String>('lite-lyric-primary')),
      findsOneWidget,
    );
    expect(find.text('第一句'), findsOneWidget);
    // 当前句没有翻译时，第二行显示下一句原文。
    expect(
      tester
          .widget<Text>(
            find.byKey(const ValueKey<String>('lite-lyric-secondary')),
          )
          .data,
      '第二句',
    );
    expect(
      find.byKey(const ValueKey<String>('lite-toolbar-loop')),
      findsOneWidget,
    );
    expect(
      find.byKey(const ValueKey<String>('lite-toolbar-comment')),
      findsOneWidget,
    );
    expect(
      find.byKey(const ValueKey<String>('lite-toolbar-audio-settings')),
      findsOneWidget,
    );
    expect(
      find.byKey(const ValueKey<String>('lite-toolbar-lyrics')),
      findsOneWidget,
    );
    expect(find.text('RHINE'), findsOneWidget);

    await tester.tap(find.byKey(const ValueKey<String>('lite-open-queue')));
    expect(queueOpens, 1);
  });

  testWidgets('评论入口携带当前展示曲目', (tester) async {
    tester.view.physicalSize = const Size(400, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    final List<SirenSong> opened = <SirenSong>[];
    controller.update(_playing(_songA));
    await tester.pumpWidget(
      _page(
        controller,
        _songA,
        follow: true,
        onOpenComments: opened.add,
      ),
    );

    await tester.tap(find.byKey(const ValueKey<String>('lite-toolbar-comment')));
    // 跟随模式解析后的当前曲（playingTrack）作为评论归属。
    expect(opened.single.id, 'track-a');
  });

  testWidgets('高级音频设置入口触发回调', (tester) async {
    tester.view.physicalSize = const Size(400, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    int opens = 0;
    controller.update(_playing(_songA));
    await tester.pumpWidget(
      _page(controller, _songA, follow: true, onOpenAudioSettings: () => opens++),
    );

    await tester.tap(
      find.byKey(const ValueKey<String>('lite-toolbar-audio-settings')),
    );
    expect(opens, 1);
  });

  testWidgets('循环模式弹窗选择后落到播放器真值', (tester) async {
    tester.view.physicalSize = const Size(400, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(_playing(_songA));
    await tester.pumpWidget(_page(controller, _songA, follow: true));

    await tester.tap(find.byKey(const ValueKey<String>('lite-toolbar-loop')));
    await tester.pumpAndSettle();
    // 弹窗列出四个模式（与队列页顶部模式签同一份映射），当前项高亮由
    // state.queueMode 决定（播放器默认 'all'）。
    expect(find.text('顺序播放'), findsOneWidget);
    expect(find.text('列表循环'), findsOneWidget);
    expect(find.text('单曲循环'), findsOneWidget);
    expect(find.text('随机播放'), findsOneWidget);

    await tester.tap(find.text('随机播放'));
    await tester.pumpAndSettle();
    // 弹窗关闭且选择落到 MusicPlayer.mode——队列页签与实际播放顺序
    // （navigate）都读这份真值，联动由控制器通知保证。
    expect(find.text('顺序播放'), findsNothing);
    expect(controller.queueMode, 'shuffle');

    // 图标随模式切换（模拟 _publish 后 state 更新；快照控制器语义）。
    // 图标取自 lucide_icons，断言用同一份映射锁定。
    const Map<String, IconData> modeIcons = <String, IconData>{
      'off': LucideIcons.arrowRight,
      'all': LucideIcons.repeat,
      'one': LucideIcons.repeat1,
      'shuffle': LucideIcons.shuffle,
    };
    for (final MapEntry<String, IconData> entry in modeIcons.entries) {
      controller.update(_playing(_songA).copyWith(queueMode: entry.key));
      await tester.pumpAndSettle();
      final Icon icon = tester.widget<Icon>(
        find.descendant(
          of: find.byKey(const ValueKey<String>('lite-toolbar-loop')),
          matching: find.byType(Icon),
        ),
      );
      expect(icon.icon, entry.value, reason: 'queueMode=${entry.key} 应显示 ${entry.value} 图标');
      // 工具栏图标逻辑尺寸较常规（20）大 10%。
      expect(icon.size, 22);
    }
  });

  testWidgets('当前句有翻译时第二行优先显示翻译', (tester) async {
    tester.view.physicalSize = const Size(400, 1000);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);

    final _Controller controller = _Controller();
    addTearDown(controller.dispose);
    controller.update(
      const BasicViewState(
        playingTrack: _songA,
        song: _songA,
        lyricIndex: 0,
        lyrics: <BasicLyricLine>[
          BasicLyricLine(startMs: 0, text: '原文', translation: '中文翻译'),
        ],
      ),
    );
    await tester.pumpWidget(_page(controller, _songA, follow: true));

    expect(find.text('原文'), findsOneWidget);
    expect(find.text('中文翻译'), findsOneWidget);
  });
}
