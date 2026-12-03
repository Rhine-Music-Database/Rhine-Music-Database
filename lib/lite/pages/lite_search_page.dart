// [file] lite_search_page.dart - 区块索引: [search] [tabs] [results]
import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';

import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../../domain/search/catalog_search.dart';
import '../../provider/provider_descriptor.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_frosted.dart';
import '../widgets/lite_media_row.dart';

const Map<String, String> _kinds = <String, String>{
  'song': '歌曲',
  'artist': '歌手',
  'album': '专辑',
  'playlist': '歌单',
};
const Map<String, String> _groups = <String, String>{
  'none': '原序',
  'artist': '歌手分组',
  'album': '专辑分组',
};

// [search] 对应 Full 分类检索页；两个 Lite 入口共享 query/kind/results。
class LiteSearchPage extends StatefulWidget {
  const LiteSearchPage({
    required this.controller,
    required this.history,
    required this.onOpenResult,
    this.descriptor,
    this.onPreviousGroup,
    this.onNextGroup,
    super.key,
  });

  final BasicController controller;
  final CatalogSearchHistory history;
  final ValueChanged<Map<String, Object?>> onOpenResult;
  final ProviderDescriptor? descriptor;
  final VoidCallback? onPreviousGroup;
  final VoidCallback? onNextGroup;

  @override
  State<LiteSearchPage> createState() => _LiteSearchPageState();
}

class _LiteSearchPageState extends State<LiteSearchPage>
    with AutomaticKeepAliveClientMixin<LiteSearchPage> {
  late final TextEditingController _input = TextEditingController(
    text: widget.controller.state.query,
  );
  List<String> _recent = <String>[];
  bool _savingHistory = false;
  int _historyGeneration = 0;

  @override
  bool get wantKeepAlive => true;

  @override
  void initState() {
    super.initState();
    _loadHistory();
  }

  Future<void> _loadHistory() async {
    final int generation = ++_historyGeneration;
    final List<String> recent = await widget.history.load();
    if (mounted && generation == _historyGeneration) {
      setState(() => _recent = recent);
    }
  }

  @override
  void didUpdateWidget(covariant LiteSearchPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller != widget.controller ||
        oldWidget.descriptor?.id != widget.descriptor?.id) {
      _input.text = widget.controller.state.query;
    }
  }

  @override
  void dispose() {
    _input.dispose();
    super.dispose();
  }

  Future<void> _submit(String draft) async {
    if (_savingHistory) return;
    final String query = draft.trim();
    final int maximum = widget.descriptor?.maxQueryLength ?? 100;
    if (query.runes.length > maximum) {
      ScaffoldMessenger.of(context)
          .showSnackBar(SnackBar(content: Text('请输入 1–$maximum 字关键词')));
      return;
    }
    FocusManager.instance.primaryFocus?.unfocus();
    _input.text = query;
    await widget.controller.setQuery(query);
    if (!mounted || query.isEmpty || _savingHistory) return;
    final int generation = ++_historyGeneration;
    _savingHistory = true;
    try {
      final List<String> recent = await widget.history.remember(query);
      if (mounted && generation == _historyGeneration) {
        setState(() => _recent = recent);
      }
    } finally {
      _savingHistory = false;
    }
  }

  @override
  Widget build(BuildContext context) {
    super.build(context);
    return Column(
      children: <Widget>[
        // [frost] 让出品牌顶栏的高度。
        SizedBox(height: liteTopBarInset),
        const LitePageHeading(
          title: '音乐检索',
          index: '02',
          caption: 'SEARCH / 档案检索',
        ),
        Padding(
          padding: const EdgeInsets.fromLTRB(20, 14, 20, 8),
          child: Container(
            height: 48,
            padding: const EdgeInsets.symmetric(horizontal: 14),
            decoration: BoxDecoration(
              color: LitePalette.of(context).surface,
              border: Border.all(
                color: LitePalette.of(context).line,
                width: .8,
              ),
            ),
            child: Row(
              children: <Widget>[
                LiteIcon(
                  LiteGlyph.search,
                  size: 18,
                  color: LitePalette.of(context).muted,
                ),
                const SizedBox(width: 10),
                Expanded(
                  child: TextField(
                    key: const ValueKey<String>('lite-search-input'),
                    controller: _input,
                    textInputAction: TextInputAction.search,
                    onSubmitted: _submit,
                    style: TextStyle(
                      color: LitePalette.of(context).ink,
                      fontSize: 13,
                    ),
                    decoration: InputDecoration.collapsed(
                      hintText: '搜索歌曲、歌手、专辑或歌单',
                      hintStyle: TextStyle(
                        color: LitePalette.of(context).muted,
                        fontSize: 13,
                      ),
                    ),
                  ),
                ),
                Tooltip(
                  message: '检索',
                  child: InkWell(
                    onTap: () => _submit(_input.text),
                    child: Padding(
                      padding: const EdgeInsets.all(8),
                      child: LiteIcon(
                        LiteGlyph.arrowRight,
                        size: 18,
                        color: LitePalette.of(context).ink,
                      ),
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
        Expanded(
          child: LiteSearchResults(
            controller: widget.controller,
            onOpenResult: widget.onOpenResult,
            storageId: 'home',
            history: _recent,
            onHistorySelected: _submit,
            onPrevious: widget.onPreviousGroup,
            onNext: widget.onNextGroup,
          ),
        ),
      ],
    );
  }
}

// [results] 共用搜索结果视图；分类标签固定，结果分类单独分页。
class LiteSearchResults extends StatefulWidget {
  const LiteSearchResults({
    required this.controller,
    required this.onOpenResult,
    required this.storageId,
    this.history = const <String>[],
    this.onHistorySelected,
    this.onPrevious,
    this.onNext,
    super.key,
  });

  final BasicController controller;
  final ValueChanged<Map<String, Object?>> onOpenResult;
  final String storageId;
  final List<String> history;
  final ValueChanged<String>? onHistorySelected;
  final VoidCallback? onPrevious;
  final VoidCallback? onNext;

  @override
  State<LiteSearchResults> createState() => _LiteSearchResultsState();
}

class _LiteSearchResultsState extends State<LiteSearchResults> {
  final Map<String, GlobalKey<_LiteSearchResultPageState>> _pageKeys =
      <String, GlobalKey<_LiteSearchResultPageState>>{};
  late PageController _kindPages;
  late BasicViewState _state;
  late Object _stateKey;
  late int _kindIndex;

  static const List<String> _kindOrder = <String>[
    'song',
    'artist',
    'album',
    'playlist',
  ];

  GlobalKey<_LiteSearchResultPageState> _pageKey(String kind) =>
      _pageKeys.putIfAbsent(
        kind,
        () => GlobalKey<_LiteSearchResultPageState>(debugLabel: 'search-$kind'),
      );

  // [tabs] 连点分类选项卡：该分类的结果列表回到顶部。
  void _scrollToTop(String kind) =>
      _pageKeys[kind]?.currentState?.scrollToTop();

  @override
  void initState() {
    super.initState();
    _state = widget.controller.state;
    _stateKey = _keyFor(_state);
    _kindIndex = _indexFor(_state.searchKind);
    _kindPages = PageController(initialPage: _kindIndex);
    widget.controller.addListener(_controllerChanged);
  }

  int _indexFor(String kind) {
    final int index = _kindOrder.indexOf(kind);
    return index < 0 ? 0 : index;
  }

  Object _keyFor(BasicViewState state) => (
    query: state.query,
    kind: state.searchKind,
    group: state.searchGroup,
    groupKey: state.searchGroupKey,
    remote: state.searchRemote,
    rows: state.searchRows,
    groups: state.searchGroups,
    total: state.searchTotal,
    searchStatus: state.searchStatus,
    status: state.status,
    error: state.error,
    loading: state.loading,
    catalogLoaded: state.catalogLoaded,
    remoteLoading: widget.controller.remoteSearchLoading,
    remoteLoadingMore: widget.controller.remoteSearchLoadingMore,
    remoteHasMore: widget.controller.remoteSearchHasMore,
  );

  void _controllerChanged() {
    final BasicViewState next = widget.controller.state;
    final Object nextKey = _keyFor(next);
    final int nextIndex = _indexFor(next.searchKind);
    if (nextKey == _stateKey && nextIndex == _kindIndex) return;
    setState(() {
      _state = next;
      _stateKey = nextKey;
      _kindIndex = nextIndex;
    });
    if (_kindPages.hasClients && _kindPages.page?.round() != nextIndex) {
      _kindPages.jumpToPage(nextIndex);
    }
  }

  @override
  void didUpdateWidget(covariant LiteSearchResults oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller == widget.controller) return;
    oldWidget.controller.removeListener(_controllerChanged);
    widget.controller.addListener(_controllerChanged);
    _controllerChanged();
  }

  void _activateKind(int index) {
    final String kind = _kindOrder[index];
    _kindIndex = index;
    if (widget.controller.state.searchKind != kind) {
      widget.controller.setSearchKind(kind);
    }
  }

  void _selectKind(Object value) {
    final int index = _indexFor(value as String);
    if (index == _kindIndex) return;
    _kindPages.jumpToPage(index);
  }

  void _onScroll() {
    final BasicController controller = widget.controller;
    if (controller.state.searchRemote &&
        controller.remoteSearchHasMore &&
        !controller.remoteSearchLoading &&
        !controller.remoteSearchLoadingMore) {
      unawaited(controller.loadMoreRemoteSearch());
    }
  }

  @override
  void dispose() {
    widget.controller.removeListener(_controllerChanged);
    _kindPages.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => Column(
    crossAxisAlignment: CrossAxisAlignment.stretch,
    children: <Widget>[
      _filters(_state),
      Expanded(
        child: LiteEdgeSwipeBridge(
          consume: true,
          pointerHandoff: true,
          onPrevious: _kindIndex == 0 ? widget.onPrevious : null,
          onNext: _kindIndex == _kindOrder.length - 1 ? widget.onNext : null,
          child: PageView.builder(
            key: const ValueKey<String>('lite-search-filter-pager'),
            controller: _kindPages,
            itemCount: _kindOrder.length,
            physics: const LiteScrollPhysics(parent: PageScrollPhysics()),
            onPageChanged: _activateKind,
            itemBuilder: (BuildContext context, int index) =>
                _LiteSearchResultPage(
                  key: _pageKey(_kindOrder[index]),
                  controller: widget.controller,
                  state: _state,
                  kind: _kindOrder[index],
                  active: _kindIndex == index,
                  storageId: '${widget.storageId}-${_kindOrder[index]}',
                  history: widget.history,
                  onHistorySelected: widget.onHistorySelected,
                  onOpenResult: widget.onOpenResult,
                  onNearEnd: _onScroll,
                ),
          ),
        ),
      ),
    ],
  );

  // [frost] 分类/分组两排选项卡共用同一块亚克力板，交界不画受光边。
  Widget _filters(BasicViewState state) => LiteFrostedPanel(
    topEdge: false,
    child: Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: <Widget>[
        LiteSegmentedTabs(
          items: <LiteTabItem>[
            for (final MapEntry<String, String> kind in _kinds.entries)
              LiteTabItem(kind.value, kind.key),
          ],
          selected: state.searchKind,
          onSelected: _selectKind,
          onDoubleTap: (Object value) => _scrollToTop(value as String),
          translucent: true,
        ),
        if (state.searchKind == 'song' && !state.searchRemote) ...<Widget>[
          Divider(
            height: .7,
            thickness: .7,
            color: LitePalette.of(context).line,
          ),
          LiteSegmentedTabs(
            items: <LiteTabItem>[
              for (final MapEntry<String, String> group in _groups.entries)
                LiteTabItem(group.value, group.key),
            ],
            selected: state.searchGroup,
            onSelected: (Object value) =>
                widget.controller.setSearchGroup(value as String),
            onDoubleTap: (Object value) => _scrollToTop(_kindOrder[_kindIndex]),
            translucent: true,
          ),
        ],
      ],
    ),
  );
}

class _LiteSearchResultPage extends StatefulWidget {
  const _LiteSearchResultPage({
    super.key,
    required this.controller,
    required this.state,
    required this.kind,
    required this.active,
    required this.storageId,
    required this.history,
    required this.onHistorySelected,
    required this.onOpenResult,
    required this.onNearEnd,
  });

  final BasicController controller;
  final BasicViewState state;
  final String kind;
  final bool active;
  final String storageId;
  final List<String> history;
  final ValueChanged<String>? onHistorySelected;
  final ValueChanged<Map<String, Object?>> onOpenResult;
  final VoidCallback onNearEnd;

  @override
  State<_LiteSearchResultPage> createState() => _LiteSearchResultPageState();
}

class _LiteSearchResultPageState extends State<_LiteSearchResultPage> {
  final ScrollController _scroll = ScrollController();

  // [tabs] 连点分类选项卡时回到顶部。
  void scrollToTop() =>
      liteScrollToTop(_scroll, target: 'search:${widget.kind}');

  @override
  void initState() {
    super.initState();
    _scroll.addListener(_onScroll);
  }

  void _onScroll() {
    if (!widget.active ||
        !_scroll.hasClients ||
        _scroll.position.extentAfter >= 260) {
      return;
    }
    widget.onNearEnd();
  }

  @override
  void didUpdateWidget(covariant _LiteSearchResultPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.active &&
        (!oldWidget.active ||
            oldWidget.state.searchRows != widget.state.searchRows)) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) _onScroll();
      });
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
    if (kDebugMode) LitePerfMonitor.count('search_page_build');
    final BasicViewState state = widget.state;
    final bool selected = state.searchKind == widget.kind;
    final bool hasQuery = state.query.trim().isNotEmpty;
    final bool grouped =
        selected &&
        widget.kind == 'song' &&
        state.searchGroup != 'none' &&
        state.searchGroupKey.isEmpty &&
        state.searchGroups.isNotEmpty;
    final List<Map<String, Object?>> rows = selected
        ? state.searchGroupKey.isEmpty
              ? state.searchRows
              : widget.controller.searchGroupRows() ?? state.searchRows
        : const <Map<String, Object?>>[];
    final List<String> groupNames = state.searchGroups.keys.toList();
    final bool loading =
        selected &&
        hasQuery &&
        (state.searchRemote
            ? widget.controller.remoteSearchLoading
            : state.loading);
    final bool loadingMore =
        selected &&
        state.searchRemote &&
        widget.controller.remoteSearchLoadingMore;
    return CustomScrollView(
      key: PageStorageKey<String>('lite-search-${widget.storageId}'),
      controller: _scroll,
      primary: false,
      physics: const LiteScrollPhysics(parent: AlwaysScrollableScrollPhysics()),
      slivers: <Widget>[
        if (state.searchGroupKey.isNotEmpty && selected)
          SliverToBoxAdapter(
            child: LiteSettingRow(
              title: state.searchGroupKey,
              value: '全部分组',
              onTap: widget.controller.clearSearchGroup,
            ),
          ),
        if (loading)
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.symmetric(horizontal: 20),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: <Widget>[
                  LinearProgressIndicator(
                    color: LitePalette.amber,
                    backgroundColor: LitePalette.of(context).line,
                  ),
                  const SizedBox(height: 8),
                  Text(
                    '检索中…',
                    style: TextStyle(
                      color: LitePalette.of(context).muted,
                      fontSize: 10,
                    ),
                  ),
                ],
              ),
            ),
          ),
        if (!loading && !hasQuery)
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.all(16),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: <Widget>[
                  // const Text('输入歌曲、歌手、专辑或歌单名称'),
                  if (widget.history.isNotEmpty) ...<Widget>[
                    const SizedBox(height: 12),
                    const Text('最近搜索'),
                    Wrap(
                      spacing: 8,
                      runSpacing: 8,
                      children: <Widget>[
                        for (final String query in widget.history)
                          SizedBox(
                            width: 150,
                            child: LiteChoiceBox(
                              label: query,
                              selected: false,
                              onTap: () =>
                                  widget.onHistorySelected?.call(query),
                            ),
                          ),
                      ],
                    ),
                  ],
                ],
              ),
            ),
          )
        else if (!loading && selected && grouped)
          SliverList.builder(
            itemCount: groupNames.length,
            itemBuilder: (context, index) => LiteSettingRow(
              title: groupNames[index],
              value: '${state.searchGroups[groupNames[index]]!.length} 首',
              onTap: () =>
                  widget.controller.expandSearchGroup(groupNames[index]),
            ),
          )
        else if (!loading && rows.isNotEmpty)
          SliverList.builder(
            itemCount: rows.length + (loadingMore ? 1 : 0),
            itemBuilder: (context, index) {
              if (index == rows.length) {
                return const Padding(
                  padding: EdgeInsets.all(18),
                  child: Center(
                    child: SizedBox.square(
                      dimension: 18,
                      child: CircularProgressIndicator(strokeWidth: 1.5),
                    ),
                  ),
                );
              }
              return LiteResultRow(
                result: rows[index],
                artCache: widget.controller.artCache,
                onOpen: () => widget.onOpenResult(rows[index]),
              );
            },
          )
        else if (!loading)
          SliverToBoxAdapter(
            child: Padding(
              padding: const EdgeInsets.all(16),
              child: Text(
                selected
                    ? !state.searchRemote &&
                              !state.catalogLoaded &&
                              state.error.isNotEmpty
                          ? state.error
                          : state.searchStatus.isNotEmpty
                          ? state.searchStatus
                          : state.status.isNotEmpty
                          ? state.status
                          : '暂无匹配档案'
                    : '左右滑动加载${_kinds[widget.kind]}结果',
              ),
            ),
          ),
        // [frost] 末行要能滚到磨砂播放条之上。
        const SliverToBoxAdapter(
          child: SizedBox(height: liteBottomOverlayInset),
        ),
      ],
    );
  }
}
