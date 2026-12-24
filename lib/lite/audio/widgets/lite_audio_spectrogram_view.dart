// [file] lite_audio_spectrogram_view.dart - 区块索引: [lite-audio-spectrogram-view]
import 'dart:async';
import 'dart:typed_data';

import 'package:flutter/material.dart';

import '../../app/lite_theme.dart';
import '../lite_audio_spectrogram.dart';

// [lite-audio-spectrogram-view] LiteAudioSpectrogramPanel
class LiteAudioSpectrogramPanel extends StatefulWidget {
  const LiteAudioSpectrogramPanel({
    required this.port,
    this.pollInterval = const Duration(milliseconds: 50),
    super.key,
  });

  final LiteAudioSpectrogramPort? port;
  final Duration pollInterval;

  @override
  State<LiteAudioSpectrogramPanel> createState() =>
      _LiteAudioSpectrogramPanelState();
}

class _LiteAudioSpectrogramPanelState extends State<LiteAudioSpectrogramPanel>
    with WidgetsBindingObserver {
  final LiteAudioSpectrogramHistory _raw = LiteAudioSpectrogramHistory();
  final LiteAudioSpectrogramHistory _output = LiteAudioSpectrogramHistory();
  Timer? _timer;
  bool _captureStarted = false;
  bool _polling = false;
  bool _tickerEnabled = true;
  bool _appActive = true;
  bool _unavailable = false;
  int _outputSampleRate = 0;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    unawaited(_resumeCapture());
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final bool enabled = TickerMode.valuesOf(context).enabled;
    if (enabled == _tickerEnabled) return;
    _tickerEnabled = enabled;
    if (enabled) {
      unawaited(_resumeCapture());
    } else {
      _pauseCapture();
    }
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    final bool active = state == AppLifecycleState.resumed;
    if (active == _appActive) return;
    _appActive = active;
    if (active) {
      unawaited(_resumeCapture());
    } else {
      _pauseCapture();
    }
  }

  Future<void> _resumeCapture() async {
    final LiteAudioSpectrogramPort? port = widget.port;
    if (port == null || _captureStarted || !_tickerEnabled || !_appActive) {
      return;
    }
    _captureStarted = true;
    final bool active = await port.setActive(active: true);
    if (!mounted) return;
    if (!active) {
      _captureStarted = false;
      setState(() => _unavailable = true);
      return;
    }
    _unavailable = false;
    _timer ??= Timer.periodic(widget.pollInterval, (_) {
      unawaited(_poll());
    });
  }

  void _pauseCapture() {
    _timer?.cancel();
    _timer = null;
    if (!_captureStarted) return;
    _captureStarted = false;
    unawaited(widget.port?.setActive(active: false));
    _raw.clear();
    _output.clear();
  }

  Future<void> _poll() async {
    final LiteAudioSpectrogramPort? port = widget.port;
    if (port == null || !_captureStarted || _polling) return;
    _polling = true;
    try {
      final LiteAudioSpectrogramFrame? frame = await port.nextFrame();
      if (!mounted || frame == null) return;
      bool changed = false;
      final Uint8List? raw = frame.rawColumn;
      if (raw != null) changed = _raw.add(raw) || changed;
      final Uint8List? output = frame.outputColumn;
      if (output != null) changed = _output.add(output) || changed;
      if (!changed) return;
      setState(() {
        _unavailable = false;
        _outputSampleRate = frame.outputSampleRate;
      });
    } on Object {
      // A missing/busy output must not affect playback; polling simply resumes
      // on the next timer tick.
    } finally {
      _polling = false;
    }
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _timer?.cancel();
    _timer = null;
    if (_captureStarted) {
      _captureStarted = false;
      unawaited(widget.port?.setActive(active: false));
    }
    super.dispose();
  }

  String get _status {
    if (widget.port == null) return '频谱通道未配置';
    if (_unavailable) return '频谱通道不可用';
    if (_raw.isEmpty && _output.isEmpty) return '等待 PCM 音频';
    final String rate = _outputSampleRate >= 1000
        ? '${(_outputSampleRate / 1000).toStringAsFixed(_outputSampleRate % 1000 == 0 ? 0 : 1)} kHz'
        : '';
    return rate.isEmpty ? 'LIVE' : 'LIVE · $rate';
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Padding(
      padding: const EdgeInsets.only(top: 12),
      child: Semantics(
        label: '原始流与最终输出前实时频谱图',
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: <Widget>[
            Row(
              children: <Widget>[
                Container(width: 3, height: 11, color: LitePalette.amber),
                const SizedBox(width: 8),
                Text(
                  '实时频谱',
                  style: TextStyle(
                    color: palette.ink,
                    fontSize: 11,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const Spacer(),
                Text(
                  _status,
                  style: TextStyle(color: palette.muted, fontSize: 8),
                ),
              ],
            ),
            const SizedBox(height: 8),
            Row(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: <Widget>[
                Expanded(
                  child: _SpectrogramLane(
                    key: const ValueKey<String>('lite-audio-spectrogram-raw'),
                    title: '原始流',
                    caption: 'RAW',
                    history: _raw,
                    palette: palette,
                  ),
                ),
                const SizedBox(width: 10),
                Expanded(
                  child: _SpectrogramLane(
                    key: const ValueKey<String>(
                      'lite-audio-spectrogram-output',
                    ),
                    title: '最终输出前',
                    caption: 'PRE-OUT',
                    history: _output,
                    palette: palette,
                  ),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }
}

class _SpectrogramLane extends StatelessWidget {
  const _SpectrogramLane({
    required this.title,
    required this.caption,
    required this.history,
    required this.palette,
    super.key,
  });

  static const double _plotHeight = 112;

  final String title;
  final String caption;
  final LiteAudioSpectrogramHistory history;
  final LitePalette palette;

  @override
  Widget build(BuildContext context) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        Row(
          children: <Widget>[
            Text(
              title,
              style: TextStyle(
                color: palette.ink,
                fontSize: 10,
                fontWeight: FontWeight.w600,
              ),
            ),
            const Spacer(),
            Text(
              caption,
              style: TextStyle(
                color: palette.muted,
                fontSize: 7,
                letterSpacing: .6,
              ),
            ),
          ],
        ),
        const SizedBox(height: 4),
        ClipRect(
          child: SizedBox(
            height: _plotHeight,
            child: Stack(
              fit: StackFit.expand,
              children: <Widget>[
                RepaintBoundary(
                  child: CustomPaint(
                    painter: _SpectrogramPainter(
                      history: history,
                      revision: history.revision,
                      palette: palette,
                    ),
                  ),
                ),
                if (history.isEmpty)
                  Center(
                    child: Text(
                      '等待播放',
                      style: TextStyle(color: palette.muted, fontSize: 9),
                    ),
                  ),
                const Positioned(top: 2, right: 3, child: _AxisLabel('24k')),
                const Positioned(
                  top: _plotHeight / 3 - 5,
                  right: 3,
                  child: _AxisLabel('16k'),
                ),
                const Positioned(bottom: 2, right: 3, child: _AxisLabel('0')),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

class _AxisLabel extends StatelessWidget {
  const _AxisLabel(this.text);

  final String text;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return IgnorePointer(
      child: DecoratedBox(
        decoration: BoxDecoration(color: palette.paper.withValues(alpha: .68)),
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 1.5, vertical: .5),
          child: Text(
            text,
            style: TextStyle(
              color: palette.muted,
              fontSize: 7,
              fontWeight: FontWeight.w600,
            ),
          ),
        ),
      ),
    );
  }
}

class _SpectrogramPainter extends CustomPainter {
  const _SpectrogramPainter({
    required this.history,
    required this.revision,
    required this.palette,
  });

  final LiteAudioSpectrogramHistory history;
  final int revision;
  final LitePalette palette;

  @override
  void paint(Canvas canvas, Size size) {
    final Rect bounds = Offset.zero & size;
    canvas.drawRect(bounds, Paint()..color = palette.paper);
    if (size.isEmpty) return;
    final int columns = history.columns;
    final int bins = history.bins;
    final double cellWidth = size.width / columns;
    final double cellHeight = size.height / bins;
    final Paint cellPaint = Paint();
    final List<Color> heat = List<Color>.generate(
      256,
      (int value) => _heatColor(value / 255),
      growable: false,
    );
    for (int x = 0; x < columns; x++) {
      final int age = columns - 1 - x;
      if (age >= history.length) continue;
      for (int bin = 0; bin < bins; bin++) {
        final int value = history.valueAtAge(age, bin);
        if (value < 3) continue;
        cellPaint.color = heat[value];
        canvas.drawRect(
          Rect.fromLTWH(
            x * cellWidth,
            size.height - (bin + 1) * cellHeight,
            cellWidth + .45,
            cellHeight + .45,
          ),
          cellPaint,
        );
      }
    }
    final Paint guide = Paint()
      ..color = palette.line.withValues(alpha: .55)
      ..strokeWidth = .55;
    for (final double frequency in const <double>[8000, 16000]) {
      final double y = size.height * (1 - frequency / 24000);
      canvas.drawLine(Offset(0, y), Offset(size.width, y), guide);
    }
    canvas.drawRect(
      bounds.deflate(.3),
      Paint()
        ..style = PaintingStyle.stroke
        ..strokeWidth = .6
        ..color = palette.line.withValues(alpha: .9),
    );
  }

  Color _heatColor(double intensity) {
    final double t = intensity.clamp(0, 1);
    if (t < .5) {
      return Color.lerp(palette.paper, LitePalette.amber, (t * 2).clamp(0, 1))!;
    }
    return Color.lerp(
      LitePalette.amber,
      palette.ink,
      ((t - .5) * 2).clamp(0, 1),
    )!;
  }

  @override
  bool shouldRepaint(_SpectrogramPainter oldDelegate) =>
      oldDelegate.revision != revision ||
      oldDelegate.palette.paper != palette.paper ||
      oldDelegate.palette.ink != palette.ink ||
      oldDelegate.palette.line != palette.line ||
      oldDelegate.palette.muted != palette.muted;
}
