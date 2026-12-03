// [file] lite_player_bar.dart - 区块索引: [bar] [layout] [actions]
import 'package:flutter/material.dart';
import 'package:flutter/foundation.dart';

import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import 'lite_controls.dart';
import 'lite_frosted.dart';
import 'lite_media_row.dart';

// [player] 对应 Full `portrait_layout.dart` 的播放条。
class LitePlayerBar extends StatelessWidget {
  const LitePlayerBar({
    super.key,
    required this.controller,
    required this.onTrack,
    required this.onQueue,
  });

  final BasicController controller;
  final ValueChanged<SirenSong> onTrack;
  final VoidCallback onQueue;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: controller,
    builder: (context, child) {
      if (kDebugMode) LitePerfMonitor.count('player_bar_build');
      final BasicViewState state = controller.state;
      if (state.queue.isEmpty) return const SizedBox.shrink();
      final SirenSong? track = state.playingTrack;
      final LitePalette palette = LitePalette.of(context);
      // [frost] 条子浮在页面内容之上（见 lite_shell），所以这层磨砂下面是
      // 真的列表像素：滚动时行会从条子后面糊过去。
      return Material(
        type: MaterialType.transparency,
        child: RepaintBoundary(
          child: LiteFrostedPanel(
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                // [frost] 进度线独立成层：播放 ticker 每 100ms 改一次 value，
                // 不加边界的话每次都把磨砂面板的层划伤，BackdropFilter 跟着重糊。
                // [perf] 进度线只听窄通道（playbackPosition），不再随外层
                // ListenableBuilder 每 100ms 重建整条 bar。
                RepaintBoundary(
                  child:
                      ValueListenableBuilder<
                        ({double positionMs, double durationMs})
                      >(
                        valueListenable: controller.playbackPosition,
                        builder: (context, progress, _) {
                          final double fraction = progress.durationMs > 0
                              ? (progress.positionMs / progress.durationMs)
                                    .clamp(0.0, 1.0)
                              : 0;
                          return LinearProgressIndicator(
                            value: fraction,
                            minHeight: 2,
                            color: LitePalette.amber,
                            backgroundColor: palette.line.withValues(alpha: .5),
                            semanticsLabel: '播放进度',
                          );
                        },
                      ),
                ),
                SizedBox(
                  height: litePlayerBarInset - 2,
                  child: Row(
                    children: [
                      Expanded(
                        child: InkWell(
                          onTap: track == null ? null : () => onTrack(track),
                          child: Padding(
                            padding: const EdgeInsetsDirectional.fromSTEB(
                              20,
                              7,
                              8,
                              7,
                            ),
                            child: Row(
                              children: [
                                LiteCover(
                                  cover: track?.cover ?? '',
                                  artCache: controller.artCache,
                                  glyph: LiteGlyph.music,
                                  dimension: 38,
                                ),
                                const SizedBox(width: 10),
                                Expanded(
                                  child: Column(
                                    crossAxisAlignment:
                                        CrossAxisAlignment.start,
                                    children: [
                                      Text(
                                        track?.title ?? '当前没有播放曲目',
                                        maxLines: 1,
                                        overflow: TextOverflow.ellipsis,
                                        style: TextStyle(
                                          color: palette.ink,
                                          fontSize: 13,
                                          fontWeight: FontWeight.w600,
                                        ),
                                      ),
                                      if (track != null &&
                                          track.artist.isNotEmpty) ...[
                                        const SizedBox(height: 2),
                                        Text(
                                          track.artist,
                                          maxLines: 1,
                                          overflow: TextOverflow.ellipsis,
                                          style: TextStyle(
                                            color: palette.muted,
                                            fontSize: 9,
                                          ),
                                        ),
                                      ],
                                    ],
                                  ),
                                ),
                              ],
                            ),
                          ),
                        ),
                      ),
                      _PlayerBarAction(
                        tooltip: state.playing ? '暂停' : '播放',
                        glyph: state.playing ? LiteGlyph.pause : LiteGlyph.play,
                        onTap: state.buffering || track == null
                            ? null
                            : controller.togglePlay,
                        primary: true,
                      ),
                      _PlayerBarAction(
                        tooltip: '下一首',
                        glyph: LiteGlyph.next,
                        onTap: controller.next,
                      ),
                      _PlayerBarAction(
                        tooltip: '播放队列',
                        glyph: LiteGlyph.queue,
                        onTap: onQueue,
                      ),
                      const SizedBox(width: 12),
                    ],
                  ),
                ),
              ],
            ),
          ),
        ),
      );
    },
  );
}

class _PlayerBarAction extends StatelessWidget {
  const _PlayerBarAction({
    required this.glyph,
    required this.tooltip,
    required this.onTap,
    this.primary = false,
  });

  final LiteGlyph glyph;
  final String tooltip;
  final VoidCallback? onTap;
  final bool primary;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Tooltip(
      message: tooltip,
      child: InkWell(
        onTap: onTap,
        customBorder: const CircleBorder(),
        child: Container(
          width: 43,
          height: 43,
          margin: const EdgeInsetsDirectional.only(start: 5),
          decoration: primary
              ? BoxDecoration(
                  shape: BoxShape.circle,
                  border: Border.all(color: palette.ink, width: 1),
                )
              : null,
          alignment: Alignment.center,
          child: LiteIcon(
            glyph,
            size: primary ? 22 : 20,
            color: onTap == null ? palette.muted : palette.ink,
          ),
        ),
      ),
    );
  }
}
