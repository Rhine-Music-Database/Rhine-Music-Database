// [file] lite_shell.dart - 区块索引: [layout] [gesture] [keep] [nav]
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter/foundation.dart';

import '../navigation/lite_navigation.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_frosted.dart';
import '../debug/lite_perf.dart';
import 'lite_theme.dart';
import '../widgets/lite_cover_load_gate.dart';

// [layout] 品牌栏、主分页和页脚；规格参考 Full 竖屏布局。
class LiteShell extends StatefulWidget {
  const LiteShell({
    super.key,
    required this.navigation,
    required this.pages,
    this.playerBar,
    this.playerBarVisible,
    this.announcement,
    this.retry,
    this.onBottomTabSelected,
    this.onSwipePageSelected,
  });

  final LiteNavigation navigation;
  final List<LitePage> pages;
  final Widget? playerBar;

  /// 播放条当前是否真的占着高度（队列非空）。导航条用它决定要不要跟播放条
  /// 连成一面：连面时导航不画顶边、着色从播放条的末端延续。
  final ValueListenable<bool>? playerBarVisible;

  final String? announcement;
  final VoidCallback? retry;
  final ValueChanged<LiteTab>? onBottomTabSelected;
  final ValueChanged<LiteTab>? onSwipePageSelected;

  @override
  State<LiteShell> createState() => _LiteShellState();
}

class _LiteShellState extends State<LiteShell> {
  final PageStorageBucket _pageStorage = PageStorageBucket();
  late final PageController _pages;
  // [sync] navigation 是目标页，_currentPage 是已提交的 PageView 页。
  int _currentPage = 0;
  int? _pendingNavigationPage;

  /// 未接入播放条可见性时的兜底：导航始终按"独立一块板"画。
  static final ValueListenable<bool> _neverBarVisible = ValueNotifier<bool>(
    false,
  );

  @override
  void initState() {
    super.initState();
    widget.navigation.updatePages(widget.pages);
    _currentPage = widget.navigation.index;
    _pages = PageController(initialPage: _currentPage);
    widget.navigation.addListener(_navigationChanged);
  }

  @override
  void didUpdateWidget(LiteShell oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.navigation != widget.navigation) {
      oldWidget.navigation.removeListener(_navigationChanged);
      widget.navigation.addListener(_navigationChanged);
    }
    widget.navigation.updatePages(widget.pages);
    if (_currentPage != widget.navigation.index) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) _navigationChanged();
      });
    }
  }

  void _navigationChanged() {
    final int target = widget.navigation.index;
    if (kDebugMode) {
      LitePerfMonitor.count('nav_change');
      LitePerfMonitor.event('nav_change', <String, Object?>{
        'target': widget.pages[target].id,
        'current': _currentPage,
      });
    }
    if (_currentPage != target && _pages.hasClients) {
      _currentPage = target;
      _pendingNavigationPage = target;
      _pages.jumpToPage(target);
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (!mounted || _pendingNavigationPage != target) return;
        final double? page = _pages.hasClients ? _pages.page : null;
        if (page != null && page.round() == target) {
          _pendingNavigationPage = null;
        }
      });
    }
    if (mounted) setState(() {});
  }

  @override
  void dispose() {
    widget.navigation.removeListener(_navigationChanged);
    _pages.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final LiteNavigation navigation = widget.navigation;
    final LitePalette palette = LitePalette.of(context);
    final Widget? detail = navigation.detail;
    final bool keyboardVisible = MediaQuery.viewInsetsOf(context).bottom > 0;
    return PopScope<Object?>(
      canPop: detail == null,
      onPopInvokedWithResult: (bool didPop, Object? result) {
        if (!didPop) navigation.back();
      },
      child: AnnotatedRegion<SystemUiOverlayStyle>(
        value: Theme.brightnessOf(context) == Brightness.dark
            ? SystemUiOverlayStyle.light
            : SystemUiOverlayStyle.dark,
        child: Scaffold(
          // [frost] 播放条和底部导航是盖在页面内容之上的磨砂浮层（要有"底下的
          // 像素"才模糊得起来）；品牌顶栏不浮层，按普通块级放在内容上面。
          // [detail] 详情页全屏化：顶栏/公告块与播放条/底栏都让位，详情独占
          // 整个安全区（页面自带页头与返回；系统返回键由 PopScope 接管）。
          body: SafeArea(
            child: Column(
              children: [
                if (detail == null) ...<Widget>[
                  const _Brand(),
                  if (widget.announcement case final String announcement)
                    Container(
                      margin: const EdgeInsets.fromLTRB(20, 8, 20, 0),
                      padding: const EdgeInsets.symmetric(
                        horizontal: 12,
                        vertical: 9,
                      ),
                      decoration: BoxDecoration(
                        color: palette.surface,
                        border: Border.all(color: palette.line, width: .7),
                      ),
                      child: Row(
                        children: <Widget>[
                          Expanded(
                            child: Text(
                              announcement,
                              style: TextStyle(
                                color: palette.muted,
                                fontSize: 10,
                              ),
                            ),
                          ),
                          if (widget.retry != null)
                            InkWell(
                              onTap: widget.retry,
                              child: Text(
                                '重试',
                                style: TextStyle(
                                  color: palette.ink,
                                  fontSize: 11,
                                  fontWeight: FontWeight.w600,
                                ),
                              ),
                            ),
                        ],
                      ),
                    ),
                ],
                Expanded(
                  child: ClipRect(
                    child: Stack(
                      fit: StackFit.expand,
                      children: [
                        PageStorage(
                          bucket: _pageStorage,
                          child: PageView.builder(
                            controller: _pages,
                            itemCount: widget.pages.length,
                            // [gesture] 内容跟手吸附；仅总序列首尾提供阻尼。
                            physics: const LiteScrollPhysics(
                              parent: PageScrollPhysics(),
                            ),
                            itemBuilder: (context, index) {
                              final LitePage page = widget.pages[index];
                              return LiteCoverLoadGate(
                                key: ValueKey<String>('cover-gate:${page.id}'),
                                active: index == _currentPage,
                                child: _KeepPage(
                                  key: PageStorageKey<String>(page.id),
                                  revision: page.revision,
                                  child: LitePullToRefresh(
                                    name: page.id,
                                    onRefresh: page.onRefresh,
                                    child: Builder(builder: page.builder),
                                  ),
                                ),
                              );
                            },
                            onPageChanged: (index) {
                              final LitePage page = widget.pages[index];
                              final bool programmatic =
                                  _pendingNavigationPage != null;
                              if (kDebugMode) {
                                LitePerfMonitor.event('page_changed', {
                                  'id': page.id,
                                  'programmatic': programmatic,
                                });
                              }
                              if (programmatic) {
                                if (_pendingNavigationPage == index) {
                                  _pendingNavigationPage = null;
                                }
                                return;
                              }
                              // [sync] 先认领物理页，再通知导航，避免监听回声再次跳页。
                              _currentPage = index;
                              if (navigation.currentId != page.id) {
                                widget.onSwipePageSelected?.call(page.group);
                                navigation.go(page.id);
                              }
                            },
                          ),
                        ),
                        // [cover] 详情页不过封面门控：它是用户点了才进来的单张大图，
                        // 再等 500ms 空闲才发请求就是"打开后还得等一下"。
                        if (detail != null)
                          ColoredBox(
                            key: ValueKey<int>(detail.hashCode),
                            color: palette.paper,
                            child: detail,
                          ),
                        // [frost] 播放条浮在页面之上（详情全屏时不盖详情），底部让出导航条的高度。
                        if (detail == null &&
                            !keyboardVisible &&
                            widget.playerBar != null)
                          Positioned(
                            left: 0,
                            right: 0,
                            bottom: liteBottomNavInset,
                            child: widget.playerBar!,
                          ),
                        if (detail == null && !keyboardVisible)
                          Positioned(
                            left: 0,
                            right: 0,
                            bottom: 0,
                            child: ValueListenableBuilder<bool>(
                              valueListenable:
                                  widget.playerBarVisible ?? _neverBarVisible,
                              builder:
                                  (BuildContext context, bool barVisible, _) {
                                    // [frost] 播放条贴在导航上方时两面连成一面：导航不画
                                    // 顶边，着色从播放条末端（.52）继续往下加深。
                                    final bool seamless =
                                        barVisible && widget.playerBar != null;
                                    return LiteFrostedPanel(
                                      topEdge: !seamless,
                                      tintTop: seamless ? .52 : .3,
                                      tintBottom: seamless ? .62 : .52,
                                      child: _BottomNavigation(
                                        current: navigation.group,
                                        onSelect: (LiteTab tab) {
                                          if (kDebugMode) {
                                            LitePerfMonitor.event(
                                              'bottom_tab',
                                              {'tab': tab.name},
                                            );
                                          }
                                          widget.onBottomTabSelected?.call(tab);
                                          navigation.selectTab(tab);
                                        },
                                      ),
                                    );
                                  },
                            ),
                          ),
                      ],
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
      ),
    );
  }
}

class _KeepPage extends StatefulWidget {
  const _KeepPage({
    required super.key,
    required this.child,
    required this.revision,
  });

  final Widget child;
  final Object? revision;

  @override
  State<_KeepPage> createState() => _KeepPageState();
}

class _KeepPageState extends State<_KeepPage>
    with AutomaticKeepAliveClientMixin<_KeepPage> {
  late Widget _child;

  @override
  bool get wantKeepAlive => true;

  @override
  void initState() {
    super.initState();
    _child = widget.child;
  }

  @override
  void didUpdateWidget(covariant _KeepPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.revision != widget.revision) _child = widget.child;
  }

  @override
  Widget build(BuildContext context) {
    super.build(context);
    return _child;
  }
}

class _Brand extends StatelessWidget {
  const _Brand();

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Padding(
      padding: const EdgeInsets.fromLTRB(23, 14, 23, 0),
      child: Column(
        children: [
          Row(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              const Flexible(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      'RHINE LAB',
                      style: TextStyle(
                        fontSize: 17,
                        fontWeight: FontWeight.w700,
                      ),
                    ),
                    Text(
                      'MUSIC ARCHIVE / 音乐资料库',
                      style: TextStyle(fontSize: 8),
                    ),
                  ],
                ),
              ),
              Padding(
                padding: const EdgeInsets.only(top: 6),
                child: Text(
                  'AUDIO TERMINAL / RL-004',
                  style: TextStyle(fontSize: 8, color: palette.muted),
                ),
              ),
            ],
          ),
          Divider(height: 15, thickness: .6, color: palette.line),
        ],
      ),
    );
  }
}

class _BottomNavigation extends StatelessWidget {
  const _BottomNavigation({required this.current, required this.onSelect});

  final LiteTab current;
  final ValueChanged<LiteTab> onSelect;

  @override
  Widget build(BuildContext context) {
    // [frost] 顶边框和受光边由 LiteFrostedPanel 提供，这里只剩格子本身。
    return Row(
      children: [
        for (final LiteTab tab in LiteTab.values)
          Expanded(
            child: _NavCell(
              tab: tab,
              selected: current == tab,
              onTap: () => onSelect(tab),
            ),
          ),
      ],
    );
  }
}

class _NavCell extends StatelessWidget {
  const _NavCell({
    required this.tab,
    required this.selected,
    required this.onTap,
  });

  final LiteTab tab;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final String label = switch (tab) {
      LiteTab.archive => '资料库',
      LiteTab.search => '搜索',
      LiteTab.discover => '发现',
      LiteTab.settings => '设置',
    };
    return Semantics(
      button: true,
      selected: selected,
      child: InkWell(
        onTap: onTap,
        child: SizedBox(
          height: 43,
          child: Stack(
            alignment: Alignment.center,
            children: [
              if (selected)
                const Positioned(
                  top: 0,
                  left: 12,
                  right: 12,
                  child: SizedBox(
                    height: 2,
                    child: ColoredBox(color: LitePalette.amber),
                  ),
                ),
              if (tab.index != 0)
                Positioned(
                  left: 0,
                  top: 10,
                  bottom: 10,
                  child: SizedBox(
                    width: .6,
                    child: ColoredBox(color: palette.line),
                  ),
                ),
              Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  Text(
                    label,
                    maxLines: 1,
                    style: TextStyle(
                      fontSize: 13,
                      fontWeight: selected ? FontWeight.w600 : FontWeight.w400,
                      color: selected ? palette.ink : palette.muted,
                    ),
                  ),
                  Text(
                    tab.name.toUpperCase(),
                    maxLines: 1,
                    style: TextStyle(fontSize: 7, color: palette.muted),
                  ),
                ],
              ),
            ],
          ),
        ),
      ),
    );
  }
}
