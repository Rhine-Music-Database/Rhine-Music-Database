import '../../basic/basic_models.dart';

/// 状态栏浮窗当前应显示的一行歌词（原文 + 可选翻译）。
class StatusBarLyricsDisplayLine {
  const StatusBarLyricsDisplayLine({
    required this.primary,
    required this.translation,
  });

  static const StatusBarLyricsDisplayLine empty = StatusBarLyricsDisplayLine(
    primary: '',
    translation: '',
  );

  final String primary;
  final String translation;

  String get signature => '$primary\u0000$translation';
}

StatusBarLyricsDisplayLine statusBarLyricsDisplayLine(BasicViewState state) {
  if (
    state.lyricsPreviewId.isNotEmpty ||
    state.playingTrack == null ||
    state.lyrics.isEmpty
  ) {
    return StatusBarLyricsDisplayLine.empty;
  }
  final int index = state.lyricIndex >= 0 && state.lyricIndex < state.lyrics.length
      ? state.lyricIndex
      : 0;
  final BasicLyricLine line = state.lyrics[index];
  return StatusBarLyricsDisplayLine(
    primary: line.text.trim(),
    translation: line.translation.trim(),
  );
}
