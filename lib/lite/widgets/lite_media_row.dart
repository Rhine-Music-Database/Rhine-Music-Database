import 'dart:io';

import 'package:clarity_flutter/clarity_flutter.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import 'lite_controls.dart';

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

// [cover] 共享投影不含歌单封面；按 lane 从同一状态恢复真实 cover。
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
  Future<String?>? _path;

  @override
  void initState() {
    super.initState();
    _load();
  }

  @override
  void didUpdateWidget(covariant LiteCover oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.cover != widget.cover ||
        oldWidget.artCache != widget.artCache) {
      _load();
    }
  }

  void _load() {
    if (kDebugMode) {
      LitePerfMonitor.count(
        widget.cover.startsWith('[image omitted]')
            ? 'cover_data_uri'
            : 'cover_cache',
      );
    }
    final String cover = widget.cover.trim();
    _path = cover.isEmpty
        ? Future<String?>.value()
        : widget.artCache?.localPath(cover) ?? Future<String?>.value();
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final Widget placeholder = ColoredBox(
      color: palette.surface,
      child: Center(
        child: LiteIcon(
          widget.glyph,
          size: widget.dimension * .42,
          color: palette.muted,
        ),
      ),
    );
    return SizedBox.square(
      dimension: widget.dimension,
      child: DecoratedBox(
        decoration: BoxDecoration(
          border: Border.all(color: palette.line, width: .7),
        ),
        child: ClarityMask(
          child: FutureBuilder<String?>(
            future: _path,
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
                  errorBuilder: (context, error, stack) => placeholder,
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
    final Uri? uri = Uri.tryParse(cover);
    if (uri != null && (uri.scheme == 'http' || uri.scheme == 'https')) {
      return Image.network(
        cover,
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
