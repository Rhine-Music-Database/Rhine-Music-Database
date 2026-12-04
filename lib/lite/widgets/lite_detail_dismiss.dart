// [file] lite_detail_dismiss.dart - 区块索引: [dismiss]
import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../app/lite_theme.dart';

/// 普通详情页（不是从播放条展开进来的）的「下拉退出」。
///
/// 详情页以前挂的是下拉刷新；刷新手势改成退出手势后，下拉不再触发任何
/// 网络请求：页面（连同自己的纸底）跟着手指往下移，露出底下的 tab 页；
/// 松手过了阈值就滑出屏幕并回调 [onDismiss]，没过阈值弹回原位。
///
/// 自带纸底的原因：壳层原本在详情层外面垫一块 `ColoredBox(paper)`，如果只
/// 平移详情内容而不带底，滑下去的过程会从内容空白处直接看到 tab 页——
/// 观感是「内容在飘」而不是「整页被拽下去」。所以这个组件把纸底一起带走，
/// 壳层见到它就不再另垫底色（见 `LiteShell` 的详情层分支）。
///
/// 手势从页面自己的滚动通知里读：只认**列表已经在顶部**时的下拉，正常
/// 滚动完全不受影响。移动量取手指位移（`dragDetails.delta.dy`）而不是
/// scrollDelta——列表此时是 Bouncing 越界，物理会把位移吃掉大半
/// （[LiteScrollPhysics] 的摩擦还额外乘了 0.25），用 scrollDelta 算出来的
/// 距离远小于手指，跟手感很差。
class LiteDetailDismiss extends StatefulWidget {
  const LiteDetailDismiss({
    required this.onDismiss,
    required this.child,
    this.paper = true,
    this.canStart,
    super.key,
  });

  /// 下拉超过阈值并松手：由外层摘掉这个详情（导航 `back()`）。
  final VoidCallback onDismiss;

  final Widget child;

  /// 是否自带纸底。普通详情页需要（壳层不再另垫底色）；flight 详情自己
  /// 有表面当纸底，再垫一层会在入场动画里把底下的 tab 页/播放条盖住。
  final bool paper;

  /// 手势闸门：返回 false 时忽略下拉。flight 用它挡掉入场/倒放期间的下拉
  /// （那时表面还在长/塌，整页跟着手指走会露馅）。
  final bool Function()? canStart;

  @override
  State<LiteDetailDismiss> createState() => _LiteDetailDismissState();
}

class _LiteDetailDismissState extends State<LiteDetailDismiss>
    with SingleTickerProviderStateMixin {
  /// 当前下移量（px）。拖动时跟手，松手后由 [_settle] 接管。
  final ValueNotifier<double> _offset = ValueNotifier<double>(0);

  late final AnimationController _settle =
      AnimationController(
        vsync: this,
        duration: const Duration(milliseconds: 220),
      )..addListener(() {
        _offset.value =
            _settleFrom +
            (_settleTarget - _settleFrom) *
                Curves.easeOutCubic.transform(_settle.value);
      });

  double _settleFrom = 0;
  double _settleTarget = 0;

  /// 已经在滑出（退出动画进行中）：不再响应新的拖动/结算，避免重入。
  bool _leaving = false;

  /// 松手判定阈值（占页面高度的比例）：拉过这个距离就当作用户要退出。
  /// 0.16 屏高在手机上约 110–130px，和原来下拉刷新的触发距离同量级。
  static const double _kDismissFraction = 0.16;

  @override
  void dispose() {
    _settle.dispose();
    _offset.dispose();
    super.dispose();
  }

  double get _height {
    final Size? size = context.size;
    return size?.height ?? 0;
  }

  TickerFuture _animateTo(double target, Duration duration) {
    _settleFrom = _offset.value;
    _settleTarget = target;
    _settle.duration = duration;
    return _settle.forward(from: 0);
  }

  bool _onScroll(ScrollNotification notification) {
    if (_leaving) return false;
    if (widget.canStart?.call() == false) return false;
    switch (notification.metrics.axisDirection) {
      case AxisDirection.up || AxisDirection.down:
        break;
      case AxisDirection.left || AxisDirection.right:
        return false;
    }
    if (notification is ScrollUpdateNotification) {
      final DragUpdateDetails? details = notification.dragDetails;
      if (details == null) {
        // 非拖动帧 = 松手后列表开始回弹：处理手上还没结算的拖动。
        if (_offset.value > 0) _release();
        return false;
      }
      if (notification.metrics.pixels > 0) {
        // 已经离开顶部：内容在正常滚动，跟着走的位移归零。
        if (_offset.value > 0 && !_settle.isAnimating) _offset.value = 0;
        return false;
      }
      if (details.delta.dy <= 0 && _offset.value <= 0) return false;
      if (_settle.isAnimating) _settle.stop();
      // [scale] `delta` 是**事件接收者坐标系**里的位移（指针事件按祖先
      // Transform 换算过），与本层逻辑像素同一量纲；再拿 globalPosition
      // 折算一次会在显示缩放下把位移除以缩放两次（页面比手指慢）。
      _offset.value = math.max(0, _offset.value + details.delta.dy);
      return false;
    }
    if (notification is ScrollEndNotification && _offset.value > 0) {
      _release();
    }
    return false;
  }

  void _release() {
    if (_leaving) return;
    final double height = _height;
    if (height <= 0) {
      _offset.value = 0;
      return;
    }
    if (_offset.value >= height * _kDismissFraction) {
      // 过阈值：整页滑出屏幕，再摘层（摘层时它已经在屏幕外，无跳变）。
      _leaving = true;
      _animateTo(height, const Duration(milliseconds: 260)).whenComplete(() {
        if (mounted) widget.onDismiss();
      });
      return;
    }
    // 没过阈值：弹回原位。
    _animateTo(0, const Duration(milliseconds: 220));
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return NotificationListener<ScrollNotification>(
      onNotification: _onScroll,
      child: ValueListenableBuilder<double>(
        valueListenable: _offset,
        // 纸底与内容一起平移：滑下去露出的是底下的 tab 页，而不是
        // 「内容在纸上飘」。flight 详情自己就是纸底（`paper: false`）。
        child: widget.paper
            ? DecoratedBox(
                decoration: BoxDecoration(color: palette.paper),
                child: widget.child,
              )
            : widget.child,
        builder: (BuildContext context, double offset, Widget? child) {
          return Transform.translate(
            offset: Offset(0, offset),
            child: child,
          );
        },
      ),
    );
  }
}
