import '../../basic/basic_models.dart';

/// 状态栏浮窗当前应显示的一行歌词（原文 + 可选翻译）。
class StatusBarLyricsDisplayLine {
  const StatusBarLyricsDisplayLine({
    required this.primary,
    required this.translation,
    required this.playing,
  });

  static const StatusBarLyricsDisplayLine empty = StatusBarLyricsDisplayLine(
    primary: '',
    translation: '',
    playing: false,
  );

  final String primary;
  final String translation;
  final bool playing;

  String get signature => '$primary\u0000$translation\u0000${playing ? 1 : 0}';
}

StatusBarLyricsDisplayLine statusBarLyricsDisplayLine(BasicViewState state) {
  final bool playing = state.playing;
  if (state.lyricsPreviewId.isNotEmpty ||
      state.playingTrack == null ||
      state.lyrics.isEmpty) {
    return playing
        ? const StatusBarLyricsDisplayLine(
            primary: '',
            translation: '',
            playing: true,
          )
        : StatusBarLyricsDisplayLine.empty;
  }
  final int index =
      state.lyricIndex >= 0 && state.lyricIndex < state.lyrics.length
      ? state.lyricIndex
      : 0;
  final BasicLyricLine line = state.lyrics[index];
  return StatusBarLyricsDisplayLine(
    primary: line.text.trim(),
    translation: line.translation.trim(),
    playing: playing,
  );
}
