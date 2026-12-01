import 'package:flutter/widgets.dart';

enum LiteTab { archive, search, discover, settings }

class LitePage {
  const LitePage(this.id, this.group, this.builder);

  final String id;
  final LiteTab group;
  final WidgetBuilder builder;
}

/// Owns the current main page and a separate stack of object details.
class LiteNavigation extends ChangeNotifier {
  LiteNavigation(this._currentId);

  String _currentId;
  String? _lastDiscovery;
  List<LitePage> _pages = const [];
  final List<Widget> _details = [];

  String get currentId => _currentId;
  Widget? get detail => _details.lastOrNull;

  // Called by the shell before laying out a changed set of provider pages.
  void updatePages(List<LitePage> pages) {
    assert(
      pages.isNotEmpty &&
          pages.map((page) => page.id).toSet().length == pages.length,
    );
    _pages = pages;
    if (!pages.any((page) => page.id == _currentId)) {
      _currentId = pages
          .firstWhere(
            (page) => page.group == LiteTab.discover,
            orElse: () => pages.first,
          )
          .id;
      _details.clear();
    }
  }

  int get index => _pages.indexWhere((page) => page.id == _currentId);
  LiteTab get group => _pages[index].group;

  void selectTab(LiteTab tab) {
    final Iterable<LitePage> candidates = _pages.where(
      (page) => page.group == tab,
    );
    if (candidates.isEmpty) return;
    go(
      tab == LiteTab.discover &&
              candidates.any((page) => page.id == _lastDiscovery)
          ? _lastDiscovery!
          : candidates.first.id,
    );
  }

  void go(String id) {
    final int target = _pages.indexWhere((page) => page.id == id);
    if (target < 0 || (id == _currentId && _details.isEmpty)) return;
    _currentId = id;
    if (_pages[target].group == LiteTab.discover) _lastDiscovery = id;
    _details.clear();
    notifyListeners();
  }

  void openDetail(Widget detail) {
    _details.add(detail);
    notifyListeners();
  }

  bool back() {
    if (_details.isEmpty) return false;
    _details.removeLast();
    notifyListeners();
    return true;
  }

  void step(int direction) {
    if (direction < 0 && back()) return;
    final int next = index + direction;
    if (next >= 0 && next < _pages.length) go(_pages[next].id);
  }
}
