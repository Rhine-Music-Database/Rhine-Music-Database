// [file] lite_cover_load_gate.dart - 区块索引: [gate] [timer] [scope]
import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';

/// [cover-gate] 页面进入后的封面加载门控。
///
/// 页面激活后等待一段无触摸空闲时间，才允许 [LiteCover] 发起加载。
/// 指针按下会暂停倒计时，抬起后从剩余时间继续；离开页面会取消本轮等待。
class LiteCoverLoadGate extends StatefulWidget {
  const LiteCoverLoadGate({
    required this.active,
    required this.child,
    this.delay = const Duration(milliseconds: 500),
    super.key,
  });

  final bool active;
  final Widget child;
  final Duration delay;

  /// 当前页面是否已通过空闲等待；没有门控时返回 null，调用方立即加载。
  static ValueListenable<bool>? readyOf(BuildContext context) => context
      .dependOnInheritedWidgetOfExactType<_LiteCoverLoadGateScope>()
      ?.ready;

  @override
  State<LiteCoverLoadGate> createState() => _LiteCoverLoadGateState();
}

class _LiteCoverLoadGateState extends State<LiteCoverLoadGate> {
  final ValueNotifier<bool> _ready = ValueNotifier<bool>(false);
  final Set<int> _pointers = <int>{};
  Timer? _timer;
  Duration _remaining = Duration.zero;
  static const Duration _tick = Duration(milliseconds: 16);

  @override
  void initState() {
    super.initState();
    _remaining = widget.delay;
    if (widget.active) _startCountdown();
  }

  @override
  void didUpdateWidget(covariant LiteCoverLoadGate oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.delay != widget.delay) _resetCountdown();
    if (oldWidget.active == widget.active) return;
    if (widget.active) {
      _resetCountdown();
    } else {
      _cancelCountdown();
      _ready.value = false;
    }
  }

  void _startCountdown() {
    if (!widget.active || _ready.value || _pointers.isNotEmpty) return;
    if (_timer != null) return;
    if (_remaining <= Duration.zero) {
      _markReady();
      return;
    }
    _timer = Timer.periodic(_tick, (_) {
      _remaining -= _tick;
      if (_remaining <= Duration.zero) _markReady();
    });
  }

  void _pauseCountdown() {
    if (_ready.value || _timer == null) return;
    _timer?.cancel();
    _timer = null;
  }

  void _markReady() {
    if (_ready.value) return;
    _timer?.cancel();
    _timer = null;
    _remaining = Duration.zero;
    _ready.value = true;
  }

  void _cancelCountdown() {
    _timer?.cancel();
    _timer = null;
  }

  void _resetCountdown() {
    _cancelCountdown();
    _remaining = widget.delay;
    _ready.value = false;
    if (widget.active) _startCountdown();
  }

  void _pointerDown(PointerDownEvent event) {
    _pointers.add(event.pointer);
    _pauseCountdown();
  }

  void _pointerUp(PointerEvent event) {
    _pointers.remove(event.pointer);
    if (_pointers.isEmpty) _startCountdown();
  }

  @override
  void dispose() {
    _cancelCountdown();
    _ready.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => _LiteCoverLoadGateScope(
    ready: _ready,
    child: Listener(
      behavior: HitTestBehavior.translucent,
      onPointerDown: _pointerDown,
      onPointerUp: _pointerUp,
      onPointerCancel: _pointerUp,
      child: widget.child,
    ),
  );
}

class _LiteCoverLoadGateScope extends InheritedWidget {
  const _LiteCoverLoadGateScope({required this.ready, required super.child});

  final ValueListenable<bool> ready;

  @override
  bool updateShouldNotify(_LiteCoverLoadGateScope oldWidget) =>
      !identical(ready, oldWidget.ready);
}
