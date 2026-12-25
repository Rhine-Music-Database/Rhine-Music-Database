// [file] lite_mv_player.dart - 区块索引: [mv] [layout] [controls]
import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:material_ui/material_ui.dart';
import 'package:video_player/video_player.dart';

import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../../domain/mv/mv_controller.dart';
import '../../provider/provider_gateway.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import '../widgets/lite_controls.dart';

// [mv] 解码/播放交给 `video_player`；此处只负责终端外壳和音画协同。
class LiteMvPage extends StatefulWidget {
  const LiteMvPage({
    super.key,
    required this.controller,
    required this.mv,
    required this.state,
    required this.song,
    required this.onClose,
  });

  final BasicController controller;
  final MvController mv;
  final ValueListenable<MvState> state;
  final SirenSong song;
  final VoidCallback onClose;

  @override
  State<LiteMvPage> createState() => _LiteMvPageState();
}

class _LiteMvPageState extends State<LiteMvPage> {
  Timer? _sync;

  @override
  void initState() {
    super.initState();
    if (kDebugMode) LitePerfMonitor.count('mv_open');
    unawaited(widget.mv.refresh(trackId: widget.song.id, force: true));
    _sync = Timer.periodic(const Duration(milliseconds: 250), (_) {
      widget.mv.syncToMusic(
        widget.controller.state.positionMs,
        playing: widget.controller.state.playing,
      );
    });
  }

  @override
  void dispose() {
    _sync?.cancel();
    widget.mv.close();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => ValueListenableBuilder<MvState>(
    valueListenable: widget.state,
    builder: (BuildContext context, MvState mvState, Widget? child) {
      if (kDebugMode) LitePerfMonitor.count('mv_state_build');
      final ProviderMvTrack? track = mvState.track;
      if (track != null && track.url.isNotEmpty) {
        return ListenableBuilder(
          listenable: widget.controller,
          builder: (BuildContext context, Widget? child) => _LiteMvVideo(
            track: track,
            title: widget.song.title,
            status: mvState.status,
            targetPositionMs: () => widget.mv.videoPositionMs,
            offsetMs: widget.mv.offset,
            playing: widget.controller.state.playing,
            onClose: widget.onClose,
            onOffset: widget.mv.adjustOffset,
            onSync: () => widget.mv.syncToMusic(
              widget.controller.state.positionMs,
              playing: widget.controller.state.playing,
            ),
          ),
        );
      }
      return _MvStatusPage(
        state: mvState,
        mv: widget.mv,
        song: widget.song,
        onClose: widget.onClose,
      );
    },
  );
}

class _MvStatusPage extends StatelessWidget {
  const _MvStatusPage({
    required this.state,
    required this.mv,
    required this.song,
    required this.onClose,
  });

  final MvState state;
  final MvController mv;
  final SirenSong song;
  final VoidCallback onClose;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return ListView(
      physics: const AlwaysScrollableScrollPhysics(parent: LiteScrollPhysics()),
      padding: EdgeInsets.zero,
      children: <Widget>[
        LitePageHeading(
          title: '关联 MV',
          index: 'MV',
          caption: 'VIDEO / ${song.title}',
          trailing: Tooltip(
            message: '关闭 MV',
            child: InkWell(
              onTap: onClose,
              child: Padding(
                padding: const EdgeInsets.all(8),
                child: LiteIcon(LiteGlyph.close, size: 20, color: palette.ink),
              ),
            ),
          ),
        ),
        Padding(
          padding: const EdgeInsets.fromLTRB(20, 24, 20, 0),
          child: LiteSurfaceCard(
            accent: true,
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: <Widget>[
                Text(
                  state.status.isEmpty ? '正在查找关联 MV…' : state.status,
                  style: TextStyle(color: palette.ink, fontSize: 13),
                ),
                const SizedBox(height: 14),
                Row(
                  children: <Widget>[
                    LiteTerminalButton(
                      label: state.auto ? '自动查找：开启' : '自动查找：关闭',
                      onPressed: () => mv.setAuto(!state.auto),
                    ),
                    const SizedBox(width: 8),
                    LiteTerminalButton(
                      label: '重试',
                      onPressed: () =>
                          mv.refresh(trackId: song.id, force: true),
                    ),
                  ],
                ),
              ],
            ),
          ),
        ),
        if (state.hasVersions) ...<Widget>[
          const LiteSectionHeading(
            index: 'VE',
            title: '视频版本',
            caption: 'VERSIONS',
          ),
          if (state.versionStatus.isNotEmpty)
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 20),
              child: Text(
                state.versionStatus,
                style: TextStyle(color: palette.muted, fontSize: 10),
              ),
            ),
          for (final ProviderMvVersion version in state.versions)
            LiteSettingRow(
              title: version.title,
              subtitle: version.artist,
              value: version.id,
              onTap: () => mv.selectVersion(version.id),
            ),
        ],
      ],
    );
  }
}

class _LiteMvVideo extends StatefulWidget {
  const _LiteMvVideo({
    required this.track,
    required this.title,
    required this.status,
    required this.targetPositionMs,
    required this.offsetMs,
    required this.playing,
    required this.onClose,
    required this.onOffset,
    required this.onSync,
  });

  final ProviderMvTrack track;
  final String title;
  final String status;

  /// 取**当前**对齐目标的活值：窄通知开启后播放 tick 不再触发重建，
  /// 500ms 对齐计时器必须在回调时读实时值，而不是 build 时捕获的快照。
  final double Function() targetPositionMs;
  final int offsetMs;
  final bool playing;
  final VoidCallback onClose;
  final ValueChanged<int> onOffset;
  final VoidCallback onSync;

  @override
  State<_LiteMvVideo> createState() => _LiteMvVideoState();
}

class _LiteMvVideoState extends State<_LiteMvVideo> {
  VideoPlayerController? _player;
  Timer? _alignTimer;
  String _error = '';
  bool _ready = false;

  @override
  void initState() {
    super.initState();
    unawaited(_open());
    _alignTimer = Timer.periodic(
      const Duration(milliseconds: 500),
      (_) => _align(force: false),
    );
  }

  @override
  void didUpdateWidget(covariant _LiteMvVideo oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.track.url != widget.track.url) {
      unawaited(_open());
    } else if (oldWidget.playing != widget.playing) {
      _applyPlaying();
    }
  }

  @override
  void dispose() {
    _alignTimer?.cancel();
    final VideoPlayerController? player = _player;
    _player = null;
    if (player != null) unawaited(player.dispose());
    super.dispose();
  }

  Future<void> _open() async {
    final VideoPlayerController? previous = _player;
    _player = null;
    if (previous != null) unawaited(previous.dispose());
    if (mounted) {
      setState(() {
        _ready = false;
        _error = '';
      });
    }
    final VideoPlayerController player = VideoPlayerController.networkUrl(
      Uri.parse(widget.track.url),
    );
    _player = player;
    try {
      await player.initialize();
      await player.setVolume(0);
      await player.setLooping(false);
      _align(force: true);
      _applyPlaying();
      if (!mounted || _player != player) return;
      setState(() => _ready = true);
    } on Object catch (error) {
      if (!mounted || _player != player) return;
      setState(() => _error = '视频解码失败：$error');
    }
  }

  void _applyPlaying() {
    final VideoPlayerController? player = _player;
    if (player == null || !player.value.isInitialized) return;
    if (widget.playing) {
      unawaited(player.play());
    } else {
      unawaited(player.pause());
    }
  }

  void _align({required bool force}) {
    final VideoPlayerController? player = _player;
    if (player == null || !player.value.isInitialized) return;
    final Duration target = Duration(
      milliseconds: (widget.targetPositionMs() + widget.offsetMs).round().clamp(
        0,
        1 << 31,
      ),
    );
    final Duration duration = player.value.duration;
    final Duration clamped = target > duration ? duration : target;
    final int drift = (player.value.position - clamped).inMilliseconds.abs();
    if (force || drift > 400) {
      unawaited(player.seekTo(clamped));
    }
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final VideoPlayerController? player = _player;
    final bool showVideo =
        _ready && player != null && player.value.isInitialized;
    return ColoredBox(
      color: const Color(0xff080c09),
      child: SafeArea(
        child: Stack(
          fit: StackFit.expand,
          children: <Widget>[
            Center(
              child: showVideo
                  ? AspectRatio(
                      aspectRatio: player.value.aspectRatio <= 0
                          ? 16 / 9
                          : player.value.aspectRatio,
                      child: VideoPlayer(player),
                    )
                  : Padding(
                      padding: const EdgeInsets.all(24),
                      child: Text(
                        _error.isNotEmpty ? _error : '正在载入 MV…',
                        textAlign: TextAlign.center,
                        style: TextStyle(color: palette.muted, fontSize: 12),
                      ),
                    ),
            ),
            Positioned(
              left: 0,
              right: 0,
              top: 0,
              child: Container(
                padding: const EdgeInsets.fromLTRB(12, 8, 12, 16),
                decoration: const BoxDecoration(
                  gradient: LinearGradient(
                    begin: Alignment.topCenter,
                    end: Alignment.bottomCenter,
                    colors: <Color>[Color(0xcc000000), Color(0x00000000)],
                  ),
                ),
                child: Row(
                  children: <Widget>[
                    Tooltip(
                      message: '关闭 MV',
                      child: InkWell(
                        onTap: widget.onClose,
                        child: const Padding(
                          padding: EdgeInsets.all(10),
                          child: LiteIcon(
                            LiteGlyph.close,
                            size: 21,
                            color: Color(0xffeceee2),
                          ),
                        ),
                      ),
                    ),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: <Widget>[
                          Text(
                            widget.title,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: const TextStyle(
                              color: Color(0xffeceee2),
                              fontSize: 15,
                              fontWeight: FontWeight.w600,
                            ),
                          ),
                          Text(
                            widget.status,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: const TextStyle(
                              color: Color(0xffa1ad99),
                              fontSize: 9,
                            ),
                          ),
                        ],
                      ),
                    ),
                  ],
                ),
              ),
            ),
            Positioned(
              left: 0,
              right: 0,
              bottom: 0,
              child: Container(
                padding: const EdgeInsets.fromLTRB(14, 20, 14, 12),
                decoration: const BoxDecoration(
                  gradient: LinearGradient(
                    begin: Alignment.bottomCenter,
                    end: Alignment.topCenter,
                    colors: <Color>[Color(0xcc000000), Color(0x00000000)],
                  ),
                ),
                child: Wrap(
                  alignment: WrapAlignment.center,
                  spacing: 8,
                  runSpacing: 8,
                  children: <Widget>[
                    LiteTerminalButton(
                      label: '画面 −0.5s',
                      onPressed: () => widget.onOffset(-500),
                    ),
                    LiteTerminalButton(
                      label: '画面 +0.5s',
                      onPressed: () => widget.onOffset(500),
                    ),
                    LiteTerminalButton(
                      label: '重新对齐',
                      onPressed: () {
                        widget.onSync();
                        _align(force: true);
                      },
                    ),
                  ],
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
