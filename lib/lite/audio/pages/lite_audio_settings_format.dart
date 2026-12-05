// lite_audio_settings_format.dart - 区块索引: [db] [percent] [balance] [width] [frequency]
// 音频设置各分区的共享数值格式化工具。

// [db]
String formatDb(double value) =>
    '${value >= 0 ? '+' : ''}${value.toStringAsFixed(1)} dB';

// [percent]
String formatPercent(double value) => '${(value * 100).round()}%';

// [balance]
String formatBalance(double value) {
  if (value.abs() < .01) return '中央';
  return '${value > 0 ? 'R' : 'L'} ${(value.abs() * 100).round()}%';
}

// [width]
String formatWidth(double value) {
  final int percent = (value * 100).round();
  if ((value - 1).abs() < .01) return '$percent% 中性';
  return value > 1 ? '$percent% 扩展' : '$percent% 收窄';
}

// [frequency]
String formatFrequency(num hz) {
  if (hz >= 1000) {
    final double value = hz / 1000;
    return '${value.toStringAsFixed(value >= 10 ? 0 : 1)} kHz';
  }
  return '${hz.round()} Hz';
}
