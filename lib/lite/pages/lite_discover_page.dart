import 'dart:async';

import 'package:flutter/material.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../../provider/provider_descriptor.dart';
import '../../provider/provider_gateway.dart';
import '../app/lite_theme.dart';
import '../navigation/lite_navigation.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_media_row.dart';

/// Full projects the same descriptor and gateway into
/// `lib/basic/basic_discover_mapper.dart` and `lib/hud/portrait/portrait_discover_page.dart`.
List<LitePage> liteDiscoveryPages({
  required ProviderDescriptor? descriptor,
  required ProviderGateway? gateway,
  required bool loggedIn,
  required List<SirenSong> history,
  required ValueChanged<String> onSelectPage,
  required ValueChanged<SirenSong> onOpenHistory,
  required ValueChanged<Map<String, Object?>> onOpenResult,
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
      LitePage('discover', LiteTab.discover, (context) {
        final String status = switch (descriptor) {
          null => '音乐平台尚未装载',
          _ when !descriptor.discoverEnabled => '${descriptor.name}不提供发现页',
          _ => '暂无内容',
        };
        return Center(child: Text(status));
      }),
    ];
  }

  String pageId(String tab) => 'discover:$provider:$tab';

  return <LitePage>[
    for (final String tab in tabs.keys)
      LitePage(pageId(tab), LiteTab.discover, (context) {
        return Column(
          children: <Widget>[
            _DiscoverTabs(
              tabs: tabs,
              selected: tab,
              onSelect: (id) => onSelectPage(pageId(id)),
            ),
            Expanded(
              child: tab == 'history'
                  ? _DiscoveryHistory(
                      history: history,
                      artCache: artCache,
                      onOpen: onOpenHistory,
                      storageKey: pageId(tab),
                    )
                  : _DiscoveryFeed(
                      tab: tab,
                      gateway: gateway,
                      loggedIn: loggedIn,
                      artCache: artCache,
                      onOpen: onOpenResult,
                      storageKey: pageId(tab),
                    ),
            ),
          ],
        );
      }),
  ];
}

class _DiscoverTabs extends StatefulWidget {
  const _DiscoverTabs({
    required this.tabs,
    required this.selected,
    required this.onSelect,
  });

  final Map<String, String> tabs;
  final String selected;
  final ValueChanged<String> onSelect;

  @override
  State<_DiscoverTabs> createState() => _DiscoverTabsState();
}

class _DiscoverTabsState extends State<_DiscoverTabs> {
  final ScrollController _controller = ScrollController(
    keepScrollOffset: false,
  );
  final GlobalKey _selection = GlobalKey();
  bool _fadeLeft = false;
  bool _fadeRight = false;
  bool _queued = false;

  @override
  void initState() {
    super.initState();
    _controller.addListener(_queueFades);
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      final BuildContext? selected = _selection.currentContext;
      if (selected != null && _controller.hasClients) {
        // Scroll this strip alone. Scrollable.ensureVisible would also scroll
        // the enclosing horizontal PageView during page construction.
        final RenderObject? render = selected.findRenderObject();
        if (render != null) {
          unawaited(_controller.position.ensureVisible(render, alignment: .5));
        }
      }
      _queueFades();
    });
  }

  void _queueFades() {
    if (_queued || !mounted) return;
    _queued = true;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      _queued = false;
      if (!mounted || !_controller.hasClients) return;
      final ScrollPosition position = _controller.position;
      if (!position.hasContentDimensions) return;
      final bool left = position.extentBefore > .5;
      final bool right = position.extentAfter > .5;
      if (left == _fadeLeft && right == _fadeRight) return;
      setState(() {
        _fadeLeft = left;
        _fadeRight = right;
      });
    });
    WidgetsBinding.instance.ensureVisualUpdate();
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return LayoutBuilder(
      builder: (context, constraints) {
        return Stack(
          children: <Widget>[
            NotificationListener<ScrollMetricsNotification>(
              onNotification: (_) {
                _queueFades();
                return false;
              },
              child: SingleChildScrollView(
                key: const ValueKey<String>('lite-discover-tabs'),
                controller: _controller,
                scrollDirection: Axis.horizontal,
                // The tab strip claims every horizontal drag started on it,
                // even with no overflow or when it reaches a scroll edge.
                physics: const AlwaysScrollableScrollPhysics(
                  parent: ClampingScrollPhysics(),
                ),
                child: ConstrainedBox(
                  constraints: BoxConstraints(minWidth: constraints.maxWidth),
                  child: Padding(
                    padding: const EdgeInsets.symmetric(horizontal: 18),
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      mainAxisAlignment: MainAxisAlignment.spaceEvenly,
                      children: <Widget>[
                        for (final MapEntry<String, String> entry
                            in widget.tabs.entries)
                          Semantics(
                            key: entry.key == widget.selected
                                ? _selection
                                : null,
                            selected: entry.key == widget.selected,
                            button: true,
                            child: InkWell(
                              onTap: () => widget.onSelect(entry.key),
                              child: Container(
                                height: 48,
                                alignment: Alignment.center,
                                padding: const EdgeInsets.symmetric(
                                  horizontal: 12,
                                ),
                                decoration: BoxDecoration(
                                  color: entry.key == widget.selected
                                      ? palette.surface
                                      : Colors.transparent,
                                  border: Border(
                                    left: BorderSide(
                                      color: palette.line,
                                      width: .7,
                                    ),
                                    top: BorderSide(
                                      color: palette.line,
                                      width: .7,
                                    ),
                                    right: BorderSide(
                                      color: palette.line,
                                      width: .7,
                                    ),
                                    bottom: BorderSide(
                                      color: entry.key == widget.selected
                                          ? LitePalette.amber
                                          : palette.line,
                                      width: entry.key == widget.selected
                                          ? 2
                                          : .7,
                                    ),
                                  ),
                                ),
                                child: Text(
                                  entry.value,
                                  maxLines: 1,
                                  softWrap: false,
                                  style: TextStyle(
                                    color: entry.key == widget.selected
                                        ? palette.ink
                                        : palette.muted,
                                  ),
                                ),
                              ),
                            ),
                          ),
                      ],
                    ),
                  ),
                ),
              ),
            ),
            if (_fadeLeft) _fade(palette.paper, left: true),
            if (_fadeRight) _fade(palette.paper, left: false),
          ],
        );
      },
    );
  }

  Widget _fade(Color paper, {required bool left}) => Positioned(
    top: 0,
    bottom: 0,
    left: left ? 0 : null,
    right: left ? null : 0,
    width: 18,
    child: IgnorePointer(
      key: ValueKey<String>(
        left ? 'lite-discover-left' : 'lite-discover-right',
      ),
      child: DecoratedBox(
        decoration: BoxDecoration(
          gradient: LinearGradient(
            begin: left ? Alignment.centerLeft : Alignment.centerRight,
            end: left ? Alignment.centerRight : Alignment.centerLeft,
            colors: <Color>[paper, paper.withValues(alpha: 0)],
          ),
        ),
      ),
    ),
  );
}

class _DiscoveryHistory extends StatelessWidget {
  const _DiscoveryHistory({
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
  Widget build(BuildContext context) {
    if (history.isEmpty) return const Center(child: Text('还没有播放记录'));
    return ListView.builder(
      key: PageStorageKey<String>(storageKey),
      itemCount: history.length,
      itemBuilder: (context, index) {
        final SirenSong song = history[index];
        return LiteResultRow(
          result: song.toTrack(),
          artCache: artCache,
          onOpen: () => onOpen(song),
        );
      },
    );
  }
}

class _DiscoveryFeed extends StatefulWidget {
  const _DiscoveryFeed({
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

  bool _isCurrent(int generation) => mounted && generation == _generation;

  Future<void> _loadCategories() async {
    final ProviderGateway? gateway = widget.gateway;
    if (gateway == null) return;
    final int generation = _generation;
    try {
      final List<String> names = await gateway.discoverCategories();
      if (_isCurrent(generation) && _categories.isEmpty && names.isNotEmpty) {
        setState(() => _categories = <String>{'全部', ...names}.toList());
      }
    } on Object {
      // Discover results remain usable when the category endpoint is unavailable.
    }
  }

  Future<void> _load() async {
    final ProviderGateway? gateway = widget.gateway;
    if (gateway == null || _availability != null || _loading) return;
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
    } on Object catch (error) {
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
    if (unavailable != null) return Center(child: Text(unavailable));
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
            itemCount: _items.length + (showFooter ? 1 : 0),
            itemBuilder: (context, index) {
              if (index == _items.length) {
                return Center(
                  child: Padding(
                    padding: const EdgeInsets.all(16),
                    child: switch ((_loading, _error, _more)) {
                      (true, _, _) => const CircularProgressIndicator(),
                      (_, final String error, _) => Column(
                        children: <Widget>[
                          Text(error),
                          LiteTerminalButton(
                            label: '重试',
                            onPressed: _load,
                          ),
                        ],
                      ),
                      (_, _, true) => LiteTerminalButton(
                        label: '加载更多',
                        onPressed: _load,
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
          final String choice = await showLiteDialog<String>(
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
