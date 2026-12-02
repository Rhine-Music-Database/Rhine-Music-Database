import 'dart:async';

import 'package:flutter/material.dart';

import '../../basic/basic_models.dart';
import '../../basic/siren_controller.dart';
import '../../domain/search/catalog_search.dart';
import '../../provider/provider_descriptor.dart';
import '../app/lite_theme.dart';
import '../widgets/lite_controls.dart';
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

/// Corresponds to `hud/portrait/portrait_pages_search_kinds.dart`.
/// Both Lite views use the same BasicController query, kind and result state.
class LiteSearchPage extends StatefulWidget {
  const LiteSearchPage({
    required this.controller,
    required this.history,
    required this.onOpenResult,
    this.descriptor,
    super.key,
  });

  final BasicController controller;
  final CatalogSearchHistory history;
  final ValueChanged<Map<String, Object?>> onOpenResult;
  final ProviderDescriptor? descriptor;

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
          ),
        ),
      ],
    );
  }
}

/// Reuses the search result data and row layout in both independent Lite pages.
class LiteSearchResults extends StatefulWidget {
  const LiteSearchResults({
    required this.controller,
    required this.onOpenResult,
    required this.storageId,
    this.history = const <String>[],
    this.onHistorySelected,
    super.key,
  });

  final BasicController controller;
  final ValueChanged<Map<String, Object?>> onOpenResult;
  final String storageId;
  final List<String> history;
  final ValueChanged<String>? onHistorySelected;

  @override
  State<LiteSearchResults> createState() => _LiteSearchResultsState();
}

class _LiteSearchResultsState extends State<LiteSearchResults> {
  final ScrollController _scroll = ScrollController();

  @override
  void initState() {
    super.initState();
    _scroll.addListener(_onScroll);
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted) _onScroll();
    });
  }

  void _onScroll() {
    if (!_scroll.hasClients || _scroll.position.extentAfter >= 260) return;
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
    _scroll
      ..removeListener(_onScroll)
      ..dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: widget.controller,
    builder: (context, child) {
      final BasicController controller = widget.controller;
      final BasicViewState state = controller.state;
      final bool hasQuery = state.query.trim().isNotEmpty;
      final bool grouped =
          state.searchKind == 'song' &&
          state.searchGroup != 'none' &&
          state.searchGroupKey.isEmpty &&
          state.searchGroups.isNotEmpty;
      final List<Map<String, Object?>> rows = state.searchGroupKey.isEmpty
          ? state.searchRows
          : controller.searchGroupRows() ?? state.searchRows;
      final List<String> groupNames = state.searchGroups.keys.toList();
      final bool loading =
          hasQuery &&
          (state.searchRemote ? controller.remoteSearchLoading : state.loading);
      final bool loadingMore =
          state.searchRemote && controller.remoteSearchLoadingMore;
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) _onScroll();
      });
      return Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          _filters(state),
          Expanded(
            child: CustomScrollView(
              key: PageStorageKey<String>('lite-search-${widget.storageId}'),
              controller: _scroll,
              primary: false,
              physics: const BouncingScrollPhysics(
                parent: AlwaysScrollableScrollPhysics(),
              ),
              slivers: <Widget>[
                if (state.searchGroupKey.isNotEmpty)
                  SliverToBoxAdapter(
                    child: LiteSettingRow(
                      title: state.searchGroupKey,
                      value: '全部分组',
                      onTap: controller.clearSearchGroup,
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
                          const Text('输入歌曲、歌手、专辑或歌单名称'),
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
                else if (!loading && grouped)
                  SliverList.builder(
                    itemCount: groupNames.length,
                    itemBuilder: (context, index) => LiteSettingRow(
                      title: groupNames[index],
                      value:
                          '${state.searchGroups[groupNames[index]]!.length} 首',
                      onTap: () =>
                          controller.expandSearchGroup(groupNames[index]),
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
                              child: CircularProgressIndicator(
                                strokeWidth: 1.5,
                              ),
                            ),
                          ),
                        );
                      }
                      return LiteResultRow(
                        result: rows[index],
                        artCache: controller.artCache,
                        onOpen: () => widget.onOpenResult(rows[index]),
                      );
                    },
                  )
                else if (!loading)
                  SliverToBoxAdapter(
                    child: Padding(
                      padding: const EdgeInsets.all(16),
                      child: Text(
                        !state.searchRemote &&
                                !state.catalogLoaded &&
                                state.error.isNotEmpty
                            ? state.error
                            : state.searchStatus.isNotEmpty
                            ? state.searchStatus
                            : state.status.isNotEmpty
                            ? state.status
                            : '暂无匹配档案',
                      ),
                    ),
                  ),
              ],
            ),
          ),
        ],
      );
    },
  );

  Widget _filters(BasicViewState state) => Column(
    crossAxisAlignment: CrossAxisAlignment.start,
    children: <Widget>[
      LiteSegmentedTabs(
        items: <LiteTabItem>[
          for (final MapEntry<String, String> kind in _kinds.entries)
            LiteTabItem(kind.value, kind.key),
        ],
        selected: state.searchKind,
        onSelected: (Object value) =>
            widget.controller.setSearchKind(value as String),
      ),
      if (state.searchKind == 'song' && !state.searchRemote)
        LiteSegmentedTabs(
          items: <LiteTabItem>[
            for (final MapEntry<String, String> group in _groups.entries)
              LiteTabItem(group.value, group.key),
          ],
          selected: state.searchGroup,
          onSelected: (Object value) =>
              widget.controller.setSearchGroup(value as String),
        ),
    ],
  );
}
