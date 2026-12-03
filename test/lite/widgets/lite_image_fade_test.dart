import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/widgets/lite_image_fade.dart';

void main() {
  Widget host(Widget child) =>
      Directionality(textDirection: TextDirection.ltr, child: child);

  testWidgets('the first frame fades in over 200ms', (tester) async {
    await tester.pumpWidget(
      host(
        Builder(
          builder: (BuildContext context) => liteImageFadeBuilder()(
            context,
            const SizedBox(width: 10, height: 10),
            null,
            false,
          ),
        ),
      ),
    );

    final AnimatedOpacity fade = tester.widget<AnimatedOpacity>(
      find.byType(AnimatedOpacity),
    );
    expect(fade.opacity, 0, reason: '首帧未到时不显示半成品');
    expect(fade.duration, const Duration(milliseconds: 200));
    expect(fade.curve, Curves.easeOut);
    expect(liteImageFadeDuration, const Duration(milliseconds: 200));
  });

  testWidgets('an arrived frame is fully opaque', (tester) async {
    await tester.pumpWidget(
      host(
        Builder(
          builder: (BuildContext context) => liteImageFadeBuilder()(
            context,
            const SizedBox(width: 10, height: 10),
            0,
            false,
          ),
        ),
      ),
    );

    final AnimatedOpacity fade = tester.widget<AnimatedOpacity>(
      find.byType(AnimatedOpacity),
    );
    expect(fade.opacity, 1);
    await tester.pump(liteImageFadeDuration);
    final FadeTransition transition = tester.widget<FadeTransition>(
      find.byType(FadeTransition),
    );
    expect(transition.opacity.value, 1);
  });

  testWidgets('a synchronously cached image skips the fade', (tester) async {
    const SizedBox child = SizedBox(width: 10, height: 10);
    await tester.pumpWidget(
      host(
        Builder(
          builder: (BuildContext context) =>
              liteImageFadeBuilder()(context, child, 0, true),
        ),
      ),
    );

    expect(find.byType(AnimatedOpacity), findsNothing);
    expect(tester.widget<SizedBox>(find.byType(SizedBox)), same(child));
  });
}
