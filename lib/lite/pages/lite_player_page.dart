// [file] lite_player_page.dart - 区块索引: [detail] [queue] [seek]
import 'package:flutter/material.dart';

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
    this.onOpenMv,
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

  /// 打开关联 MV；回调携带**页面当前显示**的那首曲（跟随模式下是正在播的）。
  final ValueChanged<SirenSong>? onOpenMv;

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
      final LitePalette palette = LitePalette.of(context);
      return ListView(
        key: PageStorageKey<String>('lite-song-${song.id}'),
        physics: const AlwaysScrollableScrollPhysics(
          parent: LiteScrollPhysics(),
        ),
        // [detail] 全屏详情无底部浮层，只留滚动收尾余量。
        padding: const EdgeInsets.only(bottom: liteDetailBottomInset),
        children: [
          LitePageHeading(
            title: '曲目详情',
            index: 'TR',
            caption: 'TRACK / PLAYBACK',
          ),
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 24, 20, 0),
            child: Center(
              // [flight] 共享元素一：封面（落点钥匙挂这里，交接前藏在副本下）。
              child: LiteFlightFade(
                child: LiteCover(
                  key: flightKeys?.cover,
                  cover: song.cover,
                  artCache: controller.artCache,
                  glyph: LiteGlyph.album,
                  dimension: 210,
                  // [cover] 详情页要原图：播放时已预热进缓存目录，命中就不再下载。
                  source: LiteCoverSource.original,
                ),
              ),
            ),
          ),
          const SizedBox(height: 20),
          // [flight] 共享元素二：标题。
          LiteFlightFade(
            child: Text(
              key: flightKeys?.title,
              song.title,
              textAlign: TextAlign.center,
              style: TextStyle(
                color: palette.ink,
                fontSize: 24,
                fontWeight: FontWeight.w600,
              ),
            ),
          ),
          if (song.artist.isNotEmpty || song.album.isNotEmpty)
            // [flight] 共享元素三：艺术家-专辑。
            LiteFlightFade(
              child: Text(
                key: flightKeys?.artist,
                liteSongSubtitle(song.artist, song.album),
                textAlign: TextAlign.center,
                style: TextStyle(color: palette.muted, fontSize: 11),
              ),
            ),
          Row(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              if (isCurrent)
                _RoundAction(
                  glyph: LiteGlyph.previous,
                  onTap: controller.previous,
                ),
              _RoundAction(
                glyph: isCurrent && state.playing
                    ? LiteGlyph.pause
                    : LiteGlyph.play,
                primary: true,
                onTap: isCurrent
                    ? (state.buffering ? null : controller.togglePlay)
                    : () => controller.openSong(song),
              ),
              if (isCurrent)
                _RoundAction(glyph: LiteGlyph.next, onTap: controller.next),
              if (controller.collectionsWritable ||
                  controller.remoteSearchActive)
                _RoundAction(
                  glyph: LiteGlyph.plus,
                  onTap: () async {
                    final String status = await controller.toggleLiked(song.id);
                    if (context.mounted && status.isNotEmpty) {
                      ScaffoldMessenger.of(context)
                          .showSnackBar(SnackBar(content: Text(status)));
                    }
                  },
                ),
              if (onOpenMv != null)
                _RoundAction(
                  glyph: LiteGlyph.play,
                  onTap: () => onOpenMv!(song),
                ),
            ],
          ),
          if (onOpenMv != null)
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 4, 20, 0),
              child: LiteTerminalButton(
                label: '关联 MV',
                icon: LiteGlyph.play,
                onPressed: () => onOpenMv!(song),
              ),
            ),
          if (isCurrent) _SeekControl(controller: controller, state: state),
          if (isCurrent && state.playbackError.isNotEmpty)
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 20),
              child: Text(
                state.playbackError,
                style: TextStyle(color: palette.muted),
              ),
            ),
          if (showLyrics && state.lyrics.isNotEmpty) ...[
            const SizedBox(height: 12),
            const LiteSectionHeading(
              index: 'LY',
              title: '歌词',
              caption: 'LYRICS',
            ),
            // [perf] 高亮行只听窄通道（lyricLineIndex）：活动行切换时只重建
            // 这一段歌词列，不再随播放 tick 重建整个详情页。
            ValueListenableBuilder<int>(
              valueListenable: controller.lyricLineIndex,
              builder: (context, activeLine, _) => Column(
                children: [
                  for (final (int index, BasicLyricLine line)
                      in state.lyrics.indexed)
                    Padding(
                      padding: const EdgeInsets.symmetric(
                        horizontal: 20,
                        vertical: 5,
                      ),
                      child: Text(
                        line.translation.isEmpty
                            ? line.text
                            : '${line.text}\n${line.translation}',
                        style: index == activeLine
                            ? TextStyle(
                                color: LitePalette.amber,
                                fontSize: 13,
                                fontWeight: FontWeight.w600,
                              )
                            : TextStyle(color: palette.ink, fontSize: 12),
                      ),
                    ),
                ],
              ),
            ),
          ] else if (showLyrics && state.lyricMessage.isNotEmpty)
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 20),
              child: Text(
                state.lyricMessage,
                style: TextStyle(color: palette.muted),
              ),
            ),
        ],
      );
    },
  );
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
                overlayShape: SliderComponentShape.noOverlay,
              ),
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
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                Text(_timeLabel(positionMs)),
                Text(_timeLabel(durationMs)),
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

  @override
  void initState() {
    super.initState();
    final int index = widget.controller.state.queueIndex;
    final double offset = index > 0 ? index * _kRowExtent - 80.0 : 0.0;
    _scroll = ScrollController(initialScrollOffset: offset > 0 ? offset : 0.0);
  }

  @override
  void dispose() {
    _scroll.dispose();
    super.dispose();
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
                      return LiteMediaRow(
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
