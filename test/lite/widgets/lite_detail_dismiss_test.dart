// 普通详情页的「下拉退出」：下拉不再触发刷新，整页（连同纸底）跟手下移，
// 松手过阈值滑出屏幕并摘层，没过阈值弹回原位。
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/lite/app/lite_theme.dart';
import 'package:rhine_music_database/lite/widgets/lite_detail_dismiss.dart';
import 'package:rhine_music_database/lite/widgets/lite_display_scale.dart';

const ValueKey<String> _kPage = ValueKey<String>('page');

Widget _harness(Widget child) => MaterialApp(
  theme: LitePalette.light.theme(Brightness.light),
  home: Scaffold(
    body: Stack(
      fit: StackFit.expand,
      children: <Widget>[
        // 模拟底下的 tab 页：详情滑下去时应该露出它。
        const ColoredBox(color: Color(0xff00ff00)),
        child,
      ],
    ),
  ),
);

/// 详情层当前的下移量（取 `Transform.translate` 的平移分量）。
double _offsetOf(WidgetTester tester) {
  final Transform transform = tester.widget<Transform>(
    find.ancestor(of: find.byKey(_kPage), matching: find.byType(Transform)).first,
  );
  return transform.transform.getTranslation().y;
}

Widget _page() => const ColoredBox(
  key: _kPage,
  color: Color(0xffffffff),
  child: _ScrollBody(),
);

class _ScrollBody extends StatelessWidget {
  const _ScrollBody();

  @override
  Widget build(BuildContext context) {
    // 详情页的重力列表：内容比屏幕长，顶部可以正常越界下拉。
    return ListView(
      physics: const AlwaysScrollableScrollPhysics(
        parent: LiteScrollPhysics(),
      ),
      children: const <Widget>[
        SizedBox(height: 40),
        Text('曲目详情'),
        SizedBox(height: 1200),
      ],
    );
  }
}

void main() {
  testWidgets('pulling down drags the whole page with the finger', (
    tester,
  ) async {
    await tester.pumpWidget(
      _harness(LiteDetailDismiss(onDismiss: () {}, child: _page())),
    );

    final TestGesture gesture = await tester.startGesture(
      const Offset(400, 300),
    );
    await gesture.moveBy(const Offset(0, 40));
    await tester.pump();
    await gesture.moveBy(const Offset(0, 100));
    await tester.pump();

    // 跟手：下移量 ≈ 手指位移（列表自身的越界位移只占很小一部分，
    // Bouncing 的摩擦把它压到了 10% 上下）。
    expect(_offsetOf(tester), inInclusiveRange(120, 155));

    await gesture.up();
    await tester.pumpAndSettle();
    // 这里过了阈值（0.16 屏高 = 96px）：整页已经滑出屏幕。
    expect(_offsetOf(tester), closeTo(600, 1));
  });

  testWidgets('releasing below the threshold springs back', (tester) async {
    int dismisses = 0;
    await tester.pumpWidget(
      _harness(
        LiteDetailDismiss(onDismiss: () => dismisses++, child: _page()),
      ),
    );

    final TestGesture gesture = await tester.startGesture(
      const Offset(400, 300),
    );
    await gesture.moveBy(const Offset(0, 40));
    await tester.pump();
    await gesture.moveBy(const Offset(0, 30));
    await tester.pump();
    // 只拉了 70px，没过 0.16 屏高（96px）。
    expect(_offsetOf(tester), lessThan(96));

    await gesture.up();
    await tester.pumpAndSettle();
    expect(dismisses, 0);
    expect(_offsetOf(tester), 0);
  });

  testWidgets('releasing past the threshold slides out then dismisses', (
    tester,
  ) async {
    int dismisses = 0;
    await tester.pumpWidget(
      _harness(
        LiteDetailDismiss(onDismiss: () => dismisses++, child: _page()),
      ),
    );

    final TestGesture gesture = await tester.startGesture(
      const Offset(400, 300),
    );
    await gesture.moveBy(const Offset(0, 40));
    await tester.pump();
    await gesture.moveBy(const Offset(0, 120));
    await tester.pump();
    expect(_offsetOf(tester), greaterThan(96));
    // 松手前还不该回调（只是跟手）。
    expect(dismisses, 0);

    await gesture.up();
    // 滑出屏幕的过程：先动、后回调。
    await tester.pump(const Duration(milliseconds: 80));
    expect(dismisses, 0);
    expect(_offsetOf(tester), greaterThan(150));

    await tester.pumpAndSettle();
    expect(dismisses, 1);
    expect(_offsetOf(tester), closeTo(600, 1));
  });

  testWidgets('content scrolling is untouched below the top', (tester) async {
    await tester.pumpWidget(
      _harness(LiteDetailDismiss(onDismiss: () {}, child: _page())),
    );

    // 先正常往上滚一段；此后往下拖是「回到顶部」而不是退出。
    await tester.drag(find.byType(ListView), const Offset(0, -200));
    await tester.pumpAndSettle();
    expect(_offsetOf(tester), 0);
  });

  testWidgets('scaled viewport keeps the page glued to the finger', (
    tester,
  ) async {
    // 显示缩放 125%（设置里可调）：全局像素 ≠ 逻辑像素。位移必须换算到
    // 本层坐标（除以缩放），否则页面会比手指多跑四分之一。
    await tester.pumpWidget(
      MaterialApp(
        theme: LitePalette.light.theme(Brightness.light),
        home: LiteDisplayScaleViewport(
          scale: 1.25,
          child: Scaffold(
            body: Stack(
              fit: StackFit.expand,
              children: <Widget>[
                const ColoredBox(color: Color(0xff00ff00)),
                LiteDetailDismiss(onDismiss: () {}, child: _page()),
              ],
            ),
          ),
        ),
      ),
    );

    final TestGesture gesture = await tester.startGesture(
      const Offset(400, 400),
    );
    await gesture.moveBy(const Offset(0, 40));
    await tester.pump();
    final double base = tester.getTopLeft(find.byKey(_kPage)).dy;
    await gesture.moveBy(const Offset(0, 100));
    await tester.pump();
    // 屏幕上（全局坐标）跟着手指走多少就是多少。
    expect(
      tester.getTopLeft(find.byKey(_kPage)).dy - base,
      inInclusiveRange(88, 112),
    );

    await gesture.up();
    await tester.pumpAndSettle();
  });

  testWidgets('slide detail pushes in from the bottom and reverses on close', (
    tester,
  ) async {
    final closeEpoch = ValueNotifier<int>(0);
    addTearDown(closeEpoch.dispose);
    int closes = 0;
    await tester.pumpWidget(
      _harness(
        LiteDetailSlide(
          closeEpoch: closeEpoch,
          onClosed: () => closes++,
          child: _page(),
        ),
      ),
    );

    // 首帧藏在屏幕下沿，随后向真实位置推入。
    expect(_offsetOf(tester), closeTo(600, 1));
    // 第一帧只锚定动画计时起点，下一帧才开始产生位移。
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 100));
    expect(_offsetOf(tester), inExclusiveRange(0, 600));
    await tester.pumpAndSettle();
    expect(_offsetOf(tester), 0);

    // 返回请求走同一条路径反向推回，动画结束才摘层。
    closeEpoch.value++;
    await tester.pump();
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 100));
    expect(_offsetOf(tester), inExclusiveRange(0, 600));
    expect(closes, 0);
    await tester.pumpAndSettle();
    expect(closes, 1);
    expect(_offsetOf(tester), closeTo(600, 1));
  });
}
