// [file] lite_library_page.dart - 区块索引: [library] [tabs] [list] [rows]
import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:material_ui/material_ui.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../../provider/provider_descriptor.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_frosted.dart';
import '../widgets/lite_media_row.dart';

class LiteLibraryTab {
  const LiteLibraryTab(this.lane, this.label);

  final int lane;
  final String label;
}

// [library] 页面/顺序来自 provider descriptor；列名不做 Siren 硬编码。
class LiteLibraryPage extends StatefulWidget {
  const LiteLibraryPage({
    required this.controller,
    required this.tabs,
    required this.onOpenItem,
    required this.searchResults,
    this.onOpenDetails,
    this.descriptor,
    this.artCache,
    this.onPreviousGroup,
    this.onNextGroup,
    this.requestedLane,
    super.key,
  });

  final BasicController controller;
  final List<LiteLibraryTab> tabs;

  // 点行即播；歌曲的详情页改由行尾“更多”菜单进入。
  final ValueChanged<BasicListItem> onOpenItem;
  final ValueChanged<SirenSong>? onOpenDetails;
  final Widget searchResults;
  final ProviderDescriptor? descriptor;
  final BasicArtCache? artCache;
  final VoidCallback? onPreviousGroup;
  final VoidCallback? onNextGroup;
  final int? requestedLane;

  @override
  State<LiteLibraryPage> createState() => _LiteLibraryPageState();
}

class _LiteLibraryPageState extends State<LiteLibraryPage> {
  final PageStorageBucket _storage = PageStorageBucket();
  final Map<int, GlobalKey<_LibraryListState>> _listKeys =
      <int, GlobalKey<_LibraryListState>>{};
  late PageController _pages;
  late int _selectedLane;
  late BasicViewState _state;
  late Object _stateKey;
  int? _lastControllerLane;

  GlobalKey<_LibraryListState> _listKey(int lane) => _listKeys.putIfAbsent(
    lane,
    () => GlobalKey<_LibraryListState>(debugLabel: 'lite-library-$lane'),
  );

  // [tabs] 连点已选选项卡：该分类的列表回到顶部。
  void _scrollToTop(int lane) => _listKeys[lane]?.currentState?.scrollToTop();

  @override
  void initState() {
    super.initState();
    _selectedLane = _initialLane();
    _state = widget.controller.state;
    _stateKey = _keyFor(_state);
    _lastControllerLane = widget.controller.state.selectedLane;
    _pages = PageController(initialPage: _laneIndex(_selectedLane));
    widget.controller.addListener(_controllerChanged);
    if (_lastControllerLane != _selectedLane) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) unawaited(widget.controller.selectLane(_selectedLane));
      });
    }
  }

  int _initialLane() {
    final int? requested = widget.requestedLane;
    if (requested != null &&
        widget.tabs.any((LiteLibraryTab tab) => tab.lane == requested)) {
      return requested;
    }
    return widget.tabs.isEmpty ? basicSearchLane : widget.tabs.first.lane;
  }

  int _laneIndex(int lane) {
    final int index = widget.tabs.indexWhere(
      (LiteLibraryTab tab) => tab.lane == lane,
    );
    return index < 0 ? 0 : index;
  }

  @override
  void didUpdateWidget(covariant LiteLibraryPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller != widget.controller) {
      oldWidget.controller.removeListener(_controllerChanged);
      widget.controller.addListener(_controllerChanged);
      _state = widget.controller.state;
      _stateKey = _keyFor(_state);
      _lastControllerLane = _state.selectedLane;
    }
    final bool orderChanged =
        oldWidget.tabs.length != widget.tabs.length ||
        <int>[
          for (int index = 0; index < widget.tabs.length; index++)
            if (index >= oldWidget.tabs.length ||
                oldWidget.tabs[index].lane != widget.tabs[index].lane)
              index,
        ].isNotEmpty;
    _listKeys.removeWhere(
      (int lane, _) =>
          !widget.tabs.any((LiteLibraryTab tab) => tab.lane == lane),
    );
    if (!widget.tabs.any((LiteLibraryTab tab) => tab.lane == _selectedLane)) {
      _selectedLane = _initialLane();
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted && _pages.hasClients) {
          _pages.jumpToPage(_laneIndex(_selectedLane));
        }
      });
    } else if (widget.requestedLane != null &&
        widget.requestedLane != oldWidget.requestedLane &&
        widget.requestedLane != _selectedLane) {
      _selectedLane = widget.requestedLane!;
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (!mounted) return;
        unawaited(widget.controller.selectLane(_selectedLane));
        if (_pages.hasClients) {
          _pages.jumpToPage(_laneIndex(_selectedLane));
        }
      });
    } else if (orderChanged) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted && _pages.hasClients) {
          _pages.jumpToPage(_laneIndex(_selectedLane));
        }
      });
    }
  }

  void _controllerChanged() {
    if (!mounted) return;
    final BasicViewState next = widget.controller.state;
    final Object nextKey = _keyFor(next);
    final int lane = next.selectedLane;
    final bool laneChanged = lane != _lastControllerLane;
    if (!laneChanged && nextKey == _stateKey) return;
    final int previousSelected = _selectedLane;
    _lastControllerLane = lane;
    setState(() {
      _state = next;
      _stateKey = nextKey;
      if (laneChanged &&
          widget.tabs.any((LiteLibraryTab tab) => tab.lane == lane)) {
        _selectedLane = lane;
      }
    });
    if (!laneChanged ||
        previousSelected == lane ||
        !widget.tabs.any((LiteLibraryTab tab) => tab.lane == lane)) {
      return;
    }
    if (_pages.hasClients) {
      _pages.animateToPage(
        _laneIndex(lane),
        duration: const Duration(milliseconds: 260),
        curve: Curves.easeOutCubic,
      );
    }
  }

  Object _keyFor(BasicViewState state) => (
    phase: state.phase,
    loading: state.loading,
    error: state.error,
    status: state.status,
    query: state.query,
    songs: state.songs,
    albums: state.albums,
    album: state.album,
    directory: state.directory,
    song: state.song,
    selection: state.selection,
    selectedLane: state.selectedLane,
    laneItems: state.laneItems,
    laneColumns: state.laneColumns,
    laneIndexReady: state.laneIndexReady,
    laneItemsGeneration: state.laneItemsGeneration,
    laneOffsets: state.laneOffsets,
    searchRemote: state.searchRemote,
    searchKind: state.searchKind,
    searchGroup: state.searchGroup,
    searchGroupKey: state.searchGroupKey,
    searchRows: state.searchRows,
    searchGroups: state.searchGroups,
    searchStatus: state.searchStatus,
    searchTotal: state.searchTotal,
    localPlaylists: state.localPlaylists,
    serverPlaylists: state.serverPlaylists,
    serverCollectedPlaylists: state.serverCollectedPlaylists,
    serverAlbums: state.serverAlbums,
    remoteCollectionsLoading: state.remoteCollectionsLoading,
    remoteLikedSongsLoading: state.remoteLikedSongsLoading,
    remotePlaylistsLoading: state.remotePlaylistsLoading,
    remoteAlbumsLoading: state.remoteAlbumsLoading,
    catalogLoaded: state.catalogLoaded,
    localCollectionsAvailable: state.localCollectionsAvailable,
    localUnresolvedLikedIds: state.localUnresolvedLikedIds,
  );

  void _selectTab(int lane) {
    if (lane == _selectedLane) return;
    setState(() => _selectedLane = lane);
    unawaited(widget.controller.selectLane(lane));
    if (_pages.hasClients) {
      _pages.animateToPage(
        _laneIndex(lane),
        duration: const Duration(milliseconds: 260),
        curve: Curves.easeOutCubic,
      );
    }
  }

  @override
  void dispose() {
    widget.controller.removeListener(_controllerChanged);
    _pages.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    if (kDebugMode) LitePerfMonitor.count('library_page_build');
    final BasicViewState state = _state;
    final String title = _displayLaneLabel(
      _selectedLane,
      state.laneName(_selectedLane),
    );
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        LitePageHeading(
          title: title,
          index: (_laneIndex(_selectedLane) + 1).toString().padLeft(2, '0'),
          caption: 'ARCHIVE / ${widget.descriptor?.label ?? 'LIBRARY'}',
        ),
        // [frost] 选项卡排用和底部导航同一套亚克力材料。
        LiteFrostedPanel(
          child: LiteSegmentedTabs(
            items: <LiteTabItem>[
              for (final LiteLibraryTab tab in widget.tabs)
                LiteTabItem(_displayLaneLabel(tab.lane, tab.label), tab.lane),
            ],
            selected: _selectedLane,
            onSelected: (Object value) => _selectTab(value as int),
            onDoubleTap: (Object value) => _scrollToTop(value as int),
            translucent: true,
          ),
        ),
        Expanded(
          child: LiteEdgeSwipeBridge(
            onPrevious: _laneIndex(_selectedLane) == 0
                ? widget.onPreviousGroup
                : null,
            onNext: _laneIndex(_selectedLane) == widget.tabs.length - 1
                ? widget.onNextGroup
                : null,
            pointerHandoff: true,
            child: PageStorage(
              bucket: _storage,
              child: PageView.builder(
                key: const ValueKey<String>('lite-library-pager'),
                controller: _pages,
                itemCount: widget.tabs.length,
                physics: const LiteScrollPhysics(parent: PageScrollPhysics()),
                onPageChanged: (int index) {
                  final int lane = widget.tabs[index].lane;
                  if (lane == _selectedLane) return;
                  setState(() => _selectedLane = lane);
                  unawaited(widget.controller.selectLane(lane));
                },
                itemBuilder: (BuildContext context, int index) {
                  final LiteLibraryTab tab = widget.tabs[index];
                  return _KeepAliveLane(
                    key: ValueKey<int>(tab.lane),
                    child: Builder(
                      builder: (BuildContext context) {
                        if (tab.lane == basicSearchLane) {
                          return widget.searchResults;
                        }
                        return _LibraryList(
                          key: _listKey(tab.lane),
                          controller: widget.controller,
                          lane: tab.lane,
                          title: tab.label,
                          state: state,
                          descriptor: widget.descriptor,
                          artCache: widget.artCache,
                          onOpen: widget.onOpenItem,
                          onOpenDetails: widget.onOpenDetails,
                        );
                      },
                    ),
                  );
                },
              ),
            ),
          ),
        ),
      ],
    );
  }

  static String _displayLaneLabel(int lane, String source) {
    if (lane == 1) return '红心歌曲';
    return source.isEmpty ? '资料库' : source;
  }
}

class _KeepAliveLane extends StatefulWidget {
  const _KeepAliveLane({required super.key, required this.child});

  final Widget child;

  @override
  State<_KeepAliveLane> createState() => _KeepAliveLaneState();
}

class _KeepAliveLaneState extends State<_KeepAliveLane>
    with AutomaticKeepAliveClientMixin<_KeepAliveLane> {
  @override
  bool get wantKeepAlive => true;

  @override
  Widget build(BuildContext context) {
    super.build(context);
    return widget.child;
  }
}

List<BasicListItem> _itemsForLane(BasicViewState state, int lane) {
  if (lane >= 0 &&
      lane < state.laneItems.length &&
      (state.laneItems.isNotEmpty || state.laneItemsGeneration > 0)) {
    return state.laneItems[lane];
  }
  return basicLibraryItems(state.copyWith(selectedLane: lane));
}

class _LibraryList extends StatefulWidget {
  const _LibraryList({
    super.key,
    required this.controller,
    required this.lane,
    required this.title,
    required this.state,
    required this.descriptor,
    required this.artCache,
    required this.onOpen,
    this.onOpenDetails,
  });

  final BasicController controller;
  final int lane;
  final String title;
  final BasicViewState state;
  final ProviderDescriptor? descriptor;
  final BasicArtCache? artCache;
  final ValueChanged<BasicListItem> onOpen;
  final ValueChanged<SirenSong>? onOpenDetails;

  @override
  State<_LibraryList> createState() => _LibraryListState();
}

class _LibraryListState extends State<_LibraryList> {
  final ScrollController _scroll = ScrollController();

  List<BasicListItem> get _items => _itemsForLane(widget.state, widget.lane);

  // [tabs] 连点选项卡时回到顶部；已在本页顶部则不动。
  void scrollToTop() => liteScrollToTop(
    _scroll,
    target: 'library:${widget.lane}',
    rows: _items.length,
  );

  bool _remotePlaylistAction(String key) {
    final Object? management = descriptor?.capabilities['playlistManagement'];
    return management is Map && management[key] == true;
  }

  bool get _canCreatePlaylist =>
      widget.lane == 2 &&
      (widget.controller.collectionsWritable ||
          (widget.state.searchRemote &&
              _remotePlaylistAction('createPlaylist')));

  bool get _canRenamePlaylist =>
      widget.lane == 2 &&
      (widget.controller.collectionsWritable ||
          (widget.state.searchRemote &&
              _remotePlaylistAction('renamePlaylist')));

  bool get _canDeletePlaylist =>
      widget.lane == 2 &&
      (widget.controller.collectionsWritable ||
          (widget.state.searchRemote &&
              _remotePlaylistAction('deletePlaylist')));

  ProviderDescriptor? get descriptor => widget.descriptor;

  bool get _hasMore => switch ((widget.state.searchRemote, widget.lane)) {
    (true, 1) => widget.controller.serverLikedHasMore,
    (true, 4) => widget.controller.serverAlbumsHasMore,
    _ => false,
  };

  bool get _loadingMore => switch ((widget.state.searchRemote, widget.lane)) {
    (true, 1) => widget.controller.serverLikedLoading,
    (true, 4) => widget.controller.serverAlbumsLoading,
    _ => false,
  };

  @override
  void initState() {
    super.initState();
    _scroll.addListener(_onScroll);
    WidgetsBinding.instance.addPostFrameCallback((_) => _requestMore());
  }

  @override
  void didUpdateWidget(covariant _LibraryList oldWidget) {
    super.didUpdateWidget(oldWidget);
    WidgetsBinding.instance.addPostFrameCallback((_) => _requestMore());
  }

  void _onScroll() {
    if (!_scroll.hasClients) return;
    if (_scroll.position.extentAfter < 280) _requestMore();
  }

  void _requestMore() {
    if (!mounted || _loadingMore || !_hasMore) return;
    switch ((widget.state.searchRemote, widget.lane)) {
      case (true, 1):
        unawaited(widget.controller.loadMoreServerLiked());
      case (true, 4):
        unawaited(widget.controller.loadMoreServerAlbums());
      default:
        return;
    }
  }

  @override
  void dispose() {
    _scroll
      ..removeListener(_onScroll)
      ..dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final List<BasicListItem> items = _items;
    if (items.isEmpty) {
      return ListView(
        key: PageStorageKey<String>('lite-library-${widget.lane}'),
        controller: _scroll,
        physics: const LiteScrollPhysics(
          parent: AlwaysScrollableScrollPhysics(),
        ),
        children: <Widget>[
          SizedBox(
            height: 240,
            child: Center(
              child: Padding(
                padding: const EdgeInsets.all(28),
                child: Text(
                  _emptyText(widget.state),
                  textAlign: TextAlign.center,
                  style: TextStyle(color: palette.muted, fontSize: 12),
                ),
              ),
            ),
          ),
          // [frost] 播放条浮在列表上，底部要让出它的高度。
          const SizedBox(height: liteBottomOverlayInset),
        ],
      );
    }
    return CustomScrollView(
      key: PageStorageKey<String>('lite-library-${widget.lane}'),
      controller: _scroll,
      physics: const LiteScrollPhysics(parent: AlwaysScrollableScrollPhysics()),
      slivers: <Widget>[
        SliverToBoxAdapter(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(20, 16, 20, 7),
            child: Row(
              children: <Widget>[
                Expanded(
                  child: Text(
                    '上下滑动浏览 / ${widget.title.toUpperCase()}',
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
        if (_canCreatePlaylist)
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
            final String cover = liteItemCover(widget.state, item);
            return _LibraryRow(
              item: item,
              cover: cover,
              artCache: widget.artCache,
              number: index + 1,
              onOpen: () => widget.onOpen(item.copyWith(cover: cover)),
              onMore: () => _more(context, item),
            );
          },
        ),
        if (_hasMore || _loadingMore)
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 4),
              child: Center(
                child: _loadingMore
                    ? SizedBox.square(
                        dimension: 18,
                        child: CircularProgressIndicator(
                          strokeWidth: 1.5,
                          color: palette.muted,
                        ),
                      )
                    : Text(
                        '继续向下滚动以加载更多',
                        style: TextStyle(color: palette.muted, fontSize: 9),
                      ),
              ),
            ),
          ),
        // [frost] 末行要能滚到磨砂播放条之上，不留死区也不被压住。
        const SliverToBoxAdapter(
          child: SizedBox(height: 20 + liteBottomOverlayInset),
        ),
      ],
    );
  }

  String _emptyText(BasicViewState state) {
    if (state.libraryLaneLoading(widget.lane)) {
      return '正在读取${widget.title}…';
    }
    if (widget.lane == 1 &&
        !state.searchRemote &&
        !state.localCollectionsAvailable) {
      return state.error.isEmpty ? '本地收藏尚未接入' : state.error;
    }
    if (widget.lane == 2 &&
        !state.searchRemote &&
        !state.localCollectionsAvailable) {
      return state.error.isEmpty ? '本机歌单尚未接入' : state.error;
    }
    return state.status.isNotEmpty ? state.status : '暂无${widget.title}';
  }

  Future<void> _createPlaylist(BuildContext context) async {
    final String? title = await _playlistName(context);
    if (title == null || title.isEmpty) return;
    final String status = await widget.controller.createPlaylist(title);
    if (context.mounted && status.isNotEmpty) _notice(context, status);
  }

  Future<void> _more(BuildContext context, BasicListItem item) async {
    final List<LiteDialogAction<String>> actions = <LiteDialogAction<String>>[
      if (item.kind == 'song' && widget.onOpenDetails != null)
        const LiteDialogAction<String>('查看详情', 'detail'),
      if (item.kind == 'song')
        LiteDialogAction<String>(
          widget.controller.isLiked(item.id) ? '取消红心' : '设为红心',
          'like',
        ),
      if (item.kind == 'song' &&
          (widget.controller.state.searchRemote
                  ? widget.controller.state.serverPlaylists
                  : widget.controller.state.localPlaylists)
              .isNotEmpty)
        const LiteDialogAction<String>('加入歌单', 'playlist'),
      if (_canRenamePlaylist && item.kind == 'playlist')
        const LiteDialogAction<String>('重命名歌单', 'rename'),
      if (_canDeletePlaylist && item.kind == 'playlist')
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
    if (action == 'detail') {
      if (widget.controller.resolveResultSong(item.toResult())
          case final SirenSong song) {
        widget.onOpenDetails?.call(song);
      }
    } else if (action == 'like') {
      final String status = await widget.controller.toggleLiked(item.id);
      if (context.mounted) _notice(context, status);
    } else if (action == 'playlist') {
      await _addToPlaylist(context, item);
    } else if (action == 'rename') {
      final String? title = await _playlistName(context, current: item.title);
      if (title == null || title.isEmpty) return;
      final String status = await widget.controller.renamePlaylist(
        item.id,
        title,
      );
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
      final String status = await widget.controller.deletePlaylist(item.id);
      if (context.mounted) _notice(context, status);
    }
  }

  Future<void> _addToPlaylist(BuildContext context, BasicListItem item) async {
    final List<BasicLocalPlaylist> playlists =
        widget.controller.state.searchRemote
        ? widget.controller.state.serverPlaylists
        : widget.controller.state.localPlaylists;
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
    final String status = await widget.controller.addToPlaylist(id, item.id);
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
    required this.cover,
    required this.artCache,
    required this.number,
    required this.onOpen,
    required this.onMore,
  });

  final BasicListItem item;
  final String cover;
  final BasicArtCache? artCache;
  final int number;
  final VoidCallback onOpen;
  final VoidCallback onMore;

  @override
  Widget build(BuildContext context) {
    if (kDebugMode) LitePerfMonitor.count('lite_row');
    final LitePalette palette = LitePalette.of(context);
    final String subtitle = liteItemSubtitle(item);
    return InkWell(
      onTap: onOpen,
      child: Container(
        // [row] 内容距上下分割线的留白 = (minHeight-封面)/2；11px 是 14.5px 的 3/4。
        constraints: const BoxConstraints(minHeight: 60),
        margin: const EdgeInsets.symmetric(horizontal: 20),
        padding: const EdgeInsets.symmetric(vertical: 7),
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
              cover: cover,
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
