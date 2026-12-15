import 'package:flutter_test/flutter_test.dart';
import 'package:rhine_music_database/ncm/ncm_cli_models.dart';
import 'package:rhine_music_database/ncm/ncm_cli_parser.dart';

void main() {
  test('parses ncm-cli login output without exposing the raw link', () {
    const String output = '请使用网易云音乐 App 扫码登录：\n'
        '\n'
        '或点击链接打开： https://163cn.tv/example\n'
        '等待扫码中 ...（最长等待 5 分钟）\n'
        '{\n'
        '  "success": true,\n'
        '  "status": "success",\n'
        '  "message": "登录成功，欢迎 示例用户！ ",\n'
        '  "nickname": "示例用户"\n'
        '}';
    final NcmLoginOutput parsed = NcmCliParser.parseLoginOutput(output);
    expect(parsed.qrText, 'https://163cn.tv/example');
    expect(parsed.confirmed, isTrue);
    expect(parsed.nickname, '示例用户');
  });

  test('parses daemon state seconds into milliseconds', () {
    final NcmPlaybackState state = NcmCliParser.parseDaemonState(<String, Object?>{
      'state': <String, Object?>{
        'isPlaying': true,
        'isPaused': false,
        'timePos': 1.5,
        'duration': 229,
        'title': '示例曲目',
        'encryptedId': 'EXAMPLE0F2FE521567E08683ECCCF0143',
      },
    });
    expect(state.isPlaying, isTrue);
    expect(state.isPaused, isFalse);
    expect(state.timePosMs, 1500);
    expect(state.durationMs, 229000);
    expect(state.title, '示例曲目');
  });

  test('parses controller queue reply with currentIndex', () {
    final List<NcmQueueItem> queue = NcmCliParser.parseQueue(<String, Object?>{
      'queue': <String, Object?>{
        'items': <Object?>[
          <String, Object?>{
            'encryptedId': 'ID1',
            'title': '曲目一',
            'duration': 10,
          },
          <String, Object?>{
            'encryptedId': 'ID2',
            'title': '曲目二',
            'duration': 20,
          },
        ],
        'currentIndex': 1,
      },
    });
    expect(queue, hasLength(2));
    expect(queue[0].current, isFalse);
    expect(queue[1].current, isTrue);
    expect(queue[1].durationMs, 20000);
  });

  test('parses runtime status', () {
    final NcmCliStatus status = NcmCliParser.parseStatus(<String, Object?>{
      'version': '0.1.7',
      'runtimeReady': true,
      'configured': true,
      'loggedIn': true,
      'nickname': '示例用户',
      'accountId': '123',
    });
    expect(status.version, '0.1.7');
    expect(status.readyForLogin, isTrue);
    expect(status.loggedIn, isTrue);
  });
}
