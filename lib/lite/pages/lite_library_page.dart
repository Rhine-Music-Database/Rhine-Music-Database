import 'package:flutter/material.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../../provider/provider_descriptor.dart';
import '../app/lite_theme.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_media_row.dart';

class LiteLibraryTab {
  const LiteLibraryTab(this.lane, this.label);

  final int lane;
  final String label;
}

/// Action-mode counterpart to `hud/portrait/portrait_pages_library.dart`.
/// Lane order and names come from the active provider descriptor, never from a
/// Siren-only hard-coded enum.
class LiteLibraryPage extends StatelessWidget {
  const LiteLibraryPage({
    required this.controller,
    required this.lane,
    required this.tabs,
    required this.onLaneSelected,
    required this.onOpenItem,
    required this.searchResults,
    this.descriptor,
    this.artCache,
    super.key,
  });

  final BasicController controller;
  final int lane;
  final List<LiteLibraryTab> tabs;
  final ValueChanged<int> onLaneSelected;
  final ValueChanged<BasicListItem> onOpenItem;
  final Widget searchResults;
  final ProviderDescriptor? descriptor;
  final BasicArtCache? artCache;

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: controller,
    builder: (BuildContext context, Widget? child) {
      final BasicViewState state = controller.state;
      final String title = lane >= 0 && lane < state.laneColumns.length
          ? state.laneColumns[lane]
          : '资料库';
      final int orderIndex = _sourceIndex(state, lane);
      final List<BasicListItem> items = _itemsForLane(state, lane);
      return Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          LitePageHeading(
            title: title,
            index: (orderIndex + 1).toString().padLeft(2, '0'),
            caption: 'ARCHIVE / ${descriptor?.label ?? 'LIBRARY'}',
          ),
          LiteSegmentedTabs(
            items: <LiteTabItem>[
              for (final LiteLibraryTab tab in tabs)
                LiteTabItem(tab.label, tab.lane),
            ],
            selected: lane,
            onSelected: (Object value) => onLaneSelected(value as int),
          ),
          Expanded(
            child: lane == basicSearchLane
                ? searchResults
                : _LibraryList(
                    controller: controller,
                    lane: lane,
                    title: title,
                    items: items,
                    descriptor: descriptor,
                    artCache: artCache,
                    onOpen: onOpenItem,
                  ),
          ),
        ],
      );
    },
  );

  static int _sourceIndex(BasicViewState state, int lane) {
    final List<int> order = state.laneColumns.isEmpty
        ? const <int>[0, 1, 2, 3, 4]
        : List<int>.generate(state.laneColumns.length, (int index) => index);
    final int index = order.indexOf(lane);
    return index < 0 ? lane : index;
  }

  static List<BasicListItem> _itemsForLane(BasicViewState state, int lane) {
    if (lane >= 0 &&
        lane < state.laneItems.length &&
        (state.laneItems.isNotEmpty || state.laneItemsGeneration > 0)) {
      return state.laneItems[lane];
    }
    return basicLibraryItems(state.copyWith(selectedLane: lane));
  }
}

class _LibraryList extends StatelessWidget {
  const _LibraryList({
    required this.controller,
    required this.lane,
    required this.title,
    required this.items,
    required this.descriptor,
    required this.artCache,
    required this.onOpen,
  });

  final BasicController controller;
  final int lane;
  final String title;
  final List<BasicListItem> items;
  final ProviderDescriptor? descriptor;
  final BasicArtCache? artCache;
  final ValueChanged<BasicListItem> onOpen;

  bool get _editable =>
      lane == 2 &&
      (controller.collectionsWritable ||
          (controller.state.searchRemote &&
              descriptor?.playlistEditable == true));

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    if (items.isEmpty) {
      return Center(
        child: Padding(
          padding: const EdgeInsets.all(28),
          child: Text(
            _emptyText(controller.state),
            textAlign: TextAlign.center,
            style: TextStyle(color: palette.muted, fontSize: 12),
          ),
        ),
      );
    }
    return CustomScrollView(
      key: PageStorageKey<String>('lite-library-$lane'),
      physics: const BouncingScrollPhysics(
        parent: AlwaysScrollableScrollPhysics(),
      ),
      slivers: <Widget>[
        SliverToBoxAdapter(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(20, 16, 20, 7),
            child: Row(
              children: <Widget>[
                Expanded(
                  child: Text(
                    '上下滑动浏览 / ${title.toUpperCase()}',
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: TextStyle(
                      color: palette.muted,
                      fontSize: 9,
                      letterSpacing: .5,
                    ),
                  ),
                ),
                Text(
                  'INDEX / ${items.length.toString().padLeft(2, '0')}',
                  style: TextStyle(color: palette.muted, fontSize: 8),
                ),
              ],
            ),
          ),
        ),
        SliverToBoxAdapter(
          child: Container(
            height: .8,
            margin: const EdgeInsets.symmetric(horizontal: 20),
            color: palette.ink,
          ),
        ),
        if (_editable)
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
              child: Align(
                alignment: AlignmentDirectional.centerEnd,
                child: LiteTerminalButton(
                  label: '新建歌单',
                  icon: LiteGlyph.plus,
                  onPressed: () => _createPlaylist(context),
                ),
              ),
            ),
          ),
        SliverList.builder(
          itemCount: items.length,
          itemBuilder: (BuildContext context, int index) {
            final BasicListItem item = items[index];
            return _LibraryRow(
              item: item,
              artCache: artCache,
              number: index + 1,
              onOpen: () => onOpen(item),
              onMore: () => _more(context, item),
            );
          },
        ),
        const SliverToBoxAdapter(child: SizedBox(height: 20)),
      ],
    );
  }

  String _emptyText(BasicViewState state) {
    if (state.loading) return '正在读取$title…';
    if (lane == 1 && !state.searchRemote && !state.localCollectionsAvailable) {
      return state.error.isEmpty ? '本地收藏尚未接入' : state.error;
    }
    if (lane == 2 && !state.searchRemote && !state.localCollectionsAvailable) {
      return state.error.isEmpty ? '本机歌单尚未接入' : state.error;
    }
    return state.status.isNotEmpty ? state.status : '暂无$title';
  }

  Future<void> _createPlaylist(BuildContext context) async {
    final String? title = await _playlistName(context);
    if (title == null || title.isEmpty) return;
    final String status = await controller.createPlaylist(title);
    if (context.mounted && status.isNotEmpty) _notice(context, status);
  }

  Future<void> _more(BuildContext context, BasicListItem item) async {
    final List<LiteDialogAction<String>> actions = <LiteDialogAction<String>>[
      if (item.kind == 'song') const LiteDialogAction<String>('播放', 'play'),
      if (item.kind == 'song')
        LiteDialogAction<String>(
          controller.isLiked(item.id) ? '取消红心' : '设为红心',
          'like',
        ),
      if (item.kind == 'song' &&
          (controller.state.searchRemote
                  ? controller.state.serverPlaylists
                  : controller.state.localPlaylists)
              .isNotEmpty)
        const LiteDialogAction<String>('加入歌单', 'playlist'),
      if (_editable && item.kind == 'playlist')
        const LiteDialogAction<String>('重命名歌单', 'rename'),
      if (_editable && item.kind == 'playlist')
        const LiteDialogAction<String>('删除歌单', 'delete', primary: true),
      const LiteDialogAction<String>('取消', 'cancel'),
    ];
    final String? action = await showLiteDialog<String>(
      context: context,
      title: item.title,
      child: Text(
        liteItemSubtitle(item),
        style: TextStyle(color: LitePalette.of(context).muted),
      ),
      actions: actions,
    );
    if (!context.mounted || action == null || action == 'cancel') return;
    if (action == 'play') {
      if (controller.resolveResultSong(item.toResult())
          case final SirenSong song) {
        await controller.openSong(song);
      }
    } else if (action == 'like') {
      final String status = await controller.toggleLiked(item.id);
      if (context.mounted) _notice(context, status);
    } else if (action == 'playlist') {
      await _addToPlaylist(context, item);
    } else if (action == 'rename') {
      final String? title = await _playlistName(context, current: item.title);
      if (title == null || title.isEmpty) return;
      final String status = await controller.renamePlaylist(item.id, title);
      if (context.mounted) _notice(context, status);
    } else if (action == 'delete') {
      final bool confirmed =
          await showLiteDialog<bool>(
            context: context,
            title: '删除歌单',
            child: Text('删除「${item.title}」？'),
            actions: const <LiteDialogAction<bool>>[
              LiteDialogAction<bool>('取消', false),
              LiteDialogAction<bool>('删除', true, primary: true),
            ],
          ) ??
          false;
      if (!confirmed) return;
      final String status = await controller.deletePlaylist(item.id);
      if (context.mounted) _notice(context, status);
    }
  }

  Future<void> _addToPlaylist(BuildContext context, BasicListItem item) async {
    final List<BasicLocalPlaylist> playlists = controller.state.searchRemote
        ? controller.state.serverPlaylists
        : controller.state.localPlaylists;
    final String? id = await showLiteDialog<String>(
      context: context,
      title: '加入歌单',
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          for (final BasicLocalPlaylist playlist in playlists)
            Padding(
              padding: const EdgeInsets.only(bottom: 8),
              child: LiteChoiceBox(
                label: playlist.title,
                selected: false,
                onTap: () => Navigator.pop(context, playlist.id),
              ),
            ),
        ],
      ),
      actions: const <LiteDialogAction<String>>[
        LiteDialogAction<String>('取消', ''),
      ],
    );
    if (id == null || id.isEmpty) return;
    final String status = await controller.addToPlaylist(id, item.id);
    if (context.mounted) _notice(context, status);
  }

  Future<String?> _playlistName(BuildContext context, {String current = ''}) {
    String draft = current;
    return showLiteDialog<String>(
      context: context,
      title: current.isEmpty ? '新建歌单' : '重命名歌单',
      child: TextFormField(
        initialValue: current,
        maxLength: descriptor?.playlistNameMaxLength ?? 100,
        style: TextStyle(color: LitePalette.of(context).ink),
        decoration: const InputDecoration(labelText: '歌单名称'),
        onChanged: (String value) => draft = value,
      ),
      actions: <LiteDialogAction<String>>[
        const LiteDialogAction<String>('取消', ''),
        LiteDialogAction<String>(
          '保存',
          draft.trim().isEmpty ? '' : draft.trim(),
          primary: true,
        ),
      ],
    );
  }

  static void _notice(BuildContext context, String status) {
    if (status.isEmpty) return;
    ScaffoldMessenger.of(context)
      ..hideCurrentSnackBar()
      ..showSnackBar(SnackBar(content: Text(status)));
  }
}

class _LibraryRow extends StatelessWidget {
  const _LibraryRow({
    required this.item,
    required this.artCache,
    required this.number,
    required this.onOpen,
    required this.onMore,
  });

  final BasicListItem item;
  final BasicArtCache? artCache;
  final int number;
  final VoidCallback onOpen;
  final VoidCallback onMore;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final String subtitle = liteItemSubtitle(item);
    return InkWell(
      onTap: onOpen,
      child: Container(
        constraints: const BoxConstraints(minHeight: 67),
        margin: const EdgeInsets.symmetric(horizontal: 20),
        padding: const EdgeInsets.symmetric(vertical: 9),
        decoration: BoxDecoration(
          border: Border(bottom: BorderSide(color: palette.line, width: .7)),
        ),
        child: Row(
          children: <Widget>[
            SizedBox(
              width: 30,
              child: Text(
                number.toString().padLeft(2, '0'),
                style: TextStyle(color: palette.muted, fontSize: 10),
              ),
            ),
            LiteCover(
              cover: item.cover,
              artCache: artCache,
              glyph: liteGlyphForKind(item.kind),
              dimension: 38,
            ),
            const SizedBox(width: 12),
            Expanded(
              child: Column(
                mainAxisSize: MainAxisSize.min,
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  Text(
                    item.title,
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
            InkWell(
              onTap: onMore,
              child: Padding(
                padding: const EdgeInsets.all(10),
                child: LiteIcon(LiteGlyph.more, size: 18, color: palette.muted),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
