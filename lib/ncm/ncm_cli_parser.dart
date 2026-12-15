// [file] ncm_cli_parser.dart - 区块索引: [ncm-cli-parser]
/// ncm-cli 输出的归一化解析。
///
/// 这里只做**形状转换**，不做任何网络/进程 IO；桌面验证（fake mpv 抓包）产出的
/// 形状以 `MusicBridge/ncm/ncm-cli-protocol.md` 为准。任何真实凭证/签名 URL
/// 都不该进入测试夹具：二维码短链只取一条示例占位。
library;

import 'ncm_cli_models.dart';

// [ncm-cli-parser] NcmLoginOutput
/// `ncm-cli login` 的一段终端输出解析结果。
class NcmLoginOutput {
  const NcmLoginOutput({this.qrText = '', this.nickname = '', this.confirmed = false});

  /// 抓到的二维码短链；没有就空串。
  final String qrText;

  /// 登录成功后的昵称（出现"欢迎"文案时提取）。
  final String nickname;

  /// 是否解析到成功 JSON（`{"success":true,"status":"success",...}`）。
  final bool confirmed;
}

// [ncm-cli-parser] NcmCliParser
class NcmCliParser {
  const NcmCliParser._();

  /// 从 `ncm-cli login` 的终端输出提取二维码与成功态。
  ///
  /// 输出里会出现「请使用网易云音乐 App 扫码登录：」、一个短链行与成功 JSON；
  /// 我们只取短链文本，不展示任何原始链接。
  static NcmLoginOutput parseLoginOutput(String output) {
    final RegExp qrPattern = RegExp(r'https://163cn\.tv/[A-Za-z0-9]+');
    final RegExp nicknamePattern = RegExp(r'"nickname"\s*:\s*"([^"]+)"');
    final RegExp successPattern = RegExp(r'"status"\s*:\s*"success"');
    final RegExpMatch? qrMatch = qrPattern.firstMatch(output);
    return NcmLoginOutput(
      qrText: qrMatch?.group(0) ?? '',
      nickname: nicknamePattern.firstMatch(output)?.group(1) ?? '',
      confirmed: successPattern.hasMatch(output),
    );
  }

  /// `{"command":"getState"}` 的 daemon 回复 → [NcmPlaybackState]。
  static NcmPlaybackState parseDaemonState(Object? raw) {
    final Map<String, Object?> map = _map(raw);
    final Map<String, Object?> state = _map(map['state']);
    return NcmPlaybackState(
      isPlaying: state['isPlaying'] == true,
      isPaused: state['isPaused'] == true,
      timePosMs: _secondsToMs(state['timePos']),
      durationMs: _secondsToMs(state['duration']),
      title: '${state['title'] ?? ''}',
      encryptedId: '${state['encryptedId'] ?? ''}',
    );
  }

  /// `{"command":"getQueue"}` 的 controller 回复 → 队列条目。
  static List<NcmQueueItem> parseQueue(Object? raw) {
    final Map<String, Object?> map = _map(raw);
    final Object? queueRaw = map['queue'];
    if (queueRaw is! Map) return const <NcmQueueItem>[];
    final Map<String, Object?> queue = queueRaw.map(
      (Object? key, Object? value) => MapEntry<String, Object?>('$key', value),
    );
    final int currentIndex = (queue['currentIndex'] as num?)?.toInt() ?? 0;
    final List<Object?> items = (queue['items'] as List?) ?? const <Object?>[];
    return <NcmQueueItem>[
      for (int i = 0; i < items.length; i += 1)
        if (items[i] is Map)
          NcmQueueItem(
            encryptedId: '${(items[i] as Map)['encryptedId'] ?? ''}',
            title: '${(items[i] as Map)['title'] ?? ''}',
            durationMs: _secondsToMs((items[i] as Map)['duration']),
            current: i == currentIndex,
          ),
    ];
  }

  /// 运行时 `status` → [NcmCliStatus]。
  static NcmCliStatus parseStatus(Object? raw) {
    final Map<String, Object?> map = _map(raw);
    return NcmCliStatus(
      version: '${map['version'] ?? ''}',
      runtimeReady: map['runtimeReady'] == true,
      configured: map['configured'] == true,
      loggedIn: map['loggedIn'] == true,
      nickname: '${map['nickname'] ?? ''}',
      accountId: '${map['accountId'] ?? ''}',
      error: '${map['error'] ?? ''}',
    );
  }

  static Map<String, Object?> _map(Object? value) {
    if (value is Map<String, Object?>) return value;
    if (value is Map) {
      return value.map((Object? key, Object? item) => MapEntry<String, Object?>('$key', item));
    }
    return const <String, Object?>{};
  }

  static int _secondsToMs(Object? value) {
    final num? seconds = value is num ? value : null;
    if (seconds == null || !seconds.isFinite) return 0;
    return (seconds * 1000).round();
  }
}
