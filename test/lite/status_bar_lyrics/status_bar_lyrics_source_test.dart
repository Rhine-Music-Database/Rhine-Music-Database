import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/basic/basic_models.dart';
import 'package:rhine_music_database/lite/status_bar_lyrics/status_bar_lyrics_source.dart';

void main() {
  const SirenSong song = SirenSong(
    id: 'track-1',
    title: 'Track',
    artist: 'Artist',
    album: 'Album',
    albumId: 'album-1',
    cover: '',
    sourceUrl: '',
    lyricUrl: '',
    durationMs: 180000,
  );

  test('uses the active lyric line and its translation', () {
    final StatusBarLyricsDisplayLine line = statusBarLyricsDisplayLine(
      const BasicViewState(
        playingTrack: song,
        lyricIndex: 1,
        lyrics: <BasicLyricLine>[
          BasicLyricLine(startMs: 0, text: '第一行'),
          BasicLyricLine(
            startMs: 1000,
            text: ' 第二行 ',
            translation: ' second line ',
          ),
        ],
      ),
    );
    expect(line.primary, '第二行');
    expect(line.translation, 'second line');
  });

  test('uses the first line before the first timestamp', () {
    final StatusBarLyricsDisplayLine line = statusBarLyricsDisplayLine(
      const BasicViewState(
        playingTrack: song,
        lyricIndex: -1,
        lyrics: <BasicLyricLine>[
          BasicLyricLine(startMs: 2500, text: '预备行', translation: 'intro'),
        ],
      ),
    );
    expect(line.primary, '预备行');
    expect(line.translation, 'intro');
  });

  test('does not leak previewed or non-playing lyrics into the overlay', () {
    expect(
      statusBarLyricsDisplayLine(
        const BasicViewState(
          playingTrack: song,
          lyricsPreviewId: 'preview-other',
          lyrics: <BasicLyricLine>[
            BasicLyricLine(startMs: 0, text: '别的歌'),
          ],
        ),
      ),
      same(StatusBarLyricsDisplayLine.empty),
    );
    expect(
      statusBarLyricsDisplayLine(
        const BasicViewState(
          lyrics: <BasicLyricLine>[
            BasicLyricLine(startMs: 0, text: '未播放'),
          ],
        ),
      ),
      same(StatusBarLyricsDisplayLine.empty),
    );
  });

  test('signature changes when translation changes for the same primary line', () {
    const StatusBarLyricsDisplayLine first = StatusBarLyricsDisplayLine(
      primary: 'same',
      translation: '',
    );
    const StatusBarLyricsDisplayLine translated = StatusBarLyricsDisplayLine(
      primary: 'same',
      translation: '译文',
    );
    expect(first.signature, isNot(translated.signature));
  });
}
