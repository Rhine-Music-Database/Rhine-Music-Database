// [file] lite_detail_flight.dart - 区块索引: [source] [scope] [flight]
import 'dart:io';
import 'dart:ui' show lerpDouble;

import 'package:flutter/foundation.dart';
import 'package:material_ui/material_ui.dart';

import '../../basic/basic_art_cache.dart';
import '../../basic/basic_models.dart';
import '../app/lite_theme.dart';
import 'lite_controls.dart';
import 'lite_detail_dismiss.dart';
import 'lite_media_row.dart';

/// 播放条封面的边长（像素）。
///
/// 展开动画的封面副本要拿**条子上已经解码好的那张图**当垫图：ImageProvider
/// 的键是「文件路径 + cacheWidth」，两边必须逐字一致才能命中图像缓存、首帧
/// 同步出图。所以这个尺寸只能有一处定义，播放条的 `LiteCover` 与副本的垫图
/// 都引用它。
const double kLiteBarCoverSize = 38;

/// [flight] 播放条 → 曲目详情 的展开式入场动画（**仅点底部播放条打开时启用**）。
///
/// 思路（用户定方向）：**播放条上下扩大覆盖出一个详情页**——条子+底栏的
/// 连面磨砂块作为不透明实体向上长满全屏，长出来的表面就是详情页的底；
/// 表面长满后详情整页淡入；封面/标题/艺术家-专辑三枚共享元素从条子上的
/// 矩形飞往页面里的真实落点（落点由 [LiteSongFlightKeys] 在首帧布局后实测），
/// 飞行窗口对齐交接窗口——元素全程飞在表面之内。落定那一帧副本与页面真身
/// 硬切换（位置/字号逐像素一致，叠着淡入淡出反而更显粗），元素身份无缝
/// 换成页面自己的。
///
/// 壳层约定：详情是 [LiteDetailFlight] 时壳层不再垫纸底（表面外透出当前
/// tab 页），纸底由表面自己长出来；其他入口照旧直接垫纸底瞬切。
///
/// 坐标系：捕获的起点矩形是**全局**坐标；换算到图层局部一律走
/// `getTransformTo` 的完整逆/正变换——壳层外存在显示缩放
/// （[LiteDisplayScaleViewport] 的整树 `Transform.scale`，设置里可调），
/// 只做 `shift(-origin)` 平移在缩放 ≠ 1 时会把矩形按缩放系数整体错位
/// （共享元素飞偏/交接闪现的根源）。首帧不画动画层：等首帧布局完成后
/// 实测全部矩形，下一帧动画才起步。
///
/// [dismiss] 下拉 = 「整页跟着手指往下退出」，与普通详情页用同一个实现
/// （[LiteDetailDismiss]）：拖到哪页面就在哪，松手过阈值整页滑出屏幕再摘层。
/// **共享元素的返场动画不跟手**（用户指定：先注掉下拉的元素共享动画）——
/// 返场只在按返回键（[LiteNavigation.back]）时走倒放。
/// 非 flight 入口的曲目详情（[LiteDetailSlide]）下拉行为一致，另外从底部
/// 推入、返回时沿原路径推回。

/// 播放条点击瞬间捕获的入场起点。矩形均为**全局坐标**（捕获时条子可见）。
class LiteFlightSource {
  const LiteFlightSource({
    required this.panel,
    required this.cover,
    required this.title,
    required this.artist,
    required this.song,
    this.artCache,
    this.coverPath,
  });

  /// 播放条磨砂面的矩形（含进度线）。flight 会把它向下扩到连面底栏的底——
  /// 条子和底栏本来就是一块无缝的面，展开窗口以整块面为起点。
  final Rect panel;

  /// 条子上封面/标题/艺术家的矩形。
  final Rect cover;
  final Rect title;
  final Rect artist;

  /// 条子上显示的曲目（副本取内容与封面源）。
  final SirenSong song;
  final BasicArtCache? artCache;

  /// 条子封面**当前上屏**的本地文件路径（`LiteCover.onPath` 回报）。
  ///
  /// 副本用它当垫图：同一路径 + 同一 cacheWidth = 同一个 ImageProvider 键，
  /// 图像缓存里那一帧还在，副本首帧就能同步出图——不会先铺占位块再淡入
  /// （「开始/结束时封面闪一下」）。为空（还没解析出来、或封面是 data:）
  /// 时副本退回原来的占位块 + 淡入。
  final String? coverPath;
}

/// 详情页里三枚共享元素落点的测量钥匙。由打开方创建：页面挂到自己的
/// 封面/标题/艺术家-专辑组件上，flight 在首帧布局后据此实测目标矩形。
class LiteSongFlightKeys {
  final GlobalKey cover = GlobalKey();
  final GlobalKey title = GlobalKey();
  final GlobalKey artist = GlobalKey();
}

/// [flight] 退场时的实时捕获回调：详情开着的时候切了歌，条子上已经是
/// 新曲目——退场前重新捕获条子现状（矩形 + 当前曲目 + 当前上屏的封面
/// 路径），退场副本改飞当前这首。否则副本取**打开时那份**封面/文字，
/// 带着旧封面飞回已显示新曲目的条子上，旧封面在返回的一瞬间闪现；且
/// 落点那一刻副本内容与条子内容不同，摘层时还要再跳一次。捕获失败
/// （null）沿用打开时捕获的 source，退场照旧。共享元素动画始终保留，
/// 不因切歌而缺席。
typedef LiteFlightLiveSource = LiteFlightSource? Function();

/// 飞行进度（0..1，已过缓动；1 = 完成）。页面用它把共享元素真身藏到
/// 交接窗口开始，再淡入接棒。
class LiteFlightScope extends InheritedWidget {
  const LiteFlightScope({
    required this.flight,
    required super.child,
    super.key,
  });

  final ValueListenable<double> flight;

  static ValueListenable<double>? maybeOf(BuildContext context) =>
      context.dependOnInheritedWidgetOfExactType<LiteFlightScope>()?.flight;

  @override
  bool updateShouldNotify(LiteFlightScope oldWidget) => false;
}

/// 副本到站（占全程比例）：飞行的终点，此后副本停在落点矩形上等收尾。
const double kLiteFlightHandoffFrom = 0.82;

/// 一次飞行（入场/倒放退场共用）的全程时长。入场与退场走同一个控制器，
/// 所以两段严格等长；调整这里即同时改增减两个方向。曲线只管快慢比例，
/// 两端的加减速要「看得见」得有绝对时长；反过来，时长压得太短时，缓起
/// 段与滑行段被压扁、峰值速度被抬高（见 [_GlideCurve]），中段会重新变弹射。
const Duration kLiteFlightDuration = Duration(milliseconds: 500);

/// 页面共享元素在飞行进度 [t] 下的透明度：**硬切**，t 到 1 之前一直藏着。
///
/// 刻意不做交叉淡入淡出。副本和页面真身是**同一条文本**，两份叠在同一
/// 位置时抗锯齿边缘被画两遍：透明度各 0.5 时内部墨量是 0.75 而不是 0.5，
/// 整段交接窗里字会先变粗再回正——观感就是「落地/按返回时闪一下」。
/// 而两份的字号、字重、行高、落点矩形都已经对齐（副本按实测落点放置、
/// 不额外覆盖行高），直接切换逐像素一致，看不见接缝。
double liteFlightRevealOpacity(double t) => t >= 1 ? 1 : 0;

/// 页面侧共享元素包装：在 flight 下按交接窗口淡入；无 flight（其他入口）
/// 时原样透出，零开销。
class LiteFlightFade extends StatelessWidget {
  const LiteFlightFade({required this.child, super.key});

  final Widget child;

  @override
  Widget build(BuildContext context) {
    final ValueListenable<double>? flight = LiteFlightScope.maybeOf(context);
    if (flight == null) return child;
    return ValueListenableBuilder<double>(
      valueListenable: flight,
      builder: (BuildContext context, double t, Widget? child) =>
          Opacity(opacity: liteFlightRevealOpacity(t), child: child),
      child: child,
    );
  }
}

class LiteDetailFlight extends StatefulWidget {
  const LiteDetailFlight({
    required this.source,
    required this.flightKeys,
    required this.child,
    this.liveSource,
    this.closeEpoch,
    this.onClosed,
    this.onDismiss,
    super.key,
  });

  final LiteFlightSource source;
  final LiteSongFlightKeys flightKeys;

  /// [flight] 退场时的实时捕获回调（见 [LiteFlightLiveSource]）：详情开着
  /// 时切了歌，退场副本改飞当前这首。
  final LiteFlightLiveSource? liveSource;

  /// 真详情页（LiteSongPage，挂了 [LiteSongFlightKeys]）。
  final Widget child;

  /// [flight] 关闭请求信号（导航递增纪元）：递增即开始**倒放退场**——入场
  /// 中被请求时从当前进度直接反向（打断动画适配），落定态被请求时从 1
  /// 反向。导航在 [LiteNavigation.back] 命中 flight 详情时递增。
  final ValueListenable<int>? closeEpoch;

  /// [flight] 倒放退场结束（t 回到 0，表面/副本与底层 tab 页+播放条完全
  /// 重合）：通知导航真正摘层（[LiteNavigation.finishFlightClose]）。
  final VoidCallback? onClosed;

  /// [dismiss] 下拉退场判定成立（用户把详情页往下拖过了阈值并松手）：
  /// 由导航侧的 `back()` 接管（它会置 flightClosing 并递增关闭纪元，
  /// flight 随后从**拖动到的进度**继续倒放到 t=0）。为空时退化为直接
  /// 倒放（不通知导航，只适合测试）。
  final VoidCallback? onDismiss;

  @override
  State<LiteDetailFlight> createState() => _LiteDetailFlightState();
}

/// 一次飞行的全部矩形（图层局部坐标；panel 已扩到连面底栏的底）。
typedef _FlightRects = ({
  Size layer,
  Rect panel,
  Rect cover,
  Rect title,
  Rect artist,
  Rect coverTo,
  Rect titleTo,
  Rect artistTo,
});

/// 「缓起 → 大力加速 → 大力刹车 → 滑行到停」分段曲线（用户描述的节奏）。
///
/// 速度按四段折线式剖面走，每段内部用 smoothstep（3x²−2x³）过渡，
/// 段边界速度相接、加速度为 0 → 位移 C1 连续，没有顿挫：
///
/// | 段 | 时间占比 | 速度（以峰值为 1） | 说明 |
/// |---|---|---|---|
/// | 缓起 | 0 – 30% | 0 → **0.15** | 用户指定：起步只爬到 0.15，很肉 |
/// | 大力加速 | 30 – 45% | 0.15 → 1.0 | 中段猛推 |
/// | 大力刹车 | 45 – 60% | 1.0 → 0.30 | 快速卸力 |
/// | 滑行 | 60 – 100% | 0.30 → 0 | 占四成时间，慢一倍有余 |
///
/// 位移 = 各段速度积分 / 总面积，是闭式的（[`_smoothstepArea`]），
/// 不需要数值积分。注意归一化：两端（缓起 30% + 滑行 40% 时间）拿走了
/// 大半行程的"预算"，峰值速度会被抬到约 3.75× 平均速度——这是
/// 「两端更慢」的数学代价，只能靠总时长（[kLiteFlightDuration]）缓和。
///
/// 非对称：关闭时控制器倒放，速度剖面镜像成 `v(1−t)`——滑行起步、
/// 加速到峰值、较快刹住。
class _GlideCurve extends Curve {
  const _GlideCurve();

  /// 缓起段结束（占全程比例）。
  static const double _t1 = 0.30;

  /// 大力加速段结束。
  static const double _t2 = 0.45;

  /// 大力刹车段结束（此后滑行到停）。
  static const double _t3 = 0.60;

  /// 缓起段末速（以峰值为 1）：起步只爬到 0.15。
  static const double _v1 = 0.15;

  /// 峰值速度（归一化前的基准值）。
  static const double _v2 = 1.0;

  /// 滑行段起始速度（刹车后的残余速度）。
  static const double _v3 = 0.30;

  /// 速度曲线下总面积（未乘峰值系数）：每段 = 时长 × 两端速度均值。
  static const double _kArea =
      _t1 * _v1 / 2 +
      (_t2 - _t1) * (_v1 + _v2) / 2 +
      (_t3 - _t2) * (_v2 + _v3) / 2 +
      (1 - _t3) * _v3 / 2;

  /// smoothstep 及其原函数（∫₀^x (3s²−2s³) ds = x³ − x⁴/2）。
  static double _area(double x) => x * x * x - x * x * x * x / 2;

  /// 区间起始到 x 的位移（未乘峰值系数）：时长 × (v_start·x + Δv·∫smoothstep)。
  static double _segment(
    double x,
    double duration,
    double vStart,
    double vEnd,
  ) => duration * (vStart * x + (vEnd - vStart) * _area(x));

  /// 累计位移（未归一化）。
  static double _cumulative(double t) {
    final double a1 = _t1 * _v1 / 2;
    if (t <= _t1) return _segment(t / _t1, _t1, 0, _v1);
    final double a2 = a1 + (_t2 - _t1) * (_v1 + _v2) / 2;
    if (t <= _t2) {
      return a1 + _segment((t - _t1) / (_t2 - _t1), _t2 - _t1, _v1, _v2);
    }
    final double a3 = a2 + (_t3 - _t2) * (_v2 + _v3) / 2;
    if (t <= _t3) {
      return a2 + _segment((t - _t2) / (_t3 - _t2), _t3 - _t2, _v2, _v3);
    }
    return a3 + _segment((t - _t3) / (1 - _t3), 1 - _t3, _v3, 0);
  }

  @override
  double transformInternal(double t) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    return (_cumulative(t) / _kArea).clamp(0.0, 1.0);
  }
}

class _LiteDetailFlightState extends State<LiteDetailFlight>
    with TickerProviderStateMixin {
  static const Duration _kDuration = kLiteFlightDuration;

  /// [motion] 主曲线：缓起 → 大力加速 → 大力刹车 → 滑行到停（见
  /// [_GlideCurve]）。之前试过对称幂次（速度全堆中点 → 弹射/撞墙）、
  /// 「缓起-匀速-缓停」（中段匀速 → 像平移）、Beta 形状（两端仍然爬得太
  /// 快），都不对。这条把四段的时间/速度节点写成常量，两端直接按用户给
  /// 的数走：缓起只爬到 0.15、滑行占四成时间。
  /// 表面扩张、整页淡入、共享元素飞行与交接淡入淡出共用这一条主曲线——
  /// 各窗口内只做线性映射，不再叠加自己的缓动。
  static const Curve _kCurve = _GlideCurve();

  /// 表面扩张完成点（占全程比例）：播放条+底栏的连面磨砂块作为**不透明
  /// 实体**向上长满全屏——长出来的表面就是详情页的底（用户定方向）。
  static const double _kSurfaceUntil = 0.62;

  /// 详情页整页淡入的窗口：表面长满后页面才上来（表面此时已是 paper 同
  /// 色，衔接无跳变）。
  static const double _kPageFrom = 0.55;
  static const double _kPageUntil = 0.92;

  /// 共享元素副本的飞行窗口：起点稍等表面铺开场，终点对齐副本到站点
  /// （82% 到站后停住，真身到 [kLiteFlightRevealFrom] 才接棒）——元素全程
  /// 飞在表面之内，不悬空。
  static const double _kFlyFrom = 0.10;
  static const double _kFlyUntil = kLiteFlightHandoffFrom;

  /// 飞行前标题/艺术家副本的字号（条子样式）→ 落点字号（页面样式）。
  static const double _kTitleFrom = 13;
  static const double _kTitleTo = 26;
  static const double _kArtistFrom = 9;
  static const double _kArtistTo = 12;

  late final AnimationController _controller =
      AnimationController(vsync: this, duration: _kDuration)
        ..addListener(_publish)
        ..addStatusListener(_onStatus);

  final ValueNotifier<double> _flightT = ValueNotifier<double>(0);

  /// 一帧的进度：`raw` 是线性进度（未过主曲线），`t` 是过了主曲线的飞行
  /// 进度。表面渐实按 raw 折算的**真实时间**窗口走，表面/页面/副本按 t 走；
  /// 两者必须由同一帧的同一个值推出，否则「表面刚好盖住播放条」与「副本
  /// 接上」会差一帧，中间那帧字会空掉。
  ///
  /// [dismiss] 下拉退场不在这条通道里：见 build 外层包的 [LiteDetailDismiss]
  /// ——下拉只用「整页下移退出」，共享元素的返场动画不跟手（用户指定）。
  final ValueNotifier<({double raw, double t})> _frame =
      ValueNotifier<({double raw, double t})>((raw: 0, t: 0));

  /// 表面从透明渐实的时长（用户指定的 200ms 过渡）。
  static const Duration _kSurfaceFadeIn = Duration(milliseconds: 200);

  /// 渐实占全程的比例（raw 进度单位）。表面与共享元素副本共用这一个数：
  /// 表面不透明的瞬间副本正好接手，同一帧内完成交接。
  static final double _kSurfaceFadeFraction =
      _kSurfaceFadeIn.inMicroseconds / kLiteFlightDuration.inMicroseconds;

  /// [flight] 退场中：closeEpoch 递增后置位，倒放到 t=0 回调 [widget.onClosed]
  /// 后由导航摘层。入场中被打断时同样置位——控制器从当前进度直接反向。
  bool _closing = false;

  /// 摘层回调已发过（`_onStatus` 与拖动收尾都会触发，见 [_notifyClosed]）。
  bool _closedNotified = false;
  _FlightRects? _rects;

  /// [stale] 退场时重新捕获的条子现状（null = 沿用打开时的
  /// [LiteDetailFlight.source]）：详情开着时切了歌的话，退场副本的内容与
  /// 起点矩形都换成当前这首，落回条子无内容跳变。
  LiteFlightSource? _closeSource;

  void _publish() {
    final double raw = _controller.value;
    final double t = _kCurve.transform(raw);
    _frame.value = (raw: raw, t: t);
    _flightT.value = t;
  }

  void _onStatus(AnimationStatus status) {
    if (status == AnimationStatus.dismissed && _closing) {
      // [flight] 退场倒放完成：t=0 渲染与底层 tab 页/播放条重合，此刻
      // 通知导航摘层（摘层前保持 t=0 渲染，摘层无跳变）。
      _notifyClosed();
    }
  }

  /// 摘层通知只发一次（`back()` 的倒放与下拉退出两条路径都可能走到）。
  void _notifyClosed() {
    if (_closedNotified) return;
    _closedNotified = true;
    widget.onClosed?.call();
  }

  /// [flight] 关闭请求（导航 back 命中 flight 详情）：从当前进度倒放退场。
  void _startClose() {
    if (_closing || !mounted) return;
    _closing = true;
    // [stale] 退场前重新捕获条子现状：详情开着时切了歌的话，条子上已是
    // 新曲目——副本改飞当前这首（矩形与内容一起换），落回条子无内容跳变，
    // 旧封面不会在返回瞬间闪现。捕获失败沿用打开时那份，动画照旧。
    final LiteFlightSource? fresh = widget.liveSource?.call();
    if (fresh != null) {
      final _FlightRects? rects = _measuredRects(fresh);
      if (rects != null) {
        setState(() {
          _closeSource = fresh;
          _rects = rects;
        });
      }
    }
    if (_controller.value <= 0) {
      // 尚未起步就被关闭：没有可倒放的过程，直接收尾摘层。
      _notifyClosed();
      return;
    }
    // 入场中被打断 = 从当前值反向；落定态 = 从 1 反向。表面/页面/副本
    // 全部由 _flightT 驱动，反向自动成立，无需单独的退场时间线。
    _controller.reverse();
  }

  /// 用**实测**图层矩形组装（播放条点击瞬间捕获 + 首帧后量到的落点）。
  /// [source] 是起点数据的来源：入场用 [LiteDetailFlight.source]，退场可能
  /// 换成重新捕获的条子现状（[LiteDetailFlight.liveSource]）。
  /// 全局 → 图层局部走**完整逆变换**：壳层外还有 LiteDisplayScaleViewport
  /// 的整树 `Transform.scale`（设置里可调显示缩放），只做 `shift(-origin)`
  /// 平移在缩放 ≠ 1 时会把矩形按缩放系数整体错位。
  _FlightRects? _measuredRects(LiteFlightSource source) {
    final RenderBox? self = context.findRenderObject() as RenderBox?;
    if (self == null || !self.attached || !self.hasSize) return null;
    final Matrix4 globalToLayer = self.getTransformTo(null)..invert();
    Rect local(Rect globalRect) =>
        MatrixUtils.transformRect(globalToLayer, globalRect);

    // 落点钥匙：直接取「钥匙盒 → 图层」的正变换，任何祖先变换都成立。
    Rect? rectOfKey(GlobalKey key) {
      final BuildContext? ctx = key.currentContext;
      if (ctx == null) return null;
      final RenderObject? ro = ctx.findRenderObject();
      if (ro is! RenderBox || !ro.attached || !ro.hasSize) return null;
      return MatrixUtils.transformRect(
        ro.getTransformTo(self),
        Offset.zero & ro.size,
      );
    }

    // 连面窗口：播放条矩形向下扩到底栏底（图层底）。条子+底栏本来就是
    // 一块无缝的磨砂面，展开窗口以整块面为起点。
    final Rect rawPanel = local(source.panel);
    final Rect panel = Rect.fromLTRB(
      rawPanel.left,
      rawPanel.top,
      rawPanel.right,
      self.size.height,
    );
    return (
      layer: self.size,
      panel: panel,
      cover: local(source.cover),
      title: local(source.title),
      artist: local(source.artist),
      // 落点实测；某个元素测不到（比如没有艺术家-专辑行的歌）就让它落回
      // 原地，随交接一起淡出。
      coverTo: rectOfKey(widget.flightKeys.cover) ?? panel,
      titleTo: rectOfKey(widget.flightKeys.title) ?? panel,
      artistTo: rectOfKey(widget.flightKeys.artist) ?? panel,
    );
  }

  void _measureAndStart() {
    if (!mounted) return;
    final _FlightRects? rects = _measuredRects(widget.source);
    if (rects == null) {
      // 布局未就绪（理论只在极端时序出现）：下一帧重试。绝不退回解析
      // 近似——缩放视口/任意祖先变换下解析值都可能错位，宁缺一帧不错位。
      WidgetsBinding.instance.addPostFrameCallback((_) => _measureAndStart());
      return;
    }
    setState(() => _rects = rects);
    _controller.forward(from: 0);
  }

  @override
  void initState() {
    super.initState();
    widget.closeEpoch?.addListener(_onCloseRequested);
    WidgetsBinding.instance.addPostFrameCallback((_) => _measureAndStart());
  }

  @override
  void didUpdateWidget(LiteDetailFlight oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.closeEpoch != widget.closeEpoch) {
      oldWidget.closeEpoch?.removeListener(_onCloseRequested);
      widget.closeEpoch?.addListener(_onCloseRequested);
    }
  }

  @override
  void dispose() {
    widget.closeEpoch?.removeListener(_onCloseRequested);
    _controller.dispose();
    _flightT.dispose();
    _frame.dispose();
    super.dispose();
  }

  void _onCloseRequested() => _startClose();

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final bool dark = Theme.brightnessOf(context) == Brightness.dark;
    // 表面起点色：磨砂面板着色的实体近似（LiteFrostedPanel 同款 paper 掺白
    // /掺黑公式）——t=0 与条子观感衔接，随扩张过渡到 paper。
    final Color frost = Color.alphaBlend(
      (dark ? Colors.black : Colors.white).withValues(alpha: dark ? .3 : .55),
      palette.paper,
    );
    final Widget page = widget.child;
    // [flight] 始终走动画层：落定（t=1）后 _flightT 不再变化、副本撤场、
    // 表面即 paper 纯色——观感与普通详情一致且无逐帧重建；退场请求直接
    // 反向播放，不经历「摘动画层/重挂整页」的重建（原 _done 分支在关闭
    // 起点会重挂页面，debug 下是一次明显卡顿）。
    //
    // 分层（自底向上）：
    // 1) 表面：条子+底栏的连面块作为**不透明实体**向上长满全屏（前 62%
    //    完成）——长出来的表面就是详情页的底，窗口外透出 tab 页；退场时
    //    原路塌回，逐渐露出底下的 tab 页/播放条/底栏。
    // 2) 页面：表面长满后整页淡入（表面已是 paper 同色，衔接无跳变）；
    // 3) 共享元素副本：封面/标题/艺术家-专辑从条子矩形飞往页面落点，
    //    飞行窗口起点晚于表面铺开场、终点对齐交接窗口——全程在表面内。
    final Widget result = ValueListenableBuilder<({double raw, double t})>(
      // 监听**逐帧进度**：表面渐实按真实时间（raw）走、共享元素按主曲线
      // （t）飞，两者必须在同一个 builder 里由同一帧推出——否则「表面刚好
      // 完全遮住播放条」与「副本接上」会差一帧，中间那帧文字会空掉（见下面
      // 的 [occlude] 说明）。
      valueListenable: _frame,
      child: page,
      builder:
          (
            BuildContext context,
            ({double raw, double t}) progress,
            Widget? pageChild,
          ) {
            final double raw = progress.raw;
            final double t = progress.t;
            final _FlightRects? rects = _rects;
            if (rects == null) {
              // [flight] 矩形实测前不画动画层：只把页面挂在透明层里等测量
              // （落点钥匙要靠真实布局）。首帧仅此一帧，下一帧动画即起步；
              // 解析近似在缩放视口/任意祖先变换下都可能错位，宁缺一帧。
              // 不用 Positioned.fill：壳层 Stack 与测试容器都是 expand 约束，
              // 普通子节点即铺满，也不要求本组件必须待在 Stack 里。
              return Opacity(opacity: 0, child: pageChild!);
            }
            // 表面窗口内线性映射，主曲线已经提供缓入缓出，这里不再叠加缓动。
            final double surfaceT = (t / _kSurfaceUntil).clamp(0.0, 1.0);
            final Rect surface = Rect.lerp(
              rects.panel,
              Offset.zero & rects.layer,
              surfaceT,
            )!;
            // 表面渐实进度（真实时间窗口，见 [_kSurfaceFadeIn]）：同一帧里
            // 既决定表面不透明度、也决定共享元素副本的可见度。
            final double surfaceFade = (raw / _kSurfaceFadeFraction).clamp(
              0.0,
              1.0,
            );
            final double pageT = ((t - _kPageFrom) / (_kPageUntil - _kPageFrom))
                .clamp(0.0, 1.0);
            final double flyT = ((t - _kFlyFrom) / (_kFlyUntil - _kFlyFrom))
                .clamp(0.0, 1.0);
            final double reveal = liteFlightRevealOpacity(t);
            // [occlude] 副本的可见度必须跟着表面的渐实走，不能从第一帧就
            // 满不透明：t=0 时副本矩形正好压在播放条的封面/标题/副标题上，
            // 而播放条本身还在下面正常绘制——两份同样的字（各自的图层、各自
            // 的亚像素相位）叠在一起，描边像素被画两遍，观感就是「共享元素
            // 变粗了」。跟着表面渐实走以后，开头只有条子自己的字，200ms 后
            // 表面已完全不透明、条子被遮住，副本才独当一面，全程同一时刻
            // 只有一份清晰的字。退场倒放时同一条 opacity 反向，也严丝合缝。
            final double copyOpacity = (1 - reveal) * surfaceFade;
            // [stale] 退场副本内容取重新捕获的那份（切歌后 = 当前这首），
            // 未重新捕获（没切歌或捕获失败）沿用打开时那份。
            final LiteFlightSource source = _closeSource ?? widget.source;
            return Stack(
              fit: StackFit.expand,
              children: <Widget>[
                // 1) 不透明表面：条子实体向上扩大，盖满后即详情页纸底。
                //    顶边线跟随表面顶端移动——表面与列表同为 paper 系底色，
                //    没有这条边界线，「扩大」的动势在列表上几乎不可见；长满
                //    即随边界一起消失（使命完成）。
                //    [transition] 实体同时从透明渐实：点击首帧若直接盖上不透明
                //    色，底下的磨砂模糊与底栏会「一刀切」地消失（用户反馈的
                //    突变）。渐实走独立的**真实时间**窗口（[_kSurfaceFadeIn]
                //    200ms，读线性进度 [_rawT]），不被主曲线或总时长改变——
                //    调动画曲线不应该顺带改掉这块过渡的手感。
                Positioned.fromRect(
                  rect: surface,
                  child: Opacity(
                    key: const ValueKey<String>('flight-surface'),
                    opacity: surfaceFade,
                    child: DecoratedBox(
                      decoration: BoxDecoration(
                        color: Color.lerp(frost, palette.paper, surfaceT)!,
                        border: surfaceT < 1
                            ? Border(
                                top: BorderSide(
                                  color: palette.line.withValues(
                                    alpha: .9 * (1 - surfaceT),
                                  ),
                                  width: 1.2,
                                ),
                              )
                            : null,
                      ),
                    ),
                  ),
                ),
                // 2) 详情页整页淡入（表面长满后才上来；共享元素真身在交接
                //    窗口前仍是藏着的，见 LiteFlightFade）。RepaintBoundary
                //    把页面缓存成独立图层：淡入/淡出期间每帧只改图层透明
                //    度，页面子树不再逐帧重录（debug 下整页逐帧重录是卡顿
                //    主因之一）。
                Positioned.fill(
                  child: Opacity(
                    key: const ValueKey<String>('flight-page'),
                    opacity: pageT,
                    child: RepaintBoundary(child: pageChild!),
                  ),
                ),
                // 3) 共享元素飞行副本：入场飞行与退场倒放都在场（退场时从
                //    页面落点原路飞回条子矩形，与真身反向交接）。
                //    可见度 = 表面渐实 ×（1 − 接棒）：任何时刻都只有**一份**字
                //    是满不透明的——开头是条子那份，中段是副本，落定那一帧
                //    才硬切回页面真身；落定后这个乘积正好是 0，副本自己就是
                //    隐形的。
                //
                //    [keep] 落定后**不撤场**（以前是 `if (_closing || t < 1)`）：
                //    撤了再挂就换了一套 element，副本里的封面要重新解析路径、
                //    重新解码，`_reveal` 也从 0 重来——按返回键的那一瞬，落点
                //    上那张清晰封面会先退成垫图（38px 放大）再慢慢变清，就是
                //    用户报的「触发返回时闪一下」。常驻（隐形）后返回动画直接
                //    用现成的那一帧反向飞回去。
                _CoverCopy(
                  source: source,
                  rect: Rect.lerp(rects.cover, rects.coverTo, flyT)!,
                  dimension: rects.coverTo.shortestSide
                      .clamp(64.0, 560.0)
                      .toDouble(),
                  opacity: copyOpacity,
                ),
                _TextCopy(
                  text: source.song.title,
                  from: rects.title,
                  to: rects.titleTo,
                  progress: flyT,
                  fromSize: _kTitleFrom,
                  toSize: _kTitleTo,
                  color: palette.ink,
                  weight: FontWeight.w600,
                  opacity: copyOpacity,
                ),
                _TextCopy(
                  // 副本文本与页面真身一致（artist - album 全式）——交接窗里
                  // 副本淡出真身淡入时文本无跳变；出发帧与条子上的短文本
                  // 差异可接受（小字号且被表面覆盖瞬间）。
                  text: liteSongSubtitle(
                    source.song.artist,
                    source.song.album,
                  ),
                  from: rects.artist,
                  to: rects.artistTo,
                  progress: flyT,
                  fromSize: _kArtistFrom,
                  toSize: _kArtistTo,
                  color: palette.muted,
                  weight: FontWeight.w400,
                  opacity: copyOpacity,
                ),
              ],
            );
          },
    );
    return LiteFlightScope(
      flight: _flightT,
      // [dismiss] 下拉 = 「整页跟着手指往下退出」，与普通详情页
      // （[LiteDetailDismiss]）**同一个实现**：所有详情的下拉手感一致。
      // 共享元素的返场动画不跟手（用户指定：注掉下拉的元素共享动画）——
      // 拖到哪页面就在哪，松手过阈值整页滑出屏幕再摘层。
      //
      // `paper: false`：flight 自己的表面就是详情页的纸底，这里再垫一层会
      // 在入场动画里把底下的 tab 页/播放条整个盖住。
      // `canStart`：入场/倒放期间不接受下拉（那时表面还在长/塌）。
      child: LiteDetailDismiss(
        paper: false,
        canStart: () => !_closing && !_controller.isAnimating,
        // 过阈值滑出屏幕后摘层：有导航就交给 back()（置 flightClosing、
        // 递增关闭纪元，返场在屏幕外空跑完再摘），否则自己收尾。
        onDismiss: widget.onDismiss ?? _notifyClosed,
        child: result,
      ),
    );
  }
}

/// 封面副本：与条子上同源的封面图。**解码尺寸固定**（= 页面封面尺寸），
/// 飞行矩形每帧变化只靠 FittedBox 缩放显示——若 dimension 随矩形每帧变，
/// ImageProvider 的 cacheWidth 每帧不同会每帧触发一次解码（帧率杀手）；
/// 固定按终态尺寸解码、中途缩小显示，全程清晰且只解码一次。落定后与页面
/// 真身硬切换（同一个图档、同一个尺寸，换过去逐像素一致）。
///
/// [seed] 条子上那张图的垫层：副本是新 element，`localPath()` 是一次跨
/// isolate 的异步往返，高分辨率版本解码也要一两帧——这段时间没有垫图就是
/// 「占位块闪现」（用户报的「开始/结束时封面重新加载闪一下」）。垫图用
/// 条子**同一条路径 + 同一个小 cacheWidth**，图像缓存里那一帧还在，首帧
/// 同步出图；高分辨率版本出帧后淡入替换，分辨率升到页面实测落点尺寸。
class _CoverCopy extends StatelessWidget {
  const _CoverCopy({
    required this.source,
    required this.rect,
    required this.dimension,
    required this.opacity,
  });

  final LiteFlightSource source;
  final Rect rect;
  final double dimension;
  final double opacity;

  /// 垫图：条子封面已经解码好的那一帧（同一个键 → 同步命中）。
  Widget? _seed(BuildContext context) {
    final String? path = source.coverPath;
    if (path == null || path.isEmpty) return null;
    return Image.file(
      File(path),
      fit: BoxFit.cover,
      gaplessPlayback: true,
      // cacheWidth 必须与播放条的 LiteCover 逐字一致（同 dimension、同 dpr）
      // 才算同一个 ImageProvider 键，才能同步命中已经解码好的那一帧。
      cacheWidth: (kLiteBarCoverSize * MediaQuery.devicePixelRatioOf(context))
          .ceil(),
      filterQuality: FilterQuality.low,
      // 文件可能刚好被清理：垫图失败就算了，落到占位块。
      errorBuilder: (BuildContext context, Object error, StackTrace? stack) =>
          const SizedBox.expand(),
    );
  }

  @override
  Widget build(BuildContext context) {
    return Positioned.fromRect(
      rect: rect,
      child: IgnorePointer(
        child: Opacity(
          opacity: opacity,
          child: FittedBox(
            fit: BoxFit.fill,
            child: SizedBox(
              width: dimension,
              height: dimension,
              child: LiteCover(
                cover: source.song.cover,
                artCache: source.artCache,
                glyph: LiteGlyph.music,
                dimension: dimension,
                // [match] 与页面真身取**同一个图档**（原图，取不到回落到
                // 缩略图）：同一个 ImageProvider 键 → 共用一次解码，且交接
                // 那一瞬两张图逐像素相同——否则「缩略图 → 原图」的锐度差
                // 会在落定/返回的瞬间闪一下。
                source: LiteCoverSource.original,
                seed: _seed(context),
              ),
            ),
          ),
        ),
      ),
    );
  }
}

/// 文本副本：条子样式（小字号左对齐）随矩形放大并过渡到页面样式
/// （大字号左对齐），交接窗口里淡出。
class _TextCopy extends StatelessWidget {
  const _TextCopy({
    required this.text,
    required this.from,
    required this.to,
    required this.progress,
    required this.fromSize,
    required this.toSize,
    required this.color,
    required this.weight,
    required this.opacity,
  });

  final String text;
  final Rect from;
  final Rect to;

  /// 飞行进度（0..1，已映射到飞行窗口；字号/对齐/矩形都用它插值）。
  final double progress;
  final double fromSize;
  final double toSize;
  final Color color;
  final FontWeight weight;
  final double opacity;

  @override
  Widget build(BuildContext context) {
    return Positioned.fromRect(
      rect: Rect.lerp(from, to, progress)!,
      // 副本永不接手势：落定后它是隐形的，但仍在页面之上。
      child: IgnorePointer(
        child: Opacity(
          opacity: opacity,
          child: Align(
            alignment: Alignment.lerp(
              Alignment.centerLeft,
              Alignment.centerLeft,
              progress,
            )!,
            child: Text(
              text,
              maxLines: 1,
              softWrap: false,
              overflow: TextOverflow.visible,
              style: TextStyle(
                color: color,
                fontSize: lerpDouble(fromSize, toSize, progress),
                fontWeight: weight,
                // 不覆盖 height：条子上的原文与页面落点的原文都吃字体默认行高，
                // 这里强加一个 1.2 会让副本的行盒（以及基线）与两端都差半像素
                // 到一像素——接手的瞬间字会「跳」一下，叠画时还会显得更粗。
              ),
            ),
          ),
        ),
      ),
    );
  }
}
