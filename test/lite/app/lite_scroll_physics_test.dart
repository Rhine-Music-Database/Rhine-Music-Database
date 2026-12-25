// [file] lite_scroll_physics_test.dart - 区块索引: [physics] [behavior]
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';

void main() {
  test('Lite boundary friction is four times the Flutter default', () {
    const BouncingScrollPhysics standard = BouncingScrollPhysics();
    const LiteScrollPhysics lite = LiteScrollPhysics();

    expect(
      lite.frictionFactor(.5),
      closeTo(standard.frictionFactor(.5) * .25, 1e-9),
    );
  });

  test('Lite scroll behavior applies custom physics to short lists', () {
    final ScrollPhysics physics = const LiteScrollBehavior().getScrollPhysics(
      _FakeBuildContext(),
    );

    expect(physics, isA<LiteScrollPhysics>());
    expect(physics.parent, isA<AlwaysScrollableScrollPhysics>());
  });
}

class _FakeBuildContext implements BuildContext {
  @override
  dynamic noSuchMethod(Invocation invocation) => super.noSuchMethod(invocation);
}
