// [file] ncm_cli_bridge.dart - 区块索引: [ncm-cli-bridge]
/// [NcmCliPort] 的真实实现：复用现有 `PluginBridgeClient`（`/native/ncm/<op>`）。
///
/// 这里不解析业务语义，只把回复值交给 [NcmCliParser]；凭证字段仅作为方法
/// 参数透传，不写日志、不落工作区。
library;

import '../provider/plugin_bridge.dart';
import 'ncm_cli_models.dart';
import 'ncm_cli_parser.dart';
import 'ncm_cli_port.dart';

// [ncm-cli-bridge] PluginBridgeNcmCliPort
class PluginBridgeNcmCliPort implements NcmCliPort {
  PluginBridgeNcmCliPort({PluginBridgeClient? bridge})
      : _bridge = bridge ?? PluginBridgeClient();

  final PluginBridgeClient _bridge;

  @override
  Future<NcmCliStatus> status() async {
    return NcmCliParser.parseStatus(_value(await _call('status')));
  }

  @override
  Future<void> configure({
    required String appId,
    required String privateKey,
  }) async {
    if (appId.trim().isEmpty || privateKey.trim().isEmpty) {
      throw const NcmCliException('appId 和 privateKey 都不能为空');
    }
    await _call('configure', <Object?>[appId.trim(), privateKey.trim()]);
  }

  @override
  Future<NcmLoginTicket> beginLogin() async {
    final Map<String, Object?> value = _value(await _call('loginBegin'));
    return NcmLoginTicket(
      token: '${value['token'] ?? ''}',
      qrText: '${value['qrText'] ?? ''}',
    );
  }

  @override
  Future<NcmLoginPoll> pollLogin(String token) async {
    final Map<String, Object?> value = _value(await _call('loginPoll', <Object?>[token]));
    return NcmLoginPoll(
      status: '${value['status'] ?? 'waiting'}',
      message: '${value['message'] ?? ''}',
      accountId: '${value['accountId'] ?? ''}',
      nickname: '${value['nickname'] ?? ''}',
    );
  }

  @override
  Future<void> cancelLogin() async {
    await _call('loginCancel');
  }

  @override
  Future<void> logout() async {
    await _call('logout');
  }

  @override
  Future<NcmPlaybackSource> playback(String encryptedId, {String quality = ''}) async {
    final Map<String, Object?> value =
        _value(await _call('playback', <Object?>[encryptedId, quality]));
    return NcmPlaybackSource(
      url: '${value['url'] ?? ''}',
      title: '${value['title'] ?? ''}',
      cover: '${value['cover'] ?? ''}',
    );
  }

  @override
  Future<void> reportPlaybackState(NcmPlaybackState state) async {
    await _call('playbackState', <Object?>[
      <String, Object?>{
        'isPlaying': state.isPlaying,
        'isPaused': state.isPaused,
        'timePosMs': state.timePosMs,
        'durationMs': state.durationMs,
        'title': state.title,
        'encryptedId': state.encryptedId,
      },
    ]);
  }

  @override
  Future<String> console(String command) async {
    if (command.trim().isEmpty) {
      throw const NcmCliException('命令不能为空');
    }
    return '${_value(await _call('console', <Object?>[command.trim()]))['text'] ?? ''}';
  }

  Future<PluginBridgeReply> _call(String operation, [List<Object?> args = const <Object?>[]]) async {
    final PluginBridgeReply reply = await _bridge.request('ncm', operation, args);
    if (!reply.ok) {
      throw NcmCliException(reply.error);
    }
    return reply;
  }

  Map<String, Object?> _value(PluginBridgeReply reply) => reply.map;
}
