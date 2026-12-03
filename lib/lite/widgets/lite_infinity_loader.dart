/// Lite 的无限符号加载动画：Full 初始化页 logo 段的循环版。
///
/// 语义逐字来自 Full 启动动画（lib/basic/basic_startup_view.dart 对
/// Qt/src/NativeHudBoot.cpp:16-41 与 :172-212 的移植）：闭合的 ∞ 轮廓
/// （RHINE 的 R 与 H 连成的那条）上开一道断口，断口起点沿
/// 轨迹匀速循环——boot 里是 frame>=420 段的 `logo.movingCut` 曲线
/// （420→486 帧跑约 0.75 圈，即一圈约 3.5 秒），这里取同样的节奏。
/// 断口长度与线宽按 Lite 观感放大（见 [_kCutLength] 与 [LiteInfinityLoader.strokeWidth]）。
///
/// Lite 装配不引 boot/glyph 那条重依赖链，这一段几何在此自包含复刻；
/// 轮廓数据与采样口径不得单方面改动（要与 Full 的观感保持一致）。
library;

import 'dart:math' as math;
import 'dart:ui' as ui;

import 'package:flutter/material.dart';

/// 逐曲线控制点（Qt/src/NativeHudBoot.cpp:35-41，与轮廓里的 C 指令一一对应）。
///
/// 轮廓 SVG 原文（Qt:16-19，R-H 连体的闭合 ∞）：
/// `M295 73C295 41 273 15 240 15C221 15 207 23 192 38C186 43 181 47 176 52
/// C127 96 103 128 70 128C38 128 15 101 15 70C15 39 37 15 70 15
/// C103 15 127 48 156 75C182 99 208 128 240 128C273 128 295 105 295 73Z`
const List<List<double>> _kContourPoints = <List<double>>[
  <double>[295, 41, 273, 15, 240, 15],
  <double>[221, 15, 207, 23, 192, 38],
  <double>[186, 43, 181, 47, 176, 52],
  <double>[127, 96, 103, 128, 70, 128],
  <double>[38, 128, 15, 101, 15, 70],
  <double>[15, 39, 37, 15, 70, 15],
  <double>[103, 15, 127, 48, 156, 75],
  <double>[182, 99, 208, 128, 240, 128],
  <double>[273, 128, 295, 105, 295, 73],
];

/// 逐曲线 512 次采样（不得改小：弧长参数化影响断口位置的均匀度）。
const int _kContourSamples = 512;

/// 断口长度（占整条轮廓的比例）。boot 原值 0.0275（frame>=420 段
/// start = cut + 0.0275）；Lite 下拉刷新圈按用户要求放宽到两倍，
/// 56px 宽下 2.75% 只有约 4px、被 2px 线宽几乎盖住，观感不出「断开」。
const double _kCutLength = 0.055;

/// 一段三次贝塞尔 + 它在整条轮廓上的弧长区间。
class _ContourPiece {
  const _ContourPiece({
    required this.from,
    required this.controlA,
    required this.controlB,
    required this.to,
    required this.begin,
    required this.end,
  });

  final ui.Offset from;
  final ui.Offset controlA;
  final ui.Offset controlB;
  final ui.Offset to;
  final double begin;
  final double end;
}

List<_ContourPiece>? _piecesCache;
double? _contourLengthCache;
ui.Rect? _contourBoundsCache;

(List<_ContourPiece>, double, ui.Rect) _contourGeometry() {
  final List<_ContourPiece>? cached = _piecesCache;
  final double? length = _contourLengthCache;
  final ui.Rect? bounds = _contourBoundsCache;
  if (cached != null && length != null && bounds != null) {
    return (cached, length, bounds);
  }
  final List<_ContourPiece> pieces = <_ContourPiece>[];
  double accumulated = 0;
  ui.Offset cursor = const ui.Offset(295, 73);
  double minX = cursor.dx;
  double minY = cursor.dy;
  double maxX = minX;
  double maxY = minY;
  void visit(ui.Offset point) {
    minX = math.min(minX, point.dx);
    minY = math.min(minY, point.dy);
    maxX = math.max(maxX, point.dx);
    maxY = math.max(maxY, point.dy);
  }

  for (final List<double> points in _kContourPoints) {
    final ui.Offset from = cursor;
    final ui.Offset controlA = ui.Offset(points[0], points[1]);
    final ui.Offset controlB = ui.Offset(points[2], points[3]);
    final ui.Offset to = ui.Offset(points[4], points[5]);
    visit(from);
    visit(controlA);
    visit(controlB);
    visit(to);
    final double begin = accumulated;
    ui.Offset sampleCursor = cursor;
    for (int sample = 1; sample <= _kContourSamples; sample++) {
      final double t = sample / _kContourSamples;
      final double inverse = 1 - t;
      final ui.Offset next =
          from * (inverse * inverse * inverse) +
          controlA * (3 * inverse * inverse * t) +
          controlB * (3 * inverse * t * t) +
          to * (t * t * t);
      accumulated += (next - sampleCursor).distance;
      sampleCursor = next;
    }
    pieces.add(
      _ContourPiece(
        from: from,
        controlA: controlA,
        controlB: controlB,
        to: to,
        begin: begin,
        end: accumulated,
      ),
    );
    cursor = to;
  }
  _piecesCache = pieces;
  _contourLengthCache = accumulated;
  _contourBoundsCache = ui.Rect.fromLTRB(minX, minY, maxX, maxY);
  return (pieces, accumulated, _contourBoundsCache!);
}

/// Qt `contourSegment(startFraction, lengthFraction)` 的 Path 版：在参数区间
/// [start, start+length] 上切出**连续开路径**（跨闭合点时用两圈扫描拼一段），
/// 两端就是断口的平头端点——与 boot 描边一致（Qt 不用虚线避免发丝缝）。
ui.Path _segmentPath(double startFraction, double lengthFraction) {
  final (List<_ContourPiece> pieces, double size, _) = _contourGeometry();
  final ui.Path path = ui.Path();
  if (pieces.isEmpty || size <= 0 || lengthFraction <= 0) {
    return path;
  }
  final double epsilon = 1e-9 * size;
  double begin = (startFraction * size) % size;
  if (begin < 0) {
    begin += size;
  }
  final double end = begin + lengthFraction.clamp(0.0, 1.0) * size;
  bool started = false;
  for (int lap = 0; lap < 2; lap++) {
    for (final _ContourPiece piece in pieces) {
      final double shift = lap * size;
      final double low = math.max(begin, shift + piece.begin);
      final double high = math.min(end, shift + piece.end);
      final double span = piece.end - piece.begin;
      if (high <= low + epsilon || span <= 0) {
        continue;
      }
      final double from = ((low - shift - piece.begin) / span).clamp(0.0, 1.0);
      final double to = ((high - shift - piece.begin) / span).clamp(0.0, 1.0);
      if (to <= from) {
        continue;
      }
      // De Casteljau：与 Full 的 _subContour 同式，切出几何一致的子曲线。
      ui.Offset mix(ui.Offset a, ui.Offset b, double t) => a + (b - a) * t;
      final ui.Offset a1 = mix(piece.from, piece.controlA, from);
      final ui.Offset a2 = mix(piece.controlA, piece.controlB, from);
      final ui.Offset a3 = mix(piece.controlB, piece.to, from);
      final ui.Offset b1 = mix(a1, a2, from);
      final ui.Offset b2 = mix(a2, a3, from);
      final ui.Offset head = mix(b1, b2, from);
      final double local = from >= 1 ? 1.0 : (to - from) / (1 - from);
      final ui.Offset d1 = mix(head, b2, local);
      final ui.Offset d2 = mix(b2, a3, local);
      final ui.Offset d3 = mix(a3, piece.to, local);
      final ui.Offset e1 = mix(d1, d2, local);
      final ui.Offset e2 = mix(d2, d3, local);
      final ui.Offset tail = mix(e1, e2, local);
      if (!started) {
        path.moveTo(head.dx, head.dy);
        started = true;
      }
      path.cubicTo(d1.dx, d1.dy, e1.dx, e1.dy, tail.dx, tail.dy);
    }
  }
  return path;
}

/// 无限符号加载动画：整条 ∞ 轮廓上，一道 [_kCutLength] 长的断口沿轨迹循环。
///
/// [progress] 非空时缺口停在给定位置（0..1，下拉跟手反馈用），组件不自己跑
/// 动画；为 null 时按 [cycle] 循环（默认约 3.5s/圈，对齐 boot 的 movingCut）。
class LiteInfinityLoader extends StatefulWidget {
  const LiteInfinityLoader({
    super.key,
    this.width = 56,
    this.color,
    this.strokeWidth = 6,
    this.cycle = const Duration(milliseconds: 3500),
    this.progress,
  });

  /// 绘制宽度（高按轮廓 280:113 的比例自动得出）。
  final double width;

  final Color? color;

  /// 目标线宽（以最终渲染尺寸计；绘制时按缩放折回轮廓坐标系）。
  final double strokeWidth;

  final Duration cycle;

  /// 外部驱动的缺口位置（0..1）；null = 内部循环。
  final double? progress;

  @override
  State<LiteInfinityLoader> createState() => _LiteInfinityLoaderState();
}

class _LiteInfinityLoaderState extends State<LiteInfinityLoader>
    with SingleTickerProviderStateMixin {
  late final AnimationController _controller = AnimationController(
    vsync: this,
    duration: widget.cycle,
  );

  @override
  void initState() {
    super.initState();
    if (widget.progress == null) {
      _controller.repeat();
    }
  }

  @override
  void didUpdateWidget(covariant LiteInfinityLoader oldWidget) {
    super.didUpdateWidget(oldWidget);
    final bool driven = widget.progress != null;
    if (driven == _controller.isAnimating) {
      if (driven) {
        _controller.stop();
      } else {
        _controller.repeat();
      }
    }
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final (List<_ContourPiece> _, double _, ui.Rect bounds) =
        _contourGeometry();
    final double height = widget.width * bounds.height / bounds.width;
    return AnimatedBuilder(
      animation: _controller,
      builder: (BuildContext context, Widget? child) {
        final double cut = widget.progress ?? _controller.value;
        return CustomPaint(
          size: Size(widget.width, height),
          painter: _InfinityPainter(
            cut: cut,
            color: widget.color ?? const Color(0xff101410),
            strokeWidth: widget.strokeWidth,
          ),
        );
      },
    );
  }
}

class _InfinityPainter extends CustomPainter {
  const _InfinityPainter({
    required this.cut,
    required this.color,
    required this.strokeWidth,
  });

  /// 断口起点（0..1，跨闭合点时 wrap）。
  final double cut;
  final Color color;
  final double strokeWidth;

  @override
  void paint(ui.Canvas canvas, ui.Size size) {
    final (_, double length, ui.Rect bounds) = _contourGeometry();
    if (length <= 0 || bounds.width <= 0) {
      return;
    }
    final double scale = math.min(
      size.width / bounds.width,
      size.height / bounds.height,
    );
    // 整条线 = [cut + 断口, cut + 1]，断口 [cut, cut + _kCutLength] 留空——
    // 与 boot frame>=420 段同式（start = movingCut + cutLength；Lite 侧
    // 断口长度放大，见 _kCutLength 注释）。
    final ui.Path segment = _segmentPath(cut + _kCutLength, 1 - _kCutLength);
    canvas.save();
    canvas.translate(
      (size.width - bounds.width * scale) / 2 - bounds.left * scale,
      (size.height - bounds.height * scale) / 2 - bounds.top * scale,
    );
    canvas.scale(scale, scale);
    final ui.Paint paint = ui.Paint()
      ..style = ui.PaintingStyle.stroke
      // Qt QPainter 的默认平头端点：断口两端就是两道干净的切口。
      ..strokeCap = ui.StrokeCap.butt
      ..strokeWidth = strokeWidth / scale
      ..color = color;
    canvas.drawPath(segment, paint);
    canvas.restore();
  }

  @override
  bool shouldRepaint(_InfinityPainter oldDelegate) =>
      oldDelegate.cut != cut ||
      oldDelegate.color != color ||
      oldDelegate.strokeWidth != strokeWidth;
}
