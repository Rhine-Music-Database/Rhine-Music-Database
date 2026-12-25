// [file] lite_discover_page.dart - 区块索引: [mapper] [discover] [history] [feed] [filters]
import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:material_ui/material_ui.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../../provider/provider_descriptor.dart';
import '../../provider/provider_gateway.dart';
import '../app/lite_theme.dart';
import '../debug/lite_perf.dart';
import '../navigation/lite_navigation.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_frosted.dart';
import '../widgets/lite_media_row.dart';

// [mapper] Full 对应 `basic_discover_mapper.dart` / `portrait_discover_page.dart`。
List<LitePage> liteDiscoveryPages({
  required ProviderDescriptor? descriptor,
  required ProviderGateway? gateway,
  required bool loggedIn,
  required List<SirenSong> history,
  required ValueChanged<SirenSong> onOpenHistory,
  required ValueChanged<Map<String, Object?>> onOpenResult,
  int resetGeneration = 0,
  VoidCallback? onPreviousGroup,
  VoidCallback? onNextGroup,
  BasicArtCache? artCache,
}) {
  final String provider = descriptor?.id ?? '';
  final Map<String, String> tabs = <String, String>{};
  if (descriptor != null && descriptor.discoverEnabled) {
    for (final Map<String, Object?> raw in descriptor.discoverTabs) {
      final String id = '${raw['id'] ?? ''}'.trim();
      final String label = '${raw['label'] ?? ''}'.trim();
      if (id.isNotEmpty) tabs.putIfAbsent(id, () => label.isEmpty ? id : label);
    }
  }
  if (tabs.isEmpty) {
    return <LitePage>[
      LitePage(
        'discover',
        LiteTab.discover,
        (context) {
          final String status = switch (descriptor) {
            null => '音乐平台尚未装载',
            _ when !descriptor.discoverEnabled => '${descriptor.name}不提供发现页',
            _ => '暂无内容',
          };
          return ListView(
            physics: const AlwaysScrollableScrollPhysics(),
            children: <Widget>[
              SizedBox(height: 240, child: Center(child: Text(status))),
            ],
          );
        },
        onRefresh: () async {},
        revision: descriptor,
      ),
    ];
  }

  return <LitePage>[
    LitePage(
      'discover',
      LiteTab.discover,
      (context) => LiteDiscoverPage(
        provider: provider,
        tabs: tabs,
        gateway: gateway,
        loggedIn: loggedIn,
        history: history,
        artCache: artCache,
        onOpenHistory: onOpenHistory,
        onOpenResult: onOpenResult,
        resetGeneration: resetGeneration,
        onPreviousGroup: onPreviousGroup,
        onNextGroup: onNextGroup,
      ),
      revision: (
        provider,
        gateway,
        artCache,
        resetGeneration,
        loggedIn,
        history.map((song) => '${song.id}\u0000${song.cover}').join('\u0000'),
      ),
    ),
  ];
}

// [discover] 发现内容内部分页；标签条固定在视口外。
class LiteDiscoverPage extends StatefulWidget {
  const LiteDiscoverPage({
    required this.provider,
    required this.tabs,
    required this.gateway,
    required this.loggedIn,
    required this.history,
    required this.onOpenHistory,
    required this.onOpenResult,
    this.resetGeneration = 0,
    this.onPreviousGroup,
    this.onNextGroup,
    this.artCache,
    super.key,
  });

  final String provider;
  final Map<String, String> tabs;
  final ProviderGateway? gateway;
  final bool loggedIn;
  final List<SirenSong> history;
  final ValueChanged<SirenSong> onOpenHistory;
  final ValueChanged<Map<String, Object?>> onOpenResult;
  final int resetGeneration;
  final VoidCallback? onPreviousGroup;
  final VoidCallback? onNextGroup;
  final BasicArtCache? artCache;

  @override
  State<LiteDiscoverPage> createState() => _LiteDiscoverPageState();
}

class _LiteDiscoverPageState extends State<LiteDiscoverPage> {
  late final ValueNotifier<String> _selected;
  late PageController _pages;
  final Map<String, GlobalKey<_DiscoveryFeedState>> _feedKeys =
      <String, GlobalKey<_DiscoveryFeedState>>{};
  final GlobalKey<_DiscoveryHistoryState> _historyKey =
      GlobalKey<_DiscoveryHistoryState>(debugLabel: 'discover-history');

  String _pageId(String tab) => 'discover:${widget.provider}:$tab';

  @override
  void initState() {
    super.initState();
    _selected = ValueNotifier<String>(widget.tabs.keys.first);
    _pages = PageController(initialPage: 0, keepPage: false);
  }

  @override
  void didUpdateWidget(covariant LiteDiscoverPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.resetGeneration != widget.resetGeneration ||
        oldWidget.provider != widget.provider ||
        !widget.tabs.containsKey(_selected.value)) {
      _selected.value = widget.tabs.keys.first;
      _feedKeys.removeWhere(
        (String tab, GlobalKey<_DiscoveryFeedState> key) =>
            !widget.tabs.containsKey(tab),
      );
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted && _pages.hasClients) _pages.jumpToPage(0);
      });
    }
  }

  void _select(String tab) {
    final int index = widget.tabs.keys.toList().indexOf(tab);
    if (index < 0) return;
    _selected.value = tab;
    if (_pages.hasClients) {
      _pages.animateToPage(
        index,
        duration: const Duration(milliseconds: 260),
        curve: Curves.easeOutCubic,
      );
    }
  }

  GlobalKey<_DiscoveryFeedState> _feedKey(String tab) => _feedKeys.putIfAbsent(
    tab,
    () => GlobalKey<_DiscoveryFeedState>(debugLabel: 'discover-$tab'),
  );

  Future<void> _refreshActive() async {
    if (_selected.value == 'history') {
      setState(() {});
      return;
    }
    await _feedKey(_selected.value).currentState?.refresh();
  }

  // [tabs] 连点选项卡：该标签的内容流回到顶部。
  void _scrollToTop(String tab) {
    if (tab == 'history') {
      _historyKey.currentState?.scrollToTop();
      return;
    }
    _feedKeys[tab]?.currentState?.scrollToTop();
  }

  @override
  void dispose() {
    _selected.dispose();
    _pages.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    // [pager] 标签高亮只更新标签条和边缘手势层；同一个 PageView widget
    // 作为 ValueListenableBuilder 的 child 原样复用，避免切标签重建内容页。
    final Widget pager = PageView.builder(
      key: const ValueKey<String>('lite-discover-pager'),
      controller: _pages,
      allowImplicitScrolling: true,
      itemCount: widget.tabs.length,
      physics: const LiteScrollPhysics(parent: PageScrollPhysics()),
      onPageChanged: (int index) {
        final String tab = widget.tabs.keys.elementAt(index);
        if (tab != _selected.value) _selected.value = tab;
      },
      itemBuilder: (BuildContext context, int index) {
        final String tab = widget.tabs.keys.elementAt(index);
        return _KeepAliveDiscovery(
          key: ValueKey<String>(tab),
          child: tab == 'history'
              ? _DiscoveryHistory(
                  key: _historyKey,
                  history: widget.history,
                  artCache: widget.artCache,
                  onOpen: widget.onOpenHistory,
                  storageKey: _pageId(tab),
                )
              : _DiscoveryFeed(
                  key: _feedKey(tab),
                  tab: tab,
                  gateway: widget.gateway,
                  loggedIn: widget.loggedIn,
                  artCache: widget.artCache,
                  onOpen: widget.onOpenResult,
                  storageKey: _pageId(tab),
                ),
        );
      },
    );
    return Column(
      children: <Widget>[
        ValueListenableBuilder<String>(
          valueListenable: _selected,
          builder: (BuildContext context, String selected, Widget? child) =>
              GestureDetector(
                behavior: HitTestBehavior.opaque,
                onHorizontalDragStart: (_) {},
                onHorizontalDragUpdate: (_) {},
                child: LiteFrostedPanel(
                  // [frost] 选项卡排紧贴品牌顶栏下沿：不画顶边，从品牌板的分隔线
                  // 直接延续着色，交界处没有缝。
                  topEdge: false,
                  child: LiteSegmentedTabs(
                    key: const ValueKey<String>('lite-discover-tabs'),
                    items: <LiteTabItem>[
                      for (final MapEntry<String, String> entry
                          in widget.tabs.entries)
                        LiteTabItem(entry.value, entry.key),
                    ],
                    selected: selected,
                    onSelected: (Object value) => _select(value as String),
                    onDoubleTap: (Object value) =>
                        _scrollToTop(value as String),
                    translucent: true,
                  ),
                ),
              ),
        ),
        Expanded(
          child: LitePullToRefresh(
            name: 'discover',
            onRefresh: _refreshActive,
            child: ValueListenableBuilder<String>(
              valueListenable: _selected,
              child: pager,
              builder: (BuildContext context, String selected, Widget? child) =>
                  LiteEdgeSwipeBridge(
                    onPrevious: widget.tabs.keys.first == selected
                        ? widget.onPreviousGroup
                        : null,
                    onNext: widget.tabs.keys.last == selected
                        ? widget.onNextGroup
                        : null,
                    pointerHandoff: true,
                    child: child!,
                  ),
            ),
          ),
        ),
      ],
    );
  }
}

class _KeepAliveDiscovery extends StatefulWidget {
  const _KeepAliveDiscovery({required super.key, required this.child});

  final Widget child;

  @override
  State<_KeepAliveDiscovery> createState() => _KeepAliveDiscoveryState();
}

class _KeepAliveDiscoveryState extends State<_KeepAliveDiscovery>
    with AutomaticKeepAliveClientMixin<_KeepAliveDiscovery> {
  @override
  bool get wantKeepAlive => true;

  @override
  Widget build(BuildContext context) {
    if (kDebugMode) LitePerfMonitor.count('discover_page_build');
    super.build(context);
    return widget.child;
  }
}

// [history] 本地播放历史。
class _DiscoveryHistory extends StatefulWidget {
  const _DiscoveryHistory({
    super.key,
    required this.history,
    required this.onOpen,
    required this.artCache,
    required this.storageKey,
  });

  final List<SirenSong> history;
  final ValueChanged<SirenSong> onOpen;
  final BasicArtCache? artCache;
  final String storageKey;

  @override
  State<_DiscoveryHistory> createState() => _DiscoveryHistoryState();
}

class _DiscoveryHistoryState extends State<_DiscoveryHistory> {
  final ScrollController _scroll = ScrollController();

  void scrollToTop() => liteScrollToTop(_scroll, target: 'discover:history');

  @override
  void dispose() {
    _scroll.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    if (widget.history.isEmpty) {
      return ListView(
        controller: _scroll,
        physics: const AlwaysScrollableScrollPhysics(
          parent: LiteScrollPhysics(),
        ),
        children: const <Widget>[
          SizedBox(height: 240, child: Center(child: Text('还没有播放记录'))),
        ],
      );
    }
    return ListView.builder(
      key: PageStorageKey<String>(widget.storageKey),
      controller: _scroll,
      physics: const AlwaysScrollableScrollPhysics(parent: LiteScrollPhysics()),
      // [frost] 末行要能滚到磨砂播放条之上。
      padding: const EdgeInsets.only(bottom: liteBottomOverlayInset),
      itemCount: widget.history.length,
      itemBuilder: (context, index) {
        final SirenSong song = widget.history[index];
        return LiteResultRow(
          result: song.toTrack(),
          artCache: widget.artCache,
          onOpen: () => widget.onOpen(song),
        );
      },
    );
  }
}

// [feed] 单标签的远端发现流。
class _DiscoveryFeed extends StatefulWidget {
  const _DiscoveryFeed({
    super.key,
    required this.tab,
    required this.gateway,
    required this.loggedIn,
    required this.artCache,
    required this.onOpen,
    required this.storageKey,
  });

  final String tab;
  final ProviderGateway? gateway;
  final bool loggedIn;
  final BasicArtCache? artCache;
  final ValueChanged<Map<String, Object?>> onOpen;
  final String storageKey;

  @override
  State<_DiscoveryFeed> createState() => _DiscoveryFeedState();
}

class _DiscoveryFeedState extends State<_DiscoveryFeed> {
  final ScrollController _scroll = ScrollController();
  List<Map<String, Object?>> _items = const <Map<String, Object?>>[];
  List<String> _categories = const <String>[];
  List<String> _areas = const <String>[];
  String _category = '全部';
  String _area = '5';
  String? _error;
  int _nextOffset = 0;
  int _generation = 0;
  bool _loading = false;
  bool _more = false;

  /// 下拉刷新进行中：RefreshIndicator 已经有一个加载圈，footer 不再画第二个
  /// （否则清空列表后 footer 大圈与顶部的刷新圈同屏出现）。
  bool _refreshing = false;

  String? get _availability {
    if (widget.gateway == null) return '音乐平台尚未装载';
    if (widget.loggedIn) return null;
    return switch (widget.tab) {
      'artists' => '登录后查看收藏歌手',
      'daily' || 'guess' => '登录后查看每日推荐',
      _ => null,
    };
  }

  @override
  void initState() {
    super.initState();
    _scroll.addListener(_onScroll);
    _restart();
  }

  @override
  void didUpdateWidget(covariant _DiscoveryFeed oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.gateway != widget.gateway ||
        oldWidget.loggedIn != widget.loggedIn ||
        oldWidget.tab != widget.tab) {
      _categories = const <String>[];
      _areas = const <String>[];
      _category = '全部';
      _area = '5';
      _restart();
    }
  }

  void _restart() {
    _generation++;
    _items = const <Map<String, Object?>>[];
    _nextOffset = 0;
    _loading = false;
    _more = false;
    _error = null;
    unawaited(_load());
    if (widget.tab == 'categories' && _categories.isEmpty) {
      unawaited(_loadCategories());
    }
  }

  Future<void> refresh() async {
    final int generation = ++_generation;
    setState(() {
      _items = const <Map<String, Object?>>[];
      _nextOffset = 0;
      _loading = false;
      _more = false;
      _error = null;
      _refreshing = true;
    });
    try {
      await Future.wait(<Future<void>>[
        _load(),
        if (widget.tab == 'categories') _loadCategories(force: true),
      ]);
    } finally {
      // _load/_loadCategories 内部吞异常；这里保底把刷新态收掉，footer 恢复
      // 正常分支（失败时显示错误 + 重试，仍然只有一个 RefreshIndicator 的圈）。
      if (_isCurrent(generation) && _refreshing) {
        setState(() => _refreshing = false);
      }
    }
  }

  bool _isCurrent(int generation) => mounted && generation == _generation;

  // [tabs] 连点选项卡时回到顶部。
  void scrollToTop() => liteScrollToTop(
    _scroll,
    target: 'discover:${widget.tab}',
    rows: _items.length,
  );

  void _onScroll() {
    if (_scroll.hasClients && _scroll.position.extentAfter < 320) {
      unawaited(_load());
    }
  }

  Future<void> _loadCategories({bool force = false}) async {
    final ProviderGateway? gateway = widget.gateway;
    if (gateway == null) return;
    final int generation = _generation;
    try {
      final List<String> names = await gateway.discoverCategories();
      if (_isCurrent(generation) &&
          (force || _categories.isEmpty) &&
          names.isNotEmpty) {
        setState(() => _categories = <String>{'全部', ...names}.toList());
      }
    } on Object {
      // [fallback] 分类接口不可用时保留已返回内容。
    }
  }

  Future<void> _load() async {
    final ProviderGateway? gateway = widget.gateway;
    if (gateway == null || _availability != null || _loading) return;
    final Stopwatch? perf = kDebugMode ? (Stopwatch()..start()) : null;
    final int generation = _generation;
    setState(() {
      _loading = true;
      _error = null;
    });
    try {
      final Map<String, Object?> page = await gateway.discover(
        tab: widget.tab,
        start: _nextOffset,
        category: _category,
        area: _area,
      );
      if (!_isCurrent(generation)) return;
      final Object? rawItems = page['items'];
      final List<Map<String, Object?>> items = <Map<String, Object?>>[
        for (final Object? row
            in rawItems is List ? rawItems : const <Object?>[])
          if (row is Map && row.keys.every((key) => key is String))
            row.cast<String, Object?>(),
      ];
      final int rawCount = int.tryParse('${page['rawCount']}') ?? items.length;
      setState(() {
        _items = <Map<String, Object?>>[..._items, ...items];
        _nextOffset += rawCount;
        _more = page['more'] == true && rawCount > 0;
        _loading = false;
        final List<String> categories = _strings(page['category']);
        if (categories.isNotEmpty) {
          _categories = <String>{'全部', ...categories}.toList();
        }
        final List<String> areas = _strings(page['areas']);
        if (areas.isNotEmpty) _areas = areas;
      });
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) _onScroll();
      });
      if (kDebugMode) {
        LitePerfMonitor.duration('discover_load', perf!.elapsed);
        LitePerfMonitor.event('discover_load', <String, Object?>{
          'tab': widget.tab,
          'items': _items.length,
        });
      }
    } on Object catch (error) {
      if (kDebugMode) {
        LitePerfMonitor.event('discover_error', <String, Object?>{
          'tab': widget.tab,
          'error': error,
        });
      }
      if (!_isCurrent(generation)) return;
      setState(() {
        _error = '$error'.replaceFirst('ProviderRequestError: ', '');
        _loading = false;
      });
    }
  }

  static List<String> _strings(Object? value) => value is List
      ? <String>{
          for (final Object? label in value)
            if (label != null && '$label'.trim().isNotEmpty) '$label',
        }.toList()
      : const <String>[];

  @override
  Widget build(BuildContext context) {
    final String? unavailable = _availability;
    if (unavailable != null) {
      return ListView(
        physics: const AlwaysScrollableScrollPhysics(
          parent: LiteScrollPhysics(),
        ),
        children: <Widget>[
          SizedBox(height: 240, child: Center(child: Text(unavailable))),
        ],
      );
    }
    final bool showFooter =
        _loading || _more || _error != null || _items.isEmpty;
    return Column(
      children: <Widget>[
        if (_categories.isNotEmpty)
          _filter(context, '分类', _categories, _category, (value) {
            if (value == _category) return;
            setState(() => _category = value);
            _restart();
          }),
        if (_areas.isNotEmpty)
          _filter(context, '地区', _areas, _area, (value) {
            if (value == _area) return;
            setState(() => _area = value);
            _restart();
          }),
        Expanded(
          child: ListView.builder(
            key: PageStorageKey<String>(
              '${widget.storageKey}:$_category:$_area',
            ),
            controller: _scroll,
            physics: const AlwaysScrollableScrollPhysics(
              parent: LiteScrollPhysics(),
            ),
            // [frost] 末行要能滚到磨砂播放条之上。
            padding: const EdgeInsets.only(bottom: liteBottomOverlayInset),
            itemCount: _items.length + (showFooter ? 1 : 0),
            itemBuilder: (context, index) {
              if (index == _items.length) {
                return Center(
                  child: Padding(
                    padding: const EdgeInsets.all(16),
                    child: switch ((_refreshing, _loading, _error, _more)) {
                      // 下拉刷新中：加载圈交给 RefreshIndicator，footer 只占位。
                      (true, _, _, _) => const SizedBox.shrink(),
                      (_, true, _, _) => const CircularProgressIndicator(),
                      (_, _, final String error, _) => Column(
                        children: <Widget>[
                          Text(error),
                          LiteTerminalButton(label: '重试', onPressed: _load),
                        ],
                      ),
                      (_, _, _, true) => const SizedBox.square(
                        dimension: 18,
                        child: CircularProgressIndicator(strokeWidth: 1.5),
                      ),
                      _ => const Text('暂无内容'),
                    },
                  ),
                );
              }
              final Map<String, Object?> item = _items[index];
              return LiteResultRow(
                result: item,
                artCache: widget.artCache,
                onOpen: () => widget.onOpen(item),
              );
            },
          ),
        ),
      ],
    );
  }

  @override
  void dispose() {
    _scroll
      ..removeListener(_onScroll)
      ..dispose();
    super.dispose();
  }

  // [filters] 分类与地区筛选条。
  Widget _filter(
    BuildContext context,
    String title,
    List<String> values,
    String selected,
    ValueChanged<String> onSelect,
  ) => Align(
    alignment: Alignment.centerLeft,
    child: Padding(
      padding: const EdgeInsets.symmetric(horizontal: 16),
      child: LiteTerminalButton(
        key: ValueKey<String>('lite-discover-filter-$title'),
        label: '$title / ${selected.isEmpty ? '全部' : selected}',
        icon: LiteGlyph.chevronDown,
        onPressed: () async {
          const String cancelled = '\u0000';
          final String choice =
              await showLiteDialog<String>(
                context: context,
                title: title,
                child: Column(
                  mainAxisSize: MainAxisSize.min,
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: <Widget>[
                    for (final String value in values)
                      Padding(
                        padding: const EdgeInsets.only(bottom: 8),
                        child: LiteChoiceBox(
                          label: value,
                          selected: value == selected,
                          onTap: () => Navigator.of(context).pop(value),
                        ),
                      ),
                  ],
                ),
                actions: const <LiteDialogAction<String>>[
                  LiteDialogAction<String>('取消', cancelled),
                ],
              ) ??
              cancelled;
          if (choice != cancelled) onSelect(choice);
        },
      ),
    ),
  );
}
