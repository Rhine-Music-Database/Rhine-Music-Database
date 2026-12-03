import 'dart:ui' as ui;

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_frosted.dart';

Widget _host(Widget child) => MaterialApp(
  theme: LitePalette.light.theme(Brightness.light),
  home: Scaffold(body: child),
);

void main() {
  testWidgets('frosted panel blurs whatever is painted behind it', (
    tester,
  ) async {
    await tester.pumpWidget(
      _host(
        Stack(
          children: <Widget>[
            const Positioned.fill(child: ColoredBox(color: Colors.white)),
            Align(
              alignment: Alignment.bottomCenter,
              child: LiteFrostedPanel(
                child: SizedBox(height: litePlayerBarInset, child: Text('x')),
              ),
            ),
          ],
        ),
      ),
    );

    final BackdropFilter filter = tester.widget<BackdropFilter>(
      find.descendant(
        of: find.byType(LiteFrostedPanel),
        matching: find.byType(BackdropFilter),
      ),
    );
    final ui.ImageFilter? image = filter.filter;
    // 模糊必须真的开在背景上，而不是拿半透明色冒充。
    expect(image, isNotNull);
    expect(image.toString(), contains('blur'));
    expect(find.text('x'), findsOneWidget);
  });

  testWidgets('acrylic tint lets the backdrop through but lifts the plate', (
    tester,
  ) async {
    await tester.pumpWidget(
      _host(
        Align(
          alignment: Alignment.bottomCenter,
          child: LiteFrostedPanel(
            child: SizedBox(height: litePlayerBarInset, child: Text('x')),
          ),
        ),
      ),
    );

    final BoxDecoration decoration =
        tester
                .widget<DecoratedBox>(
                  find.descendant(
                    of: find.byType(LiteFrostedPanel),
                    matching: find.byType(DecoratedBox),
                  ),
                )
                .decoration
            as BoxDecoration;
    final LinearGradient tint = decoration.gradient! as LinearGradient;
    final double top = tint.colors.first.a;
    final double bottom = tint.colors.last.a;
    // 透得过：着色明显低于不透明，否则就是一块纯色板子。
    expect(top, lessThan(.6));
    expect(bottom, lessThan(.8));
    expect(top, lessThan(bottom), reason: '上淡下浓，文字压在更实的一侧');
    // 玻璃板要比页面纸色更亮一档，不然和背景齐平、看不出是一块板。
    expect(
      tint.colors.first.computeLuminance(),
      greaterThan(LitePalette.light.paper.computeLuminance()),
    );
  });

  test('list content is inset by exactly the bar height', () {
    // 播放条浮在内容上，`litePlayerBarInset` 就是各页底部要留出的空白：
    // 它一旦和条子的真实高度脱钩，最后一行就会被永久压住。
    expect(litePlayerBarInset, 54);
    // 底部浮层总高 = 导航 + 播放条；播放条贴在 43px 的导航顶上，交界无缝。
    expect(liteBottomNavInset, 43);
    expect(liteBottomOverlayInset, liteBottomNavInset + litePlayerBarInset);
    // 品牌顶栏高度决定各页顶部留白，和 _Brand 的 SizedBox 必须一致。
    expect(liteTopBarInset, 64);
  });

  testWidgets('topEdge off drops the border and lit edge for seamless joints', (
    tester,
  ) async {
    await tester.pumpWidget(
      _host(
        Align(
          alignment: Alignment.bottomCenter,
          child: LiteFrostedPanel(
            topEdge: false,
            child: SizedBox(height: liteBottomNavInset, child: Text('nav')),
          ),
        ),
      ),
    );

    final BoxDecoration decoration =
        tester
                .widget<DecoratedBox>(
                  find.descendant(
                    of: find.byType(LiteFrostedPanel),
                    matching: find.byType(DecoratedBox),
                  ),
                )
                .decoration
            as BoxDecoration;
    // 与播放条连成一面时不画顶边，交界只剩着色的延续。
    expect(decoration.border, isNull);
    expect(find.text('nav'), findsOneWidget);
  });
}
