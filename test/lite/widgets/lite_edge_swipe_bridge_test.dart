import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/widgets/lite_controls.dart';

void main() {
  testWidgets('inner pager boundary hands one gesture to the outer navigator', (
    tester,
  ) async {
    int previous = 0;
    int next = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: LiteEdgeSwipeBridge(
          onPrevious: () => previous++,
          onNext: () => next++,
          child: const SizedBox.expand(key: ValueKey<String>('edge-target')),
        ),
      ),
    );

    final BuildContext context = tester.element(
      find.byKey(const ValueKey<String>('edge-target')),
    );
    final FixedScrollMetrics metrics = FixedScrollMetrics(
      minScrollExtent: 0,
      maxScrollExtent: 100,
      pixels: 100,
      viewportDimension: 100,
      devicePixelRatio: 1,
      axisDirection: AxisDirection.right,
    );
    OverscrollNotification(
      metrics: metrics,
      context: context,
      overscroll: 50,
      dragDetails: DragUpdateDetails(
        delta: const Offset(-20, 0),
        globalPosition: const Offset(200, 200),
      ),
    ).dispatch(context);
    ScrollEndNotification(metrics: metrics, context: context).dispatch(context);
    expect(next, 1);
    expect(previous, 0);

    OverscrollNotification(
      metrics: metrics,
      context: context,
      overscroll: -50,
      dragDetails: DragUpdateDetails(
        delta: const Offset(20, 0),
        globalPosition: const Offset(200, 200),
      ),
    ).dispatch(context);
    ScrollEndNotification(metrics: metrics, context: context).dispatch(context);
    expect(next, 1);
    expect(previous, 1);
  });

  testWidgets('bouncing pager scroll updates cross after one drag release', (
    tester,
  ) async {
    int next = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: LiteEdgeSwipeBridge(
          onNext: () => next++,
          child: const SizedBox.expand(key: ValueKey<String>('edge-target')),
        ),
      ),
    );

    final BuildContext context = tester.element(
      find.byKey(const ValueKey<String>('edge-target')),
    );
    final FixedScrollMetrics metrics = FixedScrollMetrics(
      minScrollExtent: 0,
      maxScrollExtent: 100,
      pixels: 120,
      viewportDimension: 100,
      devicePixelRatio: 1,
      axisDirection: AxisDirection.right,
    );
    ScrollUpdateNotification(
      metrics: metrics,
      context: context,
      scrollDelta: -1,
      dragDetails: DragUpdateDetails(
        delta: const Offset(-56, 0),
        globalPosition: const Offset(200, 200),
      ),
    ).dispatch(context);
    ScrollEndNotification(metrics: metrics, context: context).dispatch(context);

    expect(next, 1);
  });

  testWidgets('vertical list overscroll never changes the top-level page', (
    tester,
  ) async {
    int previous = 0;
    int next = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: LiteEdgeSwipeBridge(
          onPrevious: () => previous++,
          onNext: () => next++,
          child: const SizedBox.expand(key: ValueKey<String>('edge-target')),
        ),
      ),
    );

    final BuildContext context = tester.element(
      find.byKey(const ValueKey<String>('edge-target')),
    );
    final FixedScrollMetrics metrics = FixedScrollMetrics(
      minScrollExtent: 0,
      maxScrollExtent: 0,
      pixels: 0,
      viewportDimension: 100,
      devicePixelRatio: 1,
      axisDirection: AxisDirection.down,
    );
    OverscrollNotification(
      metrics: metrics,
      context: context,
      overscroll: -80,
      dragDetails: DragUpdateDetails(
        delta: const Offset(0, 30),
        globalPosition: const Offset(200, 200),
      ),
    ).dispatch(context);
    ScrollEndNotification(metrics: metrics, context: context).dispatch(context);

    expect(previous, 0);
    expect(next, 0);
  });

  testWidgets(
    'pointer handoff switches on release without waiting for settle',
    (tester) async {
      int next = 0;
      await tester.pumpWidget(
        MaterialApp(
          home: LiteEdgeSwipeBridge(
            pointerHandoff: true,
            onNext: () => next++,
            child: const ColoredBox(
              color: Colors.transparent,
              child: SizedBox.expand(key: ValueKey<String>('edge-target')),
            ),
          ),
        ),
      );

      final gesture = await tester.startGesture(
        tester.getCenter(find.byKey(const ValueKey<String>('edge-target'))),
      );
      await gesture.moveBy(const Offset(-60, 0));
      expect(next, 0);
      await gesture.up();
      expect(next, 1);
    },
  );
}
