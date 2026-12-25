import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/widgets/lite_display_scale.dart';

void main() {
  testWidgets('Lite display scale remaps layout and hit testing', (
    tester,
  ) async {
    tester.view.physicalSize = const Size(400, 800);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
    Size? logicalSize;
    int taps = 0;

    await tester.pumpWidget(
      MaterialApp(
        home: LiteDisplayScaleViewport(
          scale: 2,
          child: Builder(
            builder: (BuildContext context) {
              logicalSize = MediaQuery.sizeOf(context);
              return Stack(
                children: <Widget>[
                  Positioned(
                    right: 0,
                    bottom: 0,
                    child: GestureDetector(
                      key: const ValueKey<String>('scaled-hit-target'),
                      behavior: HitTestBehavior.opaque,
                      onTap: () => taps++,
                      child: const SizedBox.square(dimension: 20),
                    ),
                  ),
                ],
              );
            },
          ),
        ),
      ),
    );
    await tester.pump();

    expect(logicalSize, const Size(200, 400));
    await tester.tapAt(const Offset(390, 790));
    expect(taps, 1);
  });

  testWidgets('Lite display scale accepts the full 50 to 300 percent range', (
    tester,
  ) async {
    tester.view.physicalSize = const Size(400, 800);
    tester.view.devicePixelRatio = 1;
    addTearDown(tester.view.reset);
    for (final (double scale, Size expected) in <(double, Size)>[
      (0.5, const Size(800, 1600)),
      (3, const Size(400 / 3, 800 / 3)),
    ]) {
      Size? logicalSize;
      await tester.pumpWidget(
        MaterialApp(
          home: LiteDisplayScaleViewport(
            scale: scale,
            child: Builder(
              builder: (BuildContext context) {
                logicalSize = MediaQuery.sizeOf(context);
                return const SizedBox.expand();
              },
            ),
          ),
        ),
      );
      await tester.pump();
      expect(logicalSize!.width, closeTo(expected.width, 0.01));
      expect(logicalSize!.height, closeTo(expected.height, 0.01));
    }
  });
}
