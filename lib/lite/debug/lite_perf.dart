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
  static final Map<String, List<int>> _durations = <String, List<int>>{};
  static final Map<String, int> _durationCounts = <String, int>{};
  static List<FrameTiming> _frames = <FrameTiming>[];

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
    _frames = <FrameTiming>[..._frames, ...timings];
    if (_frames.length > _maxSamples) {
      _frames = _frames.sublist(_frames.length - _maxSamples);
    }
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
