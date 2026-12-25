// [file] lite_media_row.dart - 区块索引: [row] [cover] [result]
import 'dart:async';
import 'dart:io';

import 'package:clarity_flutter/clarity_flutter.dart';
import 'package:flutter/foundation.dart';
import 'package:material_ui/material_ui.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import 'lite_controls.dart';
import 'lite_cover_load_gate.dart';
import 'lite_image_fade.dart';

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
    this.highlight = false,
    this.leadingInset = 0,
    this.coverInstant = false,
    super.key,
  });

  final String title;
  final String subtitle;
  final String cover;
  final BasicArtCache? artCache;
  final LiteGlyph glyph;
  final VoidCallback onOpen;
  final Widget? trailing;

  /// 当前行高亮（播放队列的正在播放曲目）：整条凸起底色 + 标题强调色。
  final bool highlight;

  /// 封面左侧的额外间距（播放列表用 9 = 12 的 3/4；资料库等保持 0）。
  final double leadingInset;

  /// 封面瞬显（拖拽副本/落位副本，见 [LiteCover.instant]）。
  final bool coverInstant;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return InkWell(
      onTap: onOpen,
      child: Container(
        // [row] 内容距上下分割线的留白 = (minHeight-封面)/2；9px 是 12px 的 3/4。
        constraints: const BoxConstraints(minHeight: 58),
        margin: const EdgeInsets.symmetric(horizontal: 20),
        padding: EdgeInsets.only(left: leadingInset, top: 6, bottom: 6),
        decoration: BoxDecoration(
          color: highlight ? palette.surface : null,
          border: Border(bottom: BorderSide(color: palette.line, width: .7)),
        ),
        child: Row(
          children: <Widget>[
            LiteCover(
              cover: cover,
              artCache: artCache,
              glyph: glyph,
              dimension: 40,
              instant: coverInstant,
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
                      // [row] 高亮行标题转强调色（队列页正在播放曲目）。
                      color: highlight ? LitePalette.amber : palette.ink,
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

// [cover] 封面取图档位（同一套缓存，两种尺寸）。
enum LiteCoverSource {
  /// 列表 / 播放条：缓存的 500x500 缩略图变体。
  thumbnail,

  /// 曲目详情页：缓存的原图（播放时已预热），取不到时回落到缩略图。
  original,
}

// [cover] 缓存封面、有限重试、下拉刷新后重新入队。
class LiteCover extends StatefulWidget {
  const LiteCover({
    required this.cover,
    required this.artCache,
    required this.glyph,
    this.dimension = 44,
    this.source = LiteCoverSource.thumbnail,
    this.instant = false,
    this.seed,
    this.onPath,
    super.key,
  });

  final String cover;
  final BasicArtCache? artCache;
  final LiteGlyph glyph;
  final double dimension;
  final LiteCoverSource source;

  /// 瞬显模式（拖拽副本/落位副本）：封面已在屏幕上显示过，缓存命中后
  /// 直接出图、跳过淡入——否则副本每次拾起都会「占位块→淡入」闪一次。
  final bool instant;

  /// [seed] 垫图：解析路径/解码还没结果时先显示这一份图。
  ///
  /// 用于展开动画的封面副本：副本是新 element，`localPath()` 是一次跨
  /// isolate 的异步往返，头一两帧必然没有图——直接铺占位块就是「开始/结束
  /// 时封面闪一下」。垫上一份**已经在屏上**的图（一般就是播放条上那张
  /// 缩小版，ImageProvider 键完全相同 → 命中图像缓存、首帧同步出图），
  /// 高分辨率版本出帧后再淡入替换，分辨率照旧提升。
  final Widget? seed;

  /// [seed] 当前上屏的本地文件路径（解析成功时回调，重置/换图时回调 null）。
  /// 调用方拿它去做别人的垫图（键必须逐字一致才能命中图像缓存）。
  final void Function(String cover, String? path)? onPath;

  @override
  State<LiteCover> createState() => _CoverState();
}

class _CoverState extends State<LiteCover> with SingleTickerProviderStateMixin {
  static const int _maxRetries = 3;
  static const List<Duration> _retryDelays = <Duration>[
    Duration(seconds: 1),
    Duration(seconds: 3),
    Duration(seconds: 8),
  ];

  /// 首次解析是否已有结果（成功或失败）：失败之后才允许走网络兜底。
  bool _settled = false;

  /// 当前上屏的本地文件。详情页会先放缩略图，原图到了再在同一个位置替换。
  String? _displayPath;
  ValueListenable<bool>? _gate;
  ValueListenable<int>? _refresh;
  Timer? _retryTimer;
  bool _gateReady = true;
  bool _started = false;
  bool _loading = false;
  bool _retryPending = false;
  int _attempt = 0;
  late final AnimationController _reveal;
  late final Animation<double> _revealOpacity;
  bool _frameSeen = false;
  bool _fadeDone = false;

  @override
  void initState() {
    super.initState();
    _reveal = AnimationController(vsync: this, duration: liteImageFadeDuration);
    _revealOpacity = CurvedAnimation(parent: _reveal, curve: Curves.easeOut);
    // [instant] 瞬显副本：跳过淡入（缓存已有人屏内容，淡入就是闪烁）。
    if (widget.instant) {
      _frameSeen = true;
      _fadeDone = true;
    }
  }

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

  /// 记录上屏文件并通知外部（`onPath`）：展开动画的副本要拿同一条路径 + 同一个
  /// cacheWidth 才能命中图像缓存、首帧同步出图。
  ///
  /// 注意：这个回调可能在 build/didUpdateWidget 期间触发，**回调里不许
  /// setState**（调用方只做字段赋值）。
  void _setDisplayPath(String? path) {
    _displayPath = path;
    widget.onPath?.call(widget.cover, path);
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
      _settled = false;
      _setDisplayPath(null);
      _resetReveal();
      _maybeLoad();
    }
  }

  // [fade] 换图/刷新时回到「未出帧」状态，下一张图重新淡入；瞬显模式恒为
  // 已出帧（无淡入）。
  void _resetReveal() {
    _reveal.stop();
    _reveal.value = 0;
    _frameSeen = widget.instant;
    _fadeDone = widget.instant;
  }

  // [fade] `Image.frameBuilder`：只用来报告「真的出帧了」，淡入在 build 里做。
  Widget _frameBuilder(
    BuildContext context,
    Widget child,
    int? frame,
    bool wasSynchronouslyLoaded,
  ) {
    _noteFrame(frame != null);
    return child;
  }

  // [fade] 出帧后才启动淡入：同步命中缓存时首帧就有图，直接以 1 起建等于没有过渡。
  void _noteFrame(bool hasFrame) {
    if (!hasFrame || _frameSeen) return;
    _frameSeen = true;
    // 构建期不能 setState，出一帧再切。
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted || _reveal.status != AnimationStatus.dismissed) return;
      setState(() {});
      _reveal.forward().whenCompleteOrCancel(() {
        if (mounted) setState(() => _fadeDone = true);
      });
    });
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
    _settled = false;
    _setDisplayPath(null);
    _resetReveal();
    _maybeLoad();
    setState(() {});
  }

  /// [cover] 列表与播放条走缓存的 `param=500y500` 变体；详情页在缩略图之上
  /// 再换原图（播放时已按原图预热，命中就不再下载）。
  void _maybeLoad() {
    if (!_gateReady || _started || _loading) return;
    _started = true;
    final String cover = widget.cover.trim();
    if (cover.isEmpty || _isDirectCover(cover) || widget.artCache == null) {
      _settled = true;
      return;
    }
    if (kDebugMode) {
      LitePerfMonitor.count('cover_cache');
    }
    _loading = true;
    final BasicArtCache cache = widget.artCache!;
    if (!_original) {
      _resolve(cache.localPath(_remoteUrl(cover)));
      return;
    }
    // [detail] 缩略图先上屏：它通常已经被列表写进缓存目录，命中就是立刻出图；
    // 原图随后在**同一个 Image 位置**替换（gaplessPlayback 保住旧帧，中间不留空）。
    final Future<String?> quick = cache.localPath(_remoteUrl(cover));
    quick.then<void>((String? value) {
      if (!mounted || value == null || value.isEmpty) return;
      if (_displayPath == value) return;
      setState(() => _setDisplayPath(value));
    }, onError: (Object _, StackTrace _) {});
    _resolve(() async {
      final String? big = await cache.localPath(
        _originalUrl(cover),
        original: true,
      );
      if (big != null && big.isNotEmpty) return big;
      return quick;
    }());
  }

  /// 收尾一次解析：写屏、失败退避重试、标记已经有过结果。
  void _resolve(Future<String?> future) {
    future.then<void>(
      (String? value) {
        if (!mounted) return;
        _loading = false;
        _settled = true;
        if (value == null || value.isEmpty) {
          _scheduleRetry();
          setState(() {});
        } else {
          setState(() => _setDisplayPath(value));
        }
      },
      onError: (Object _, StackTrace _) {
        if (!mounted) return;
        _loading = false;
        _settled = true;
        _scheduleRetry();
        setState(() {});
      },
    );
  }

  void _scheduleRetry() {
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
      widget.artCache?.invalidate(widget.cover);
      _started = false;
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
      if (mounted) _scheduleRetry();
    });
  }

  static bool _isDataCover(String cover) =>
      cover.startsWith('data:image') || cover.startsWith('[image omitted]');

  /// 详情页要原图；列表与播放条用缩略图变体。
  bool get _original => widget.source == LiteCoverSource.original;

  static String _remoteUrl(String cover) => basicArtRequestUrl(cover);

  static String _originalUrl(String cover) => basicArtOriginalRequestUrl(cover);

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
          frameBuilder: _frameBuilder,
          errorBuilder: (context, error, stack) {
            _imageFailed();
            return const SizedBox.expand();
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
        frameBuilder: _frameBuilder,
        errorBuilder: (context, error, stack) {
          _imageFailed();
          return const SizedBox.expand();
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
        frameBuilder: _frameBuilder,
        errorBuilder: (context, error, stack) {
          _imageFailed();
          return const SizedBox.expand();
        },
      );
    }
    return null;
  }

  // [fade] 出帧前垫占位块（带图标），淡入期间换成同色底块，淡完只留图片。
  // 稳态没有额外的图层，滚动时不背 FadeTransition 的开销。
  // [seed] 有垫图时垫图取代占位块/同色底块：它已经在屏上显示过，先顶上，
  // 真图出帧后淡入替换。
  Widget _revealStage(Widget image, Widget placeholder, Color surface) {
    if (_fadeDone) return image;
    return Stack(
      fit: StackFit.expand,
      children: <Widget>[
        widget.seed ?? (_frameSeen ? ColoredBox(color: surface) : placeholder),
        FadeTransition(opacity: _revealOpacity, child: image),
      ],
    );
  }

  /// 没有图可画时的兜底：垫图优先，其次占位块。
  Widget _blank(Widget placeholder) => widget.seed ?? placeholder;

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
    if (!_started) return _blank(placeholder);
    final Widget? direct = _directImage(context, placeholder);
    if (direct != null) {
      return SizedBox.square(
        dimension: widget.dimension,
        child: _revealStage(direct, placeholder, palette.surface),
      );
    }
    return SizedBox.square(
      dimension: widget.dimension,
      child: DecoratedBox(
        decoration: BoxDecoration(
          border: Border.all(color: palette.line, width: .7),
        ),
        child: ClarityMask(child: _cachedBody(context, palette, placeholder)),
      ),
    );
  }

  // [detail] 有本地文件就显示；解析未结束先垫占位块，解析失败才回落到网络。
  Widget _cachedBody(
    BuildContext context,
    LitePalette palette,
    Widget placeholder,
  ) {
    final String? path = _displayPath;
    if (path != null && path.isNotEmpty) {
      return _revealStage(
        _fileImage(path, context),
        placeholder,
        palette.surface,
      );
    }
    if (!_settled) return _blank(placeholder);
    // [cache] 有缓存端口时，miss/失败也留在缓存链路里：不要让
    // `Image.network` 再绕开有界队列直接抓图，否则滚动会放大重试。
    return widget.artCache == null
        ? _revealStage(
            _networkFallback(context, placeholder),
            placeholder,
            palette.surface,
          )
        : _blank(placeholder);
  }

  Widget _fileImage(String path, BuildContext context) => Image.file(
    File(path),
    fit: BoxFit.cover,
    gaplessPlayback: true,
    filterQuality: widget.dimension <= 64
        ? FilterQuality.low
        : FilterQuality.medium,
    frameBuilder: _frameBuilder,
    cacheWidth: (widget.dimension * MediaQuery.devicePixelRatioOf(context))
        .ceil(),
    errorBuilder: (context, error, stack) {
      _imageFailed();
      return const SizedBox.expand();
    },
  );

  @override
  void dispose() {
    _retryTimer?.cancel();
    _gate?.removeListener(_gateChanged);
    _refresh?.removeListener(_refreshChanged);
    _reveal.dispose();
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
          frameBuilder: _frameBuilder,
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
        frameBuilder: _frameBuilder,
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
        frameBuilder: _frameBuilder,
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
        frameBuilder: _frameBuilder,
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
