// [file] lite_perf.dart - 区块索引: [perf] [measure] [report]
import 'dart:async';
import 'dart:developer' as developer;
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:flutter/painting.dart';
import 'package:flutter/scheduler.dart';

// [perf] Lite 调试性能探针；release 零初始化、零定时器和零日志。
final class LitePerfMonitor {
  static const int _maxSamples = 600;
  static bool _installed = false;
  static Timer? _timer;
  static final Map<String, int> _counters = <String, int>{};
  // [measure] 单调累计；report() 只清 _counters，窗口差值要跨过 5s 抽样点才准。
  static final Map<String, int> _totals = <String, int>{};
  static final Map<String, List<int>> _durations = <String, List<int>>{};
  static final Map<String, int> _durationCounts = <String, int>{};
  static List<FrameTiming> _frames = <FrameTiming>[];

  // [measure] 手势窗口：begin 到 end 之间到达的帧单独结算，不受 5s report 清样影响。
  // 帧间隔用 post-frame 时间戳自测：addTimingsCallback 是批量补发的，
  // 200ms 级的手势窗口只能等到一两批，靠它数帧会严重偏少。
  static bool _windowActive = false;
  static String _windowName = '';
  static Map<String, Object?> _windowData = const <String, Object?>{};
  static List<FrameTiming> _windowFrames = <FrameTiming>[];
  static List<int> _windowTicks = <int>[];
  static String _windowCounter = '';
  static int _windowCounterStart = 0;
  static final Stopwatch _windowWatch = Stopwatch();
  static int _windowImageBytes = 0;

  static bool get enabled =>
      kDebugMode && Platform.environment['FLUTTER_TEST'] != 'true';

  static void install() {
    if (!enabled || _installed) return;
    _installed = true;
    SchedulerBinding.instance.addTimingsCallback(_onTimings);
    _timer = Timer.periodic(const Duration(seconds: 5), (_) => report());
    event('session_start');
  }

  static void event(String name, [Map<String, Object?> data = const {}]) {
    if (!enabled || !_installed) return;
    final String suffix = data.isEmpty
        ? ''
        : ' ${data.entries.map((entry) => '${entry.key}=${entry.value}').join(' ')}';
    final String line = '[lite.perf] $name$suffix';
    debugPrint(line);
    developer.log(line, name: 'rhine.lite.perf');
  }

  static void count(String name) {
    if (!enabled || !_installed) return;
    _counters.update(name, (int value) => value + 1, ifAbsent: () => 1);
    _totals.update(name, (int value) => value + 1, ifAbsent: () => 1);
  }

  static void duration(String name, Duration value) {
    if (!enabled || !_installed) return;
    final List<int> samples = _durations.putIfAbsent(name, () => <int>[]);
    _durationCounts.update(name, (int value) => value + 1, ifAbsent: () => 1);
    samples.add(value.inMicroseconds);
    if (samples.length > _maxSamples) samples.removeAt(0);
  }

  static Future<T> measure<T>(
    String name,
    Future<T> Function() action, {
    Map<String, Object?> data = const {},
  }) async {
    if (!enabled || !_installed) return action();
    final Stopwatch watch = Stopwatch()..start();
    event('$name.start', data);
    try {
      final T result = await action();
      watch.stop();
      duration(name, watch.elapsed);
      event('$name.end', <String, Object?>{
        ...data,
        'us': watch.elapsedMicroseconds,
      });
      return result;
    } catch (error, stack) {
      watch.stop();
      duration(name, watch.elapsed);
      event('$name.error', <String, Object?>{
        ...data,
        'us': watch.elapsedMicroseconds,
        'error': error,
      });
      Error.throwWithStackTrace(error, stack);
    }
  }

  static T measureSync<T>(
    String name,
    T Function() action, {
    Map<String, Object?> data = const {},
  }) {
    if (!enabled || !_installed) return action();
    final Stopwatch watch = Stopwatch()..start();
    final T result = action();
    watch.stop();
    duration(name, watch.elapsed);
    if (watch.elapsedMilliseconds >= 4) {
      event('$name.slow', <String, Object?>{
        ...data,
        'us': watch.elapsedMicroseconds,
      });
    }
    return result;
  }

  static void _onTimings(List<FrameTiming> timings) {
    if (!enabled || !_installed) return;
    if (_windowActive) _windowFrames.addAll(timings);
    _frames = <FrameTiming>[..._frames, ...timings];
    if (_frames.length > _maxSamples) {
      _frames = _frames.sublist(_frames.length - _maxSamples);
    }
  }

  // [measure] 打开一个手势窗口：记录窗口内的帧、起止偏移与图片缓存增量。
  static void beginWindow(
    String name, [
    Map<String, Object?> data = const {},
    String counter = '',
  ]) {
    if (!enabled || !_installed) return;
    _windowActive = true;
    _windowName = name;
    _windowData = data;
    _windowFrames = <FrameTiming>[];
    _windowTicks = <int>[];
    _windowCounter = counter;
    _windowCounterStart = counter.isEmpty ? 0 : (_totals[counter] ?? 0);
    _windowImageBytes = PaintingBinding.instance.imageCache.currentSizeBytes;
    _windowWatch
      ..reset()
      ..start();
    SchedulerBinding.instance.addPostFrameCallback(_windowTick);
    SchedulerBinding.instance.scheduleFrame();
  }

  // [measure] 每帧登记时间戳；窗口关闭后不再续订。
  static void _windowTick(Duration stamp) {
    if (!_windowActive) return;
    _windowTicks.add(stamp.inMicroseconds);
    SchedulerBinding.instance.addPostFrameCallback(_windowTick);
  }

  // [measure] 关闭窗口：动画结束即停表，再等 260ms 让批量到达的 FrameTiming 收全。
  static void endWindow() {
    if (!enabled || !_installed || !_windowActive) return;
    _windowWatch.stop();
    Timer(const Duration(milliseconds: 260), _flushWindow);
  }

  static void _flushWindow() {
    if (!_windowActive) return;
    _windowActive = false;
    final List<FrameTiming> frames = _windowFrames;
    final List<int> ticks = _windowTicks;
    _windowFrames = <FrameTiming>[];
    _windowTicks = <int>[];
    final List<double> gaps = <double>[
      for (int index = 1; index < ticks.length; index++)
        (ticks[index] - ticks[index - 1]) / 1000,
    ]..sort();
    final List<double> totalMs = <double>[
      for (final FrameTiming frame in frames)
        frame.totalSpan.inMicroseconds / 1000,
    ]..sort();
    final List<double> buildMs = <double>[
      for (final FrameTiming frame in frames)
        frame.buildDuration.inMicroseconds / 1000,
    ]..sort();
    final List<double> rasterMs = <double>[
      for (final FrameTiming frame in frames)
        frame.rasterDuration.inMicroseconds / 1000,
    ]..sort();
    double percentile(List<double> values, double value) => values.isEmpty
        ? 0
        : values[(values.length * value).floor().clamp(0, values.length - 1)];
    final int imageDelta =
        (PaintingBinding.instance.imageCache.currentSizeBytes -
            _windowImageBytes) ~/
        (1 << 20);
    final int counterDelta = _windowCounter.isEmpty
        ? 0
        : ((_totals[_windowCounter] ?? 0) - _windowCounterStart).clamp(
            0,
            1 << 30,
          );
    final String line = <String>[
      for (final MapEntry<String, Object?> entry in _windowData.entries)
        '${entry.key}=${entry.value}',
      if (ticks.isNotEmpty) 'frames=${ticks.length}',
      if (ticks.length > 1)
        'span=${((ticks.last - ticks.first) / 1000).toStringAsFixed(0)}ms',
      if (gaps.isNotEmpty) 'gap50=${percentile(gaps, .5).toStringAsFixed(1)}',
      if (gaps.isNotEmpty) 'gap95=${percentile(gaps, .95).toStringAsFixed(1)}',
      if (gaps.isNotEmpty) 'gapMax=${gaps.last.toStringAsFixed(1)}',
      if (gaps.isNotEmpty)
        'jank=${gaps.where((double value) => value > 16.7).length}',
      if (_windowCounter.isNotEmpty) '$_windowCounter=$counterDelta',
      'timings=${frames.length}',
      if (totalMs.isNotEmpty)
        'p95=${percentile(totalMs, .95).toStringAsFixed(1)}',
      if (totalMs.isNotEmpty) 'max=${totalMs.last.toStringAsFixed(1)}',
      if (buildMs.isNotEmpty)
        'build95=${percentile(buildMs, .95).toStringAsFixed(1)}',
      if (rasterMs.isNotEmpty)
        'raster95=${percentile(rasterMs, .95).toStringAsFixed(1)}',
      'wall=${_windowWatch.elapsedMilliseconds}ms',
      'imgMB=$imageDelta',
    ].join(' ');
    final String text = '[lite.perf] $_windowName.summary $line';
    debugPrint(text);
    developer.log(text, name: 'rhine.lite.perf');
  }

  static void report() {
    if (!enabled || !_installed || _timer?.isActive != true) return;
    final List<FrameTiming> frames = _frames;
    final List<double> totalMs = <double>[
      for (final FrameTiming frame in frames)
        frame.totalSpan.inMicroseconds / 1000,
    ];
    final List<double> buildMs = <double>[
      for (final FrameTiming frame in frames)
        frame.buildDuration.inMicroseconds / 1000,
    ];
    final List<double> rasterMs = <double>[
      for (final FrameTiming frame in frames)
        frame.rasterDuration.inMicroseconds / 1000,
    ];
    totalMs.sort();
    buildMs.sort();
    rasterMs.sort();
    double percentile(List<double> values, double value) {
      if (values.isEmpty) return 0;
      return values[(values.length * value).floor().clamp(
        0,
        values.length - 1,
      )];
    }

    final int jank = totalMs.where((double value) => value > 16.7).length;
    final ImageCache cache = PaintingBinding.instance.imageCache;
    final String durations = _durations.entries
        .map((entry) {
          final List<int> values = entry.value;
          if (values.isEmpty) return '${entry.key}=0';
          final int max = values.reduce((int a, int b) => a > b ? a : b);
          final int count = _durationCounts[entry.key] ?? values.length;
          return '${entry.key}=${max ~/ 1000}ms/$count';
        })
        .join(',');
    final String line =
        '[lite.perf] summary frames=${frames.length} '
        'jank=$jank p50=${percentile(totalMs, .5).toStringAsFixed(1)} '
        'p95=${percentile(totalMs, .95).toStringAsFixed(1)} '
        'build50=${percentile(buildMs, .5).toStringAsFixed(1)} '
        'build95=${percentile(buildMs, .95).toStringAsFixed(1)} '
        'raster50=${percentile(rasterMs, .5).toStringAsFixed(1)} '
        'raster95=${percentile(rasterMs, .95).toStringAsFixed(1)} '
        'imageCache=${cache.currentSizeBytes ~/ (1 << 20)}MB/'
        '${cache.maximumSizeBytes ~/ (1 << 20)}MB '
        'images=${cache.currentSize}/${cache.maximumSize} '
        'counters=${_counters.entries.map((entry) => '${entry.key}:${entry.value}').join(',')} '
        'duration=$durations';
    debugPrint(line);
    developer.log(line, name: 'rhine.lite.perf');
    _frames = <FrameTiming>[];
    _counters.clear();
    _durations.clear();
    _durationCounts.clear();
  }
}
