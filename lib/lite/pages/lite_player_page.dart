// [file] lite_player_page.dart - 区块索引: [detail] [queue] [seek]
import 'dart:async';
import 'dart:math' as math;
import 'dart:ui' as ui show Image;

import 'package:flutter/material.dart';
// [reorder] RenderRepaintBoundary：真身渲染快照（toImage）。
import 'package:flutter/rendering.dart' show RenderRepaintBoundary;
import 'package:lucide_icons_flutter/lucide_icons.dart';

import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../app/lite_theme.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_detail_flight.dart';
import '../widgets/lite_frosted.dart';
import '../widgets/lite_media_row.dart';

// [detail] 对应 Full 竖屏歌曲详情与歌词页。
class LiteSongPage extends StatelessWidget {
  const LiteSongPage({
    super.key,
    required this.controller,
    required this.song,
    this.followPlaying = false,
    this.flightKeys,
    this.onOpenQueue,
    this.onOpenComments,
    this.onOpenAudioSettings,
    this.onTogglePlay,
  });

  final BasicController controller;

  /// 打开时传入的曲目：固定模式下就是显示的曲；跟随模式下是
  /// playingTrack 为空（未播/已停）时的回退显示。
  final SirenSong song;

  /// true = 播放条点进来的详情：跟随当前播放曲目（切歌时页面整体换曲）；
  /// false = 点条目进来的详情：固定显示打开时的那首（原逻辑）。
  final bool followPlaying;

  /// 展开式入场的落点钥匙（仅播放条入口的 flight 提供）：挂到封面/标题/
  /// 艺术家-专辑上供 flight 实测目标矩形；页面自己的三件套在交接窗口前
  /// 藏起来（[LiteFlightFade]），等飞行副本淡出时接棒。
  final LiteSongFlightKeys? flightKeys;

  /// 播放详情底部的「播放队列」入口。
  final VoidCallback? onOpenQueue;

  /// 底部工具栏的「评论」入口：携带当前展示的曲目（follow 模式下是
  /// 跟随解析后的曲）。
  final void Function(SirenSong song)? onOpenComments;

  /// 底部工具栏的「高级音频设置」入口。
  final VoidCallback? onOpenAudioSettings;
  final VoidCallback? onTogglePlay;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: controller,
    builder: (context, child) {
      final BasicViewState state = controller.state;
      // [follow] 播放条进来的详情跟随 playingTrack——控制器重建即整体换曲；
      // 点条目进来的固定显示打开时的那首。playingTrack 为空时回退到
      // 打开时的曲，此时页面按「非当前曲」渲染（中央键变回播放）。
      final SirenSong song = followPlaying
          ? (state.playingTrack ?? this.song)
          : this.song;
      final bool isCurrent = state.playingTrack?.id == song.id;
      final bool showLyrics = isCurrent && state.lyricsPreviewId.isEmpty;
      final String subtitle = liteSongSubtitle(song.artist, song.album);
      final LitePalette palette = LitePalette.of(context);
      return LayoutBuilder(
        builder: (BuildContext context, BoxConstraints constraints) {
          // 参考图里的封面占页面主体的大部分，但窄屏或矮屏仍要为歌词、进度
          // 和两组控制留足空间；尺寸同时受可用宽高约束。
          final double coverSize = math.min(
            560,
            math.min(
              math.max(120, constraints.maxWidth - 48),
              math.max(140, constraints.maxHeight * .43),
            ),
          );
          return CustomScrollView(
            key: PageStorageKey<String>('lite-song-${song.id}'),
            physics: const AlwaysScrollableScrollPhysics(
              parent: LiteScrollPhysics(),
            ),
            slivers: <Widget>[
              SliverFillRemaining(
                hasScrollBody: false,
                child: Padding(
                  padding: const EdgeInsets.fromLTRB(24, 12, 24, 12),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.stretch,
                    children: <Widget>[
                      SizedBox(height: (MediaQuery.sizeOf(context).height) * .025),
                      Row(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: <Widget>[
                          Expanded(
                            child: Column(
                              crossAxisAlignment: CrossAxisAlignment.start,
                              children: <Widget>[
                                // [flight] 共享元素二：标题。
                                LiteFlightFade(
                                  child: Text(
                                    key: flightKeys?.title,
                                    song.title,
                                    maxLines: 1,
                                    overflow: TextOverflow.ellipsis,
                                    style: TextStyle(
                                      color: palette.ink,
                                      fontSize: 26,
                                      fontWeight: FontWeight.w600,
                                    ),
                                  ),
                                ),
                                if (subtitle.isNotEmpty) ...<Widget>[
                                  const SizedBox(height: 7),
                                  // [flight] 共享元素三：艺术家-专辑。
                                  LiteFlightFade(
                                    child: Text(
                                      key: flightKeys?.artist,
                                      subtitle,
                                      maxLines: 1,
                                      overflow: TextOverflow.ellipsis,
                                      style: TextStyle(
                                        color: palette.muted,
                                        fontSize: 12,
                                      ),
                                    ),
                                  ),
                                ],
                              ],
                            ),
                          ),
                          const SizedBox(width: 16),
                          // 参考图右上角扩散波标志的占位：纯白圆点，不接手势。
                          // Container(
                          //   key: const ValueKey<String>('lite-detail-orb'),
                          //   width: 36,
                          //   height: 36,
                          //   decoration: const BoxDecoration(
                          //     color: Colors.white,
                          //     shape: BoxShape.circle,
                          //   ),
                          // ),
                        ],
                      ),
                      SizedBox(
                        height: (constraints.maxHeight * .035).clamp(
                          18.0,
                          32.0,
                        ),
                      ),
                      Center(
                        // [flight] 共享元素一：封面（落点钥匙挂这里）。
                        child: LiteFlightFade(
                          child: LiteCover(
                            key: flightKeys?.cover,
                            cover: song.cover,
                            artCache: controller.artCache,
                            glyph: LiteGlyph.album,
                            dimension: coverSize,
                            // [cover] 详情页要原图：播放时已预热进缓存目录，
                            // 命中就不再下载。
                            source: LiteCoverSource.original,
                          ),
                        ),
                      ),
                      SizedBox(
                        height: (constraints.maxHeight * .024).clamp(
                          16.0,
                          28.0,
                        ),
                      ),
                      // [center] 歌词块在封面与进度条之间的剩余空间里垂直居中：
                      // 上下两个 Spacer 平分空隙，固定小间距只作最小呼吸位。
                      const Spacer(),
                      _LyricSummary(
                        controller: controller,
                        state: state,
                        available: showLyrics,
                        palette: palette,
                      ),
                      const Spacer(),
                      if (isCurrent) ...[
                        _SeekControl(controller: controller, state: state),
                        const SizedBox(height: 8),
                        Row(
                          mainAxisAlignment: MainAxisAlignment.center,
                          children: <Widget>[
                            _RoundAction(
                              glyph: LiteGlyph.previous,
                              onTap: controller.previous,
                            ),
                            const SizedBox(width: 24),
                            _RoundAction(
                              glyph: state.playing
                                  ? LiteGlyph.pause
                                  : LiteGlyph.play,
                              primary: true,
                              onTap: state.buffering
                                  ? null
                                  : onTogglePlay ?? controller.togglePlay,
                            ),
                            const SizedBox(width: 24),
                            _RoundAction(
                              glyph: LiteGlyph.next,
                              onTap: controller.next,
                            ),
                          ],
                        ),
                      ] else ...<Widget>[
                        Row(
                          mainAxisAlignment: MainAxisAlignment.center,
                          children: <Widget>[
                            const _RoundAction(
                              glyph: LiteGlyph.previous,
                              onTap: null,
                            ),
                            const SizedBox(width: 24),
                            _RoundAction(
                              glyph: LiteGlyph.play,
                              primary: true,
                              onTap: () => controller.openSong(song),
                            ),
                            const SizedBox(width: 24),
                            const _RoundAction(
                              glyph: LiteGlyph.next,
                              onTap: null,
                            ),
                          ],
                        ),
                      ],
                      if (isCurrent && state.playbackError.isNotEmpty)
                        Padding(
                          padding: const EdgeInsets.only(top: 8),
                          child: Text(
                            state.playbackError,
                            textAlign: TextAlign.center,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: TextStyle(
                              color: palette.muted,
                              fontSize: 11,
                            ),
                          ),
                        ),
                      SizedBox(
                        height: (constraints.maxHeight * .018).clamp(
                          12.0,
                          22.0,
                        ),
                      ),
                      _PlayerToolbar(
                        onOpenQueue: onOpenQueue,
                        queueMode: state.queueMode,
                        onOpenLoopMode: () =>
                            _chooseQueueMode(context, controller),
                        onOpenComments: onOpenComments == null
                            ? null
                            : () => onOpenComments!(song),
                        onOpenAudioSettings: onOpenAudioSettings,
                      ),
                    ],
                  ),
                ),
              ),
            ],
          );
        },
      );
    },
  );
}

/// 参考图封面下方的双行歌词摘要。
///
/// 第一行是当前句；第二行优先取该句翻译，没有翻译时取下一句原文。
/// 活动行只订阅 `lyricLineIndex` 窄通道，播放进度 tick 不会重建整页。
class _LyricSummary extends StatelessWidget {
  const _LyricSummary({
    required this.controller,
    required this.state,
    required this.available,
    required this.palette,
  });

  final BasicController controller;
  final BasicViewState state;
  final bool available;
  final LitePalette palette;

  @override
  Widget build(BuildContext context) {
    if (!available) {
      return const Text(
        '',
        key: ValueKey<String>('lite-lyric-message'),
      );
    }
    if (state.lyrics.isEmpty) {
      return Text(
        state.lyricMessage.isEmpty ? '暂无歌词' : state.lyricMessage,
        key: const ValueKey<String>('lite-lyric-message'),
        textAlign: TextAlign.center,
        maxLines: 1,
        overflow: TextOverflow.ellipsis,
        style: TextStyle(color: palette.muted, fontSize: 13),
      );
    }
    return ValueListenableBuilder<int>(
      valueListenable: controller.lyricLineIndex,
      builder: (BuildContext context, int activeLine, _) {
        final List<BasicLyricLine> lines = state.lyrics;
        final int resolved = activeLine >= 0 && activeLine < lines.length
            ? activeLine
            : (state.lyricIndex >= 0 && state.lyricIndex < lines.length
                  ? state.lyricIndex
                  : 0);
        final BasicLyricLine current = lines[resolved];
        final BasicLyricLine? next = resolved + 1 < lines.length
            ? lines[resolved + 1]
            : null;
        final String translation = current.translation.trim().isNotEmpty
            ? current.translation
            : (next?.text ?? '');
        return Column(
          crossAxisAlignment: CrossAxisAlignment.center,
          children: <Widget>[
            Text(
              current.text,
              key: const ValueKey<String>('lite-lyric-primary'),
              textAlign: TextAlign.center,
              maxLines: 1,
              overflow: TextOverflow.ellipsis,
              style: TextStyle(
                color: palette.ink,
                fontSize: 18,
                fontWeight: FontWeight.w600,
                height: 1.25,
              ),
            ),
            if (translation.isNotEmpty) ...<Widget>[
              const SizedBox(height: 7),
              Text(
                translation,
                key: const ValueKey<String>('lite-lyric-secondary'),
                textAlign: TextAlign.center,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
                style: TextStyle(
                  color: palette.muted,
                  fontSize: 13,
                  height: 1.25,
                ),
              ),
            ],
          ],
        );
      },
    );
  }
}

class _SeekControl extends StatefulWidget {
  const _SeekControl({required this.controller, required this.state});

  final BasicController controller;
  final BasicViewState state;

  @override
  State<_SeekControl> createState() => _SeekControlState();
}

class _SeekControlState extends State<_SeekControl> {
  double? _drag;

  @override
  Widget build(BuildContext context) {
    final BasicViewState state = widget.state;
    final bool buffering = state.buffering;
    // [perf] 进度只听窄通道（playbackPosition）：播放 tick 不再重建整个详情页，
    // 拖动条自己每 100ms 刷新一次。窄通道尚未同步过时回退发布态（测试假控制器）。
    return ValueListenableBuilder<({double positionMs, double durationMs})>(
      valueListenable: widget.controller.playbackPosition,
      builder: (context, progress, _) {
        final bool fresh = progress.durationMs > 0;
        final double durationMs = fresh
            ? progress.durationMs
            : state.durationMs;
        final double positionMs = fresh
            ? progress.positionMs
            : state.positionMs;
        final bool canSeek = durationMs > 0 && !buffering;
        final double fraction = durationMs > 0
            ? (positionMs / durationMs).clamp(0.0, 1.0)
            : 0.0;
        return Column(
          children: [
            SliderTheme(
              data: SliderTheme.of(context).copyWith(
                activeTrackColor: LitePalette.amber,
                inactiveTrackColor: LitePalette.of(context).line,
                thumbColor: LitePalette.of(context).ink,
                trackHeight: 2,
                trackShape: const RectangularSliderTrackShape(),
                thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 3),
                overlayShape: SliderComponentShape.noOverlay,
                tickMarkShape: SliderTickMarkShape.noTickMark,
              ),
              child: SizedBox(
                height: 28,
                child: Slider(
                  value: canSeek ? _drag ?? fraction : 0,
                  onChanged: canSeek
                      ? (value) => setState(() => _drag = value)
                      : null,
                  onChangeEnd: canSeek
                      ? (value) {
                          setState(() => _drag = null);
                          widget.controller.seekToFraction(value);
                        }
                      : null,
                  semanticFormatterCallback: (value) =>
                      _timeLabel(value * durationMs),
                ),
              ),
            ),
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                Text(
                  _timeLabel(positionMs),
                  style: TextStyle(
                    color: LitePalette.of(context).muted,
                    fontSize: 11,
                  ),
                ),
                Text(
                  _timeLabel(durationMs),
                  style: TextStyle(
                    color: LitePalette.of(context).muted,
                    fontSize: 11,
                  ),
                ),
              ],
            ),
          ],
        );
      },
    );
  }

  static String _timeLabel(double milliseconds) {
    final int seconds = milliseconds.isFinite && milliseconds > 0
        ? milliseconds ~/ 1000
        : 0;
    return '${seconds ~/ 60}:${(seconds % 60).toString().padLeft(2, '0')}';
  }
}

/// 循环模式弹窗：与队列页顶部模式签、实际播放顺序同一真值——读
/// [BasicViewState.queueMode] 高亮当前项，选择经 [BasicController.setQueueMode]
/// 落到 MusicPlayer.mode（navigate() 按它决定下一首），队列页签选中态随
/// 控制器通知自动同步。
Future<void> _chooseQueueMode(BuildContext context, BasicController controller) async {
  final String? selected = await showLiteDialog<String>(
    context: context,
    title: '循环模式',
    child: ListenableBuilder(
      listenable: controller,
      builder: (BuildContext context, _) {
        final String current = controller.state.queueMode;
        return Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            for (final MapEntry<String, String> entry
                in LiteQueuePage._modes.entries)
              Padding(
                padding: const EdgeInsets.only(bottom: 8),
                child: LiteChoiceBox(
                  label: entry.value,
                  selected: entry.key == current,
                  onTap: () => Navigator.pop(context, entry.key),
                ),
              ),
          ],
        );
      },
    ),
    actions: const <LiteDialogAction<String>>[LiteDialogAction<String>('取消', '')],
  );
  if (selected == null || selected.isEmpty) return;
  controller.setQueueMode(selected);
}

// [queue] 对应 Full `portrait_pages_queue.dart`。
class LiteQueuePage extends StatefulWidget {
  const LiteQueuePage({super.key, required this.controller});

  final BasicController controller;

  static const Map<String, String> _modes = {
    'off': '顺序播放',
    'all': '列表循环',
    'one': '单曲循环',
    'shuffle': '随机播放',
  };

  @override
  State<LiteQueuePage> createState() => _LiteQueuePageState();
}

class _LiteQueuePageState extends State<LiteQueuePage> {
  // [queue] 行高与 [LiteMediaRow] 的 minHeight 锁同（列表用 itemExtent 强制），
  // 保证「按行定位」的偏移换算精确。
  static const double _kRowExtent = 58;

  /// 打开队列页即定位到当前播放曲目（对应 Full 的「从当前行推算滚动位置、
  /// 当前行落在内容区顶部」）：留 80px 余量让上一行的尾巴可见；无当前项
  /// （-1）从顶部开始。播放中途切歌不跟随——只在打开时定位。
  late final ScrollController _scroll;

  // ---- [reorder] 长按拖拽重排（自实现：让位与落位全程跟手）----
  //
  // 不用 ReorderableListView：它的让位判定是「副本端缘越过相邻行中心」（约
  // 半行位移才开始让位），松手落位是「副本原地淡出 + 行瞬切」，都不跟手。
  // 这里改为：长按拾起后以**手指所在行**实时让位（零额外位移）；松手时
  // 副本从手指位置平滑滑回落点行，到位后再提交 moveQueueItem——提交后的
  // 布局位置与让位时的视觉位置完全一致（其它行零回弹），真身无缝接管。

  /// 被拖行 index；拖拽动画期间保持到提交（整行 Visibility 隐藏但 element
  /// 保留——LiteCover 不卸载、封面不重载；其它行让位不回弹）。
  int? _dragFrom;

  /// 让位落点行 = **副本行框**所在行（不是手指位置）：副本跟手指、洞跟
  /// 副本，两者永远对齐——松手时副本已在洞内，提交即落位、零位移。
  int? _gapIndex;

  /// 拖拽中的手指全局位置（自动滚动基准）。
  Offset? _dragPointer;

  /// 指针相对副本行框的纵向锚点 = SDK 的 dragStartPoint：由自定义
  /// [LongPressDraggable.dragAnchorStrategy] 在拖起瞬间记录（SDK 以「指针
  /// 按下点」调用它定位副本）。判定用同一锚点 → 与副本永远同位，不依赖
  /// update 事件的批次语义（首个 update 的 global/delta 语义随 SDK 批次
  /// 派发方式变化，不可作为锚定依据——实测按下后拖动时它携带的是当前
  /// 指针位置 + 累计 pending delta）。
  Offset? _dragAnchor;

  /// 真身行渲染快照：feedback 与落位显示「所见即所得」的一张纹理——
  /// 新建 LiteCover 即使缓存命中也要至少一帧占位块（解析是异步的），
  /// 那一帧就是拖起/落位时的封面闪烁；快照零加载。
  ui.Image? _dragSnapshot;

  /// 每行的 RepaintBoundary key（按歌曲身份稳定，供快照捕获）。
  final Map<String, GlobalKey> _rowBoundaryKeys = <String, GlobalKey>{};

  /// 拖到视口边缘时持续滚动（速度 ∝ 越界深度）。
  Timer? _autoScrollTimer;
  double _autoScrollSpeed = 0;

  /// 列表视口盒（行 index 换算 / 落点定位）。
  final GlobalKey _listKey = GlobalKey();

  @override
  void initState() {
    super.initState();
    final int index = widget.controller.state.queueIndex;
    final double offset = index > 0 ? index * _kRowExtent - 80.0 : 0.0;
    _scroll = ScrollController(initialScrollOffset: offset > 0 ? offset : 0.0);
  }

  @override
  void dispose() {
    _autoScrollTimer?.cancel();
    _dragSnapshot?.dispose();
    _scroll.dispose();
    super.dispose();
  }

  void _releaseSnapshot() {
    _dragSnapshot?.dispose();
    _dragSnapshot = null;
  }

  /// 捕获被拖行渲染快照（异步：下一帧起 feedback 用纹理显示）。
  void _captureSnapshot(String trackId) {
    final BuildContext? ctx = _rowBoundaryKeys[trackId]?.currentContext;
    final RenderRepaintBoundary? boundary =
        ctx?.findRenderObject() as RenderRepaintBoundary?;
    if (boundary == null || !boundary.hasSize) {
      return;
    }
    final double dpr = MediaQuery.devicePixelRatioOf(context);
    boundary
        .toImage(pixelRatio: dpr)
        .then<void>((ui.Image image) {
          if (!mounted) {
            image.dispose();
            return;
          }
          setState(() {
            _releaseSnapshot();
            _dragSnapshot = image;
          });
        })
        .catchError((Object _) {});
  }

  /// 长按拾起：隐藏被拖行（Visibility 保留 element）并捕获快照。
  /// 锚点已由 dragAnchorStrategy 在本回调之前记录（SDK 先算锚定再回调）。
  void _beginDrag(int index, SirenSong track) {
    setState(() {
      _dragFrom = index;
      _gapIndex = index;
      _releaseSnapshot();
    });
    _captureSnapshot(track.id);
  }

  /// 拖拽中：副本行框所在行即时让位（零阈值），并在视口边缘持续滚动。
  void _dragUpdate(DragUpdateDetails details) {
    _dragPointer = details.globalPosition;
    final int index = _rowIndexAt(details.globalPosition);
    if (index != _gapIndex) {
      setState(() => _gapIndex = index);
    }
    _updateAutoScroll(details.globalPosition);
  }

  /// 松手：副本与「洞」已对齐（判定走副本行框），feedback 移除与真身
  /// 恢复在同帧同位置发生——直接提交，零位移零闪烁。
  void _finishDrag(Offset _) {
    _autoScrollTimer?.cancel();
    _autoScrollTimer = null;
    if (_dragFrom == null) {
      return; // onDragEnd 与 onDraggableCanceled 双到时幂等。
    }
    final int? from = _dragFrom;
    final int? to = _gapIndex;
    if (from != null && to != null && from != to) {
      widget.controller.moveQueueItem(from, to);
    }
    setState(() {
      _dragFrom = null;
      _gapIndex = null;
      _dragAnchor = null;
      _releaseSnapshot();
    });
  }

  /// 副本行框中心所在的行 index（越界收拢到首尾行）。用中心而非上缘：
  /// 指针累计恰好整行时浮点边界不至于掉进相邻行。副本行框 top = 指针
  /// y − 锚点（锚点见 [_dragAnchor]，与 SDK 副本同款换算）。
  int _rowIndexAt(Offset pointer) {
    final RenderBox? box =
        _listKey.currentContext?.findRenderObject() as RenderBox?;
    if (box == null || !box.hasSize || _dragFrom == null) {
      return _gapIndex ?? _dragFrom ?? 0;
    }
    // 副本 top（全局）→ 视口局部必须走完整逆变换（globalToLocal）：显示
    // 缩放 ≠100% 时，「两全局原点相减」得到的是**缩放单位**的距离，与
    // scroll.offset（局部单位）混算会把判定行系统性压低——设备 125% 缩放
    // 下中段拖动偏 1~2 行的来源。
    final double localTop = box
        .globalToLocal(Offset(0, pointer.dy - (_dragAnchor?.dy ?? 0.0)))
        .dy;
    final int count = widget.controller.state.queue.length;
    final int index =
        ((localTop + _kRowExtent / 2 + _scroll.offset) / _kRowExtent).floor();
    return index.clamp(0, count - 1);
  }

  /// 视口边缘自动滚动：进入上下 80px 缓冲带后按越界深度线性加速。
  void _updateAutoScroll(Offset global) {
    final RenderBox? box =
        _listKey.currentContext?.findRenderObject() as RenderBox?;
    if (box == null || !box.hasSize) {
      return;
    }
    final double localY = box.globalToLocal(global).dy;
    const double edge = 80;
    double speed = 0;
    if (localY < edge) {
      speed = -(edge - localY) * 4;
    } else if (localY > box.size.height - edge) {
      speed = (localY - (box.size.height - edge)) * 4;
    }
    if (speed == 0) {
      _autoScrollTimer?.cancel();
      _autoScrollTimer = null;
      return;
    }
    _autoScrollSpeed = speed;
    _autoScrollTimer ??= Timer.periodic(const Duration(milliseconds: 16), (_) {
      final double max = _scroll.position.maxScrollExtent;
      final double target = (_scroll.offset + _autoScrollSpeed * 0.016).clamp(
        0.0,
        math.max(0.0, max),
      );
      if (target != _scroll.offset) {
        _scroll.jumpTo(target);
        final Offset? pointer = _dragPointer;
        if (pointer != null) {
          // 滚动改变行与副本的相对位置：重算让位落点。
          final int index = _rowIndexAt(pointer);
          if (index != _gapIndex && mounted) {
            setState(() => _gapIndex = index);
          }
        }
      } else {
        _autoScrollTimer?.cancel();
        _autoScrollTimer = null;
      }
    });
  }

  /// 让位位移：落点在下方时，被拖行与落点之间的行上移一格；反之同理。
  double _rowShift(int index) {
    final int? dragging = _dragFrom;
    final int? gap = _gapIndex;
    if (dragging == null ||
        gap == null ||
        index == dragging ||
        dragging == gap) {
      return 0;
    }
    if (gap > dragging && index > dragging && index <= gap) {
      return -_kRowExtent;
    }
    if (gap < dragging && index >= gap && index < dragging) {
      return _kRowExtent;
    }
    return 0;
  }

  /// 拖拽浮起副本：真身渲染快照（所见即所得，零加载零闪烁）；
  /// 快照未就绪或捕获失败时回退到行组件（封面瞬显）。
  Widget _rowProxy(BuildContext context, SirenSong track, bool isCurrent) {
    final double width = MediaQuery.of(context).size.width;
    final ui.Image? snapshot = _dragSnapshot;
    final Widget body = snapshot != null
        ? RawImage(
            image: snapshot,
            width: width,
            height: _kRowExtent,
            fit: BoxFit.cover,
          )
        : LiteMediaRow(
            title: track.title,
            subtitle: liteSongSubtitle(track.artist, track.album),
            cover: track.cover,
            artCache: widget.controller.artCache,
            glyph: isCurrent ? LiteGlyph.play : LiteGlyph.music,
            leadingInset: 9,
            highlight: isCurrent,
            coverInstant: true,
            onOpen: () {},
          );
    return RepaintBoundary(
      child: Material(
        color: LitePalette.of(context).paper,
        elevation: 7,
        shadowColor: Colors.black26,
        child: SizedBox(width: width, height: _kRowExtent, child: body),
      ),
    );
  }

  /// 可拖拽的行：长按拾起（child 相对锚定 → 副本出生即在原位、跟手无跳变）。
  /// 被拖行在拖拽期间到落位提交前由 child 内的 Visibility 隐藏——**Visibility
  /// 必须恒定存在于树中、只切换 visible 参数**：把 Visibility 包到 Draggable
  /// 外面会在拖拽启动后的 rebuild 中改变子树类型，Draggable element 被重建、
  /// drag 当场中断。
  Widget _draggableRow(
    BuildContext context,
    int index,
    SirenSong track,
    bool isCurrent,
    Widget row,
  ) {
    return LongPressDraggable<SirenSong>(
      data: track,
      // [reorder] 锚定与判定同源：SDK 以「指针按下点」调用本策略计算副本
      // 的 dragStartPoint，这里顺手记录同一值供 [_rowIndexAt] 使用——判定
      // 行框与跟手副本永远同锚（不依赖 update 事件的批次语义）。
      dragAnchorStrategy:
          (Draggable<Object> draggable, BuildContext ctx, Offset position) {
            final RenderBox box = ctx.findRenderObject()! as RenderBox;
            final Offset anchor = box.globalToLocal(position);
            _dragAnchor = anchor;
            return anchor;
          },
      onDragStarted: () => _beginDrag(index, track),
      onDragUpdate: _dragUpdate,
      onDragEnd: (DraggableDetails details) => _finishDrag(details.offset),
      onDraggableCanceled: (Velocity velocity, Offset offset) =>
          _finishDrag(offset),
      feedback: _rowProxy(context, track, isCurrent),
      child: Visibility(
        visible: index != _dragFrom,
        maintainSize: true,
        maintainState: true,
        maintainAnimation: true,
        child: RepaintBoundary(
          key: _rowBoundaryKeys.putIfAbsent(track.id, () => GlobalKey()),
          child: row,
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: widget.controller,
    builder: (context, child) {
      final BasicController controller = widget.controller;
      final BasicViewState state = controller.state;
      return Column(
        children: [
          LitePageHeading(
            title: '播放队列',
            index: 'QU',
            caption: 'QUEUE / ${state.queue.length.toString().padLeft(2, '0')}',
          ),
          LiteSegmentedTabs(
            items: <LiteTabItem>[
              for (final MapEntry<String, String> entry
                  in LiteQueuePage._modes.entries)
                LiteTabItem(entry.value, entry.key),
            ],
            selected: state.queueMode,
            onSelected: (Object value) =>
                controller.setQueueMode(value as String),
            onDoubleTap: (Object value) => liteScrollToTop(
              _scroll,
              target: 'queue',
              rows: state.queue.length,
            ),
          ),
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 8, 20, 0),
            child: Align(
              alignment: AlignmentDirectional.centerEnd,
              child: LiteTerminalButton(
                // [queue] 「清空」= 停止当前曲目并清空整条队列（不再保留
                // 正在播放的一首）；空队列时置灰。
                label: '清空',
                onPressed: state.queue.isNotEmpty
                    ? controller.clearQueue
                    : null,
              ),
            ),
          ),
          Expanded(
            child: state.queue.isEmpty
                ? ListView(
                    controller: _scroll,
                    physics: const AlwaysScrollableScrollPhysics(
                      parent: LiteScrollPhysics(),
                    ),
                    children: const <Widget>[
                      SizedBox(
                        height: 240,
                        child: Center(child: Text('播放队列为空')),
                      ),
                    ],
                  )
                : ListView.builder(
                    key: _listKey,
                    controller: _scroll,
                    physics: const AlwaysScrollableScrollPhysics(
                      parent: LiteScrollPhysics(),
                    ),
                    // [queue] 行高锁定：与 _kRowExtent 一致，定位换算精确；
                    // 不用 PageStorage——「每次打开定位到当前曲」优先于
                    // 恢复上次滚动位置。
                    itemExtent: _kRowExtent,
                    // [detail] 全屏详情无底部浮层，只留滚动收尾余量。
                    padding: const EdgeInsets.only(
                      bottom: liteDetailBottomInset,
                    ),
                    itemCount: state.queue.length,
                    itemBuilder: (context, index) {
                      final SirenSong track = state.queue[index];
                      final bool isCurrent = index == state.queueIndex;
                      final Widget row = LiteMediaRow(
                        key: ValueKey<String>('queue-row-${track.id}'),
                        title: track.title,
                        subtitle: liteSongSubtitle(track.artist, track.album),
                        cover: track.cover,
                        artCache: controller.artCache,
                        glyph: isCurrent ? LiteGlyph.play : LiteGlyph.music,
                        // [queue] 封面左侧加 9px 间距（高亮行凸起底色不贴边）。
                        leadingInset: 9,
                        // [queue] 正在播放的曲目高亮（整行底色 + 标题强调）。
                        highlight: isCurrent,
                        onOpen: () => controller.playQueueIndex(index),
                        trailing: InkWell(
                          onTap: isCurrent
                              ? null
                              : () => controller.removeFromQueue(index),
                          child: Padding(
                            padding: const EdgeInsets.all(9),
                            child: LiteIcon(
                              isCurrent ? LiteGlyph.play : LiteGlyph.close,
                              size: 17,
                              color: LitePalette.of(context).muted,
                            ),
                          ),
                        ),
                      );
                      // [reorder] 让位位移用 Transform 直读（无隐式动画
                      // 首帧）：AnimatedSlide 的隐式动画在提交帧会先渲染
                      // begin（旧偏移）再滑向 0 —— Duration.zero 也逃不掉
                      // 那一帧。让位瞬切跟手，落位提交帧同帧归零。
                      // 被拖行的隐藏在 _draggableRow 的 Visibility 内（结构
                      // 稳定），行 key 让封面 element 随歌曲身份跨行复用。
                      return Transform.translate(
                        key: ValueKey<String>('queue-${track.id}'),
                        offset: Offset(0, _rowShift(index)),
                        child: _draggableRow(
                          context,
                          index,
                          track,
                          isCurrent,
                          row,
                        ),
                      );
                    },
                  ),
          ),
        ],
      );
    },
  );
}

class _RoundAction extends StatelessWidget {
  const _RoundAction({
    required this.glyph,
    required this.onTap,
    this.primary = false,
  });

  final LiteGlyph glyph;
  final VoidCallback? onTap;
  final bool primary;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return InkWell(
      onTap: onTap,
      customBorder: const CircleBorder(),
      child: Container(
        width: primary ? 58 : 46,
        height: primary ? 58 : 46,
        margin: const EdgeInsets.all(7),
        decoration: BoxDecoration(
          shape: BoxShape.circle,
          border: Border.all(
            color: primary ? palette.ink : palette.line,
            width: primary ? 1.2 : .8,
          ),
          color: primary ? palette.surface : Colors.transparent,
        ),
        alignment: Alignment.center,
        child: LiteIcon(
          glyph,
          size: primary ? 27 : 21,
          color: onTap == null ? palette.muted : palette.ink,
        ),
      ),
    );
  }
}

/// 播放详情最底部五项工具入口：循环模式、评论、高级音频设置、播放队列、
/// 歌词。当前接线循环模式、评论、高级音频设置与播放队列；歌词先落图标
/// 样式，手势留空待接。
class _PlayerToolbar extends StatelessWidget {
  const _PlayerToolbar({
    required this.onOpenQueue,
    required this.queueMode,
    this.onOpenLoopMode,
    this.onOpenComments,
    this.onOpenAudioSettings,
  });

  final VoidCallback? onOpenQueue;
  final VoidCallback? onOpenLoopMode;

  /// 评论入口（已绑定当前曲目；无控制器时为 null，无手势）。
  final VoidCallback? onOpenComments;

  /// 高级音频设置入口。
  final VoidCallback? onOpenAudioSettings;

  /// 当前播放模式（state.queueMode）：决定循环图标形状与语义标签。
  final String queueMode;

  /// 循环模式 → 图标：随当前模式切换，与弹窗、队列页签同一真值。
  /// 图标取自 lucide_icons（包内自带 Lucide 字体，不依赖 MaterialIcons）。
  static const Map<String, IconData> _modeIcons = <String, IconData>{
    'off': LucideIcons.arrowRight,
    'all': LucideIcons.repeat,
    'one': LucideIcons.repeat1,
    'shuffle': LucideIcons.shuffle,
  };

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Container(
      height: 72,
      decoration: BoxDecoration(
        border: Border(top: BorderSide(color: palette.line, width: .7)),
      ),
      child: Column(
        children: <Widget>[
          Expanded(
            child: Row(
              children: <Widget>[
                Expanded(
                  child: _ToolbarEntry(
                    key: const ValueKey<String>('lite-toolbar-loop'),
                    icon: _modeIcons[queueMode] ?? LucideIcons.repeat,
                    label:
                        '循环模式：${LiteQueuePage._modes[queueMode] ?? queueMode}',
                    onTap: onOpenLoopMode,
                  ),
                ),
                Expanded(
                  child: _ToolbarEntry(
                    key: const ValueKey<String>('lite-toolbar-comment'),
                    icon: LucideIcons.messageSquare,
                    label: '打开评论页面',
                    onTap: onOpenComments,
                  ),
                ),
                Expanded(
                  child: _ToolbarEntry(
                    key: const ValueKey<String>('lite-toolbar-audio-settings'),
                    icon: LucideIcons.slidersHorizontal,
                    label: '打开高级音频设置',
                    onTap: onOpenAudioSettings,
                  ),
                ),
                Expanded(
                  child: _ToolbarEntry(
                    key: const ValueKey<String>('lite-open-queue'),
                    icon: LucideIcons.listMusic,
                    label: '播放列表',
                    onTap: onOpenQueue,
                  ),
                ),
                const Expanded(
                  child: _ToolbarEntry(
                    key: ValueKey<String>('lite-toolbar-lyrics'),
                    icon: LucideIcons.alignLeft,
                    label: '歌词',
                  ),
                ),
              ],
            ),
          ),
          const Padding(
            padding: EdgeInsets.only(bottom: 6),
            child: Text(
              'RHINE',
              style: TextStyle(
                fontSize: 10,
                color: LitePalette.amber,
                letterSpacing: .8,
              ),
            ),
          ),
        ],
      ),
    );
  }
}

/// 工具栏单项：图标居中，手势未接时同样以正常色呈现（仅无响应）。
/// 工具栏单项：图标居中，手势未接时同样以正常色呈现（仅无响应）。
/// [kEntryIconSize] 较常规图标大 10%。
class _ToolbarEntry extends StatelessWidget {
  const _ToolbarEntry({
    required this.icon,
    required this.label,
    this.onTap,
    super.key,
  });

  static const double kEntryIconSize = 22;

  final IconData icon;
  final String label;
  final VoidCallback? onTap;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Semantics(
      button: true,
      label: label,
      child: InkWell(
        onTap: onTap,
        child: Center(
          child: Icon(icon, size: kEntryIconSize, color: palette.ink),
        ),
      ),
    );
  }
}
