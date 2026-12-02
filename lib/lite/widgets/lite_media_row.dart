// [file] lite_media_row.dart - 区块索引: [row] [cover] [result]
import 'dart:async';
import 'dart:io';

import 'package:clarity_flutter/clarity_flutter.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import 'lite_controls.dart';
import 'lite_cover_load_gate.dart';

// [row] Lite 媒体行；对应 Full 竖屏资料库行。
class LiteMediaRow extends StatelessWidget {
  const LiteMediaRow({
    required this.title,
    required this.onOpen,
    this.subtitle = '',
    this.cover = '',
    this.artCache,
    this.glyph = LiteGlyph.music,
    this.trailing,
    super.key,
  });

  final String title;
  final String subtitle;
  final String cover;
  final BasicArtCache? artCache;
  final LiteGlyph glyph;
  final VoidCallback onOpen;
  final Widget? trailing;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return InkWell(
      onTap: onOpen,
      child: Container(
        constraints: const BoxConstraints(minHeight: 64),
        margin: const EdgeInsets.symmetric(horizontal: 20),
        padding: const EdgeInsets.symmetric(vertical: 8),
        decoration: BoxDecoration(
          border: Border(bottom: BorderSide(color: palette.line, width: .7)),
        ),
        child: Row(
          children: <Widget>[
            LiteCover(
              cover: cover,
              artCache: artCache,
              glyph: glyph,
              dimension: 40,
            ),
            const SizedBox(width: 12),
            Expanded(
              child: Column(
                mainAxisSize: MainAxisSize.min,
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Text(
                    title,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      color: palette.ink,
                      fontSize: 14,
                      fontWeight: FontWeight.w500,
                    ),
                  ),
                  if (subtitle.isNotEmpty) ...<Widget>[
                    const SizedBox(height: 4),
                    Text(
                      subtitle,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: TextStyle(color: palette.muted, fontSize: 9),
                    ),
                  ],
                ],
              ),
            ),
            ?trailing,
          ],
        ),
      ),
    );
  }
}

String liteSongSubtitle(String artist, String album) =>
    <String>[artist, album].where((part) => part.isNotEmpty).join(' - ');

String liteItemSubtitle(BasicListItem item) => switch (item.kind) {
  'song' => liteSongSubtitle(item.artist, item.album),
  'playlist' => '歌单',
  'album' => item.artist,
  'artist' => '歌手',
  _ => item.artist,
};

// [cover-map] 共享投影不含歌单封面；按 lane 从同一状态恢复真实 cover。
String liteItemCover(BasicViewState state, BasicListItem item) {
  if (item.cover.trim().isNotEmpty) return item.cover;
  if (item.kind != 'playlist' || item.index < 0) return '';
  final List<BasicLocalPlaylist> source = switch ((
    state.searchRemote,
    state.selectedLane,
  )) {
    (true, 2) => state.serverPlaylists,
    (true, 3) => state.serverCollectedPlaylists,
    _ => state.localPlaylists,
  };
  if (item.index >= source.length) return '';
  return source[item.index].cover;
}

LiteGlyph liteGlyphForKind(String kind) => switch (kind) {
  'album' => LiteGlyph.album,
  'playlist' => LiteGlyph.playlist,
  'artist' => LiteGlyph.person,
  _ => LiteGlyph.music,
};

extension BasicListItemResult on BasicListItem {
  Map<String, Object?> toResult() => <String, Object?>{
    'kind': kind,
    'id': id,
    'title': title,
    'artist': artist,
    'album': album,
    'albumId': albumId,
    'cover': cover,
  };
}

// [cover] 缓存封面、有限重试、下拉刷新后重新入队。
class LiteCover extends StatefulWidget {
  const LiteCover({
    required this.cover,
    required this.artCache,
    required this.glyph,
    this.dimension = 44,
    super.key,
  });

  final String cover;
  final BasicArtCache? artCache;
  final LiteGlyph glyph;
  final double dimension;

  @override
  State<LiteCover> createState() => _CoverState();
}

class _CoverState extends State<LiteCover> {
  static const int _maxRetries = 3;
  static const List<Duration> _retryDelays = <Duration>[
    Duration(seconds: 1),
    Duration(seconds: 3),
    Duration(seconds: 8),
  ];

  Future<String?>? _path;
  ValueListenable<bool>? _gate;
  ValueListenable<int>? _refresh;
  Timer? _retryTimer;
  bool _gateReady = true;
  bool _started = false;
  bool _loading = false;
  bool _retryPending = false;
  int _attempt = 0;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final ValueListenable<bool>? next = LiteCoverLoadGate.readyOf(context);
    if (!identical(next, _gate)) {
      _gate?.removeListener(_gateChanged);
      _gate = next;
      _gate?.addListener(_gateChanged);
    }
    final ValueListenable<int>? nextRefresh = LiteCoverRefreshScope.revisionOf(
      context,
    );
    if (!identical(nextRefresh, _refresh)) {
      _refresh?.removeListener(_refreshChanged);
      _refresh = nextRefresh;
      _refresh?.addListener(_refreshChanged);
    }
    _gateReady = _gate?.value ?? true;
    _maybeLoad();
  }

  @override
  void didUpdateWidget(covariant LiteCover oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.cover != widget.cover ||
        oldWidget.artCache != widget.artCache) {
      _retryTimer?.cancel();
      _retryTimer = null;
      _retryPending = false;
      _attempt = 0;
      _started = false;
      _loading = false;
      _path = null;
      _maybeLoad();
    }
  }

  void _gateChanged() {
    final bool ready = _gate?.value ?? true;
    if (ready == _gateReady) return;
    _gateReady = ready;
    if (ready) _maybeLoad();
    if (mounted) setState(() {});
  }

  void _refreshChanged() {
    if (!mounted) return;
    _retryTimer?.cancel();
    _retryTimer = null;
    _retryPending = false;
    _attempt = 0;
    _started = false;
    _loading = false;
    _path = null;
    _maybeLoad();
    setState(() {});
  }

  void _maybeLoad() {
    if (!_gateReady || _started || _loading) return;
    _started = true;
    final String cover = widget.cover.trim();
    if (cover.isEmpty || _isDirectCover(cover) || widget.artCache == null) {
      _path = Future<String?>.value();
      return;
    }
    if (kDebugMode) {
      LitePerfMonitor.count('cover_cache');
    }
    _loading = true;
    final Future<String?> path = widget.artCache!.localPath(_remoteUrl(cover));
    _path = path;
    path.then(
      (String? value) {
        if (!mounted) return;
        _loading = false;
        if (value == null || value.isEmpty) {
          _scheduleRetry(invalidate: true);
        } else {
          setState(() {});
        }
      },
      onError: (Object _, StackTrace _) {
        if (!mounted) return;
        _loading = false;
        _scheduleRetry(invalidate: true);
      },
    );
  }

  void _scheduleRetry({required bool invalidate}) {
    if (!mounted ||
        _retryPending ||
        _retryTimer != null ||
        _attempt >= _maxRetries) {
      return;
    }
    _retryPending = true;
    final Duration delay = _retryDelays[_attempt++];
    _retryTimer = Timer(delay, () {
      _retryTimer = null;
      _retryPending = false;
      if (!mounted) return;
      if (invalidate) widget.artCache?.invalidate(widget.cover);
      _started = false;
      _path = null;
      _maybeLoad();
      if (mounted) setState(() {});
    });
    if (kDebugMode) LitePerfMonitor.count('cover_retry');
  }

  void _imageFailed() {
    if (_retryPending || _retryTimer != null) return;
    _retryPending = true;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _retryPending = false;
      if (mounted) _scheduleRetry(invalidate: true);
    });
  }

  static bool _isDataCover(String cover) =>
      cover.startsWith('data:image') || cover.startsWith('[image omitted]');

  static String _remoteUrl(String cover) => basicArtRequestUrl(cover);

  static bool _isDirectCover(String cover) {
    if (_isDataCover(cover)) return true;
    final Uri? uri = Uri.tryParse(cover);
    if (uri != null && uri.scheme == 'file') return true;
    return !cover.startsWith('//') &&
        (uri == null || uri.scheme.isEmpty) &&
        cover.startsWith('/');
  }

  Widget? _directImage(BuildContext context, Widget placeholder) {
    final String cover = widget.cover.trim();
    final int cacheWidth =
        (widget.dimension * MediaQuery.devicePixelRatioOf(context)).ceil();
    final FilterQuality quality = widget.dimension <= 64
        ? FilterQuality.low
        : FilterQuality.medium;
    if (_isDataCover(cover)) {
      try {
        return Image.memory(
          UriData.parse(cover).contentAsBytes(),
          fit: BoxFit.cover,
          gaplessPlayback: true,
          cacheWidth: cacheWidth,
          filterQuality: quality,
          errorBuilder: (context, error, stack) {
            _imageFailed();
            return placeholder;
          },
        );
      } on FormatException {
        return placeholder;
      }
    }
    final Uri? uri = Uri.tryParse(cover);
    if (uri != null && uri.scheme == 'file') {
      return Image.file(
        File(uri.toFilePath()),
        fit: BoxFit.cover,
        gaplessPlayback: true,
        cacheWidth: cacheWidth,
        filterQuality: quality,
        errorBuilder: (context, error, stack) {
          _imageFailed();
          return placeholder;
        },
      );
    }
    if (!cover.startsWith('//') &&
        (uri == null || uri.scheme.isEmpty) &&
        cover.startsWith('/')) {
      return Image.file(
        File(cover),
        fit: BoxFit.cover,
        gaplessPlayback: true,
        cacheWidth: cacheWidth,
        filterQuality: quality,
        errorBuilder: (context, error, stack) {
          _imageFailed();
          return placeholder;
        },
      );
    }
    return null;
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final Widget placeholder = SizedBox.square(
      dimension: widget.dimension,
      child: ColoredBox(
        color: palette.surface,
        child: Center(
          child: LiteIcon(
            widget.glyph,
            size: widget.dimension * .42,
            color: palette.muted,
          ),
        ),
      ),
    );
    if (!_started) return placeholder;
    final Widget? direct = _directImage(context, placeholder);
    if (direct != null) {
      return SizedBox.square(dimension: widget.dimension, child: direct);
    }
    return SizedBox.square(
      dimension: widget.dimension,
      child: DecoratedBox(
        decoration: BoxDecoration(
          border: Border.all(color: palette.line, width: .7),
        ),
        child: ClarityMask(
          child: FutureBuilder<String?>(
            future: _path ?? Future<String?>.value(),
            builder: (context, snapshot) {
              final String? path =
                  snapshot.connectionState == ConnectionState.done
                  ? snapshot.data
                  : null;
              if (path != null && path.isNotEmpty) {
                return Image.file(
                  File(path),
                  fit: BoxFit.cover,
                  gaplessPlayback: true,
                  filterQuality: widget.dimension <= 64
                      ? FilterQuality.low
                      : FilterQuality.medium,
                  cacheWidth:
                      (widget.dimension *
                              MediaQuery.devicePixelRatioOf(context))
                          .ceil(),
                  errorBuilder: (context, error, stack) {
                    _imageFailed();
                    return placeholder;
                  },
                );
              }
              if (snapshot.connectionState != ConnectionState.done) {
                return placeholder;
              }
              // [cache] 有缓存端口时，miss/失败也留在缓存链路里：不要让
              // `Image.network` 再绕开有界队列直接抓图，否则滚动会放大重试。
              return widget.artCache == null
                  ? _networkFallback(context, placeholder)
                  : placeholder;
            },
          ),
        ),
      ),
    );
  }

  @override
  void dispose() {
    _retryTimer?.cancel();
    _gate?.removeListener(_gateChanged);
    _refresh?.removeListener(_refreshChanged);
    super.dispose();
  }

  Widget _networkFallback(BuildContext context, Widget placeholder) {
    if (kDebugMode) LitePerfMonitor.count('cover_network_fallback');
    final String cover = widget.cover.trim();
    if (cover.isEmpty) return placeholder;
    final int cacheWidth =
        (widget.dimension * MediaQuery.devicePixelRatioOf(context)).ceil();
    if (cover.startsWith('data:image/')) {
      try {
        return Image.memory(
          UriData.parse(cover).contentAsBytes(),
          fit: BoxFit.cover,
          gaplessPlayback: true,
          cacheWidth: cacheWidth,
          filterQuality: widget.dimension <= 64
              ? FilterQuality.low
              : FilterQuality.medium,
          errorBuilder: (context, error, stack) => placeholder,
        );
      } on FormatException {
        return placeholder;
      }
    }
    final Uri? uri = Uri.tryParse(_remoteUrl(cover));
    if (uri != null && (uri.scheme == 'http' || uri.scheme == 'https')) {
      return Image.network(
        _remoteUrl(cover),
        fit: BoxFit.cover,
        cacheWidth: cacheWidth,
        filterQuality: widget.dimension <= 64
            ? FilterQuality.low
            : FilterQuality.medium,
        loadingBuilder: (context, child, progress) =>
            progress == null ? child : placeholder,
        errorBuilder: (context, error, stack) => placeholder,
      );
    }
    if (uri != null && uri.scheme == 'file') {
      return Image.file(
        File(uri.toFilePath()),
        fit: BoxFit.cover,
        filterQuality: widget.dimension <= 64
            ? FilterQuality.low
            : FilterQuality.medium,
        cacheWidth: cacheWidth,
        errorBuilder: (context, error, stack) => placeholder,
      );
    }
    if (cover.startsWith('/')) {
      return Image.file(
        File(cover),
        fit: BoxFit.cover,
        filterQuality: widget.dimension <= 64
            ? FilterQuality.low
            : FilterQuality.medium,
        cacheWidth: cacheWidth,
        errorBuilder: (context, error, stack) => placeholder,
      );
    }
    return placeholder;
  }
}

// [result] Lite 搜索结果行。
class LiteResultRow extends StatelessWidget {
  const LiteResultRow({
    required this.result,
    required this.onOpen,
    this.artCache,
    this.trailing,
    super.key,
  });

  final Map<String, Object?> result;
  final VoidCallback onOpen;
  final BasicArtCache? artCache;
  final Widget? trailing;

  @override
  Widget build(BuildContext context) {
    final String kind = '${result['kind'] ?? 'song'}';
    final String artist = '${result['artist'] ?? ''}';
    final String album = '${result['album'] ?? ''}';
    final num? count = result['trackCount'] is num
        ? result['trackCount']! as num
        : null;
    final String subtitle = switch (kind) {
      'song' => liteSongSubtitle(artist, album),
      'playlist' || 'artist' => count == null ? '' : '$count 首',
      _ => artist,
    };
    return LiteMediaRow(
      title: '${result['title'] ?? ''}',
      subtitle: subtitle,
      cover: '${result['cover'] ?? ''}',
      glyph: liteGlyphForKind(kind),
      artCache: artCache,
      onOpen: onOpen,
      trailing: trailing,
    );
  }
}
