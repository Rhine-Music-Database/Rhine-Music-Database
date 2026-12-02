import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../navigation/lite_navigation.dart';
import '../widgets/lite_controls.dart';
import 'lite_theme.dart';

/// Full 的品牌与页脚规格见 lib/hud/portrait/portrait_layout.dart。
class LiteShell extends StatefulWidget {
  const LiteShell({
    super.key,
    required this.navigation,
    required this.pages,
    this.playerBar,
    this.announcement,
    this.retry,
    this.onBottomTabSelected,
    this.onSwipePageSelected,
  });

  final LiteNavigation navigation;
  final List<LitePage> pages;
  final Widget? playerBar;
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
  int _currentPage = 0;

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
    if (_currentPage != target && _pages.hasClients) {
      _currentPage = target;
      _pages.animateToPage(
        target,
        duration: const Duration(milliseconds: 260),
        curve: Curves.easeOutCubic,
      );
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
          body: SafeArea(
            child: Column(
              children: [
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
                            // Normal pages follow the finger and settle like a
                            // pager. BouncingScrollPhysics only adds resistance
                            // beyond the first and last page.
                            physics: const BouncingScrollPhysics(
                              parent: PageScrollPhysics(),
                            ),
                            itemBuilder: (context, index) {
                              final LitePage page = widget.pages[index];
                              return _KeepPage(
                                key: PageStorageKey<String>(page.id),
                                child: Builder(builder: page.builder),
                              );
                            },
                            onPageChanged: (index) {
                              final LitePage page = widget.pages[index];
                              // Bottom navigation updates the selected page id
                              // before the shell starts animating. A swipe still
                              // sees the old id here and is therefore the only
                              // case that should hand the group boundary action
                              // back to the app.
                              if (navigation.currentId != page.id) {
                                widget.onSwipePageSelected?.call(page.group);
                              }
                              _currentPage = index;
                              navigation.go(page.id);
                            },
                          ),
                        ),
                        if (detail != null)
                          ColoredBox(
                            color: palette.paper,
                            child: Column(
                              crossAxisAlignment: CrossAxisAlignment.stretch,
                              children: [
                                Material(
                                  color: palette.surface,
                                  child: InkWell(
                                    key: const ValueKey<String>(
                                      'lite-detail-back',
                                    ),
                                    onTap: navigation.back,
                                    child: Container(
                                      height: 44,
                                      padding: const EdgeInsets.symmetric(
                                        horizontal: 20,
                                      ),
                                      decoration: BoxDecoration(
                                        border: Border(
                                          bottom: BorderSide(
                                            color: palette.line,
                                            width: .7,
                                          ),
                                        ),
                                      ),
                                      child: Row(
                                        children: <Widget>[
                                          LiteIcon(
                                            LiteGlyph.back,
                                            size: 19,
                                            color: palette.ink,
                                          ),
                                          const SizedBox(width: 9),
                                          Text(
                                            '返回',
                                            style: TextStyle(
                                              color: palette.ink,
                                              fontSize: 13,
                                              fontWeight: FontWeight.w600,
                                            ),
                                          ),
                                        ],
                                      ),
                                    ),
                                  ),
                                ),
                                Expanded(child: detail),
                              ],
                            ),
                          ),
                      ],
                    ),
                  ),
                ),
                if (!keyboardVisible) ...[
                  if (widget.playerBar != null) widget.playerBar!,
                  _BottomNavigation(
                    current: navigation.group,
                    onSelect: (LiteTab tab) {
                      widget.onBottomTabSelected?.call(tab);
                      navigation.selectTab(tab);
                    },
                  ),
                ],
              ],
            ),
          ),
        ),
      ),
    );
  }
}

class _KeepPage extends StatefulWidget {
  const _KeepPage({required super.key, required this.child});

  final Widget child;

  @override
  State<_KeepPage> createState() => _KeepPageState();
}

class _KeepPageState extends State<_KeepPage>
    with AutomaticKeepAliveClientMixin<_KeepPage> {
  @override
  bool get wantKeepAlive => true;

  @override
  Widget build(BuildContext context) {
    super.build(context);
    return widget.child;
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
    final LitePalette palette = LitePalette.of(context);
    return DecoratedBox(
      decoration: BoxDecoration(
        border: Border(top: BorderSide(width: .7, color: palette.line)),
      ),
      child: Row(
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
      ),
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
