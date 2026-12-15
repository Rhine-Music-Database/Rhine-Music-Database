import 'package:rhine_music_database/ncm/ncm_cli_models.dart';
import 'package:rhine_music_database/ncm/ncm_cli_port.dart';

/// 测试替身：记录调用序列，不触网、不落盘、不携带真实凭证。
class FakeNcmPort implements NcmCliPort {
  FakeNcmPort({this.consoleHandler});

  NcmCliStatus current = const NcmCliStatus(version: '0.1.7', runtimeReady: true);
  String lastToken = '';
  NcmLoginTicket ticket = const NcmLoginTicket(token: 't1', qrText: 'https://163cn.tv/example');
  NcmLoginPoll poll = const NcmLoginPoll(status: 'waiting');
  String Function(String command)? consoleHandler;
  Object? configureError;
  NcmCliStatus? configureResult;
  final List<String> configureCalls = <String>[];
  final List<String> canceled = <String>[];
  final List<String> consoleCalls = <String>[];
  final List<NcmPlaybackState> playbackStates = <NcmPlaybackState>[];
  int beginLoginCalls = 0;
  int cancelLoginCalls = 0;
  int logoutCalls = 0;
  int pollLoginCalls = 0;

  @override
  Future<NcmCliStatus> status() async => current;

  @override
  Future<void> configure({required String appId, required String privateKey}) async {
    configureCalls.add('$appId:$privateKey');
    if (configureError != null) {
      throw configureError!;
    }
    current = configureResult ??
        const NcmCliStatus(version: '0.1.7', runtimeReady: true, configured: true);
  }

  @override
  Future<NcmLoginTicket> beginLogin() async {
    beginLoginCalls += 1;
    lastToken = ticket.token;
    return ticket;
  }

  @override
  Future<NcmLoginPoll> pollLogin(String token) async {
    pollLoginCalls += 1;
    return poll;
  }

  @override
  Future<void> cancelLogin() async {
    canceled.add(lastToken);
    cancelLoginCalls += 1;
  }

  @override
  Future<void> logout() async {
    logoutCalls += 1;
    current = const NcmCliStatus(version: '0.1.7', runtimeReady: true, configured: true);
  }

  @override
  Future<NcmPlaybackSource> playback(String encryptedId, {String quality = ''}) async =>
      const NcmPlaybackSource(url: 'https://example.invalid/audio.mp3');

  @override
  Future<void> reportPlaybackState(NcmPlaybackState state) async {
    playbackStates.add(state);
  }

  @override
  Future<String> console(String command) async {
    consoleCalls.add(command);
    return consoleHandler?.call(command) ?? '{"ok":true}';
  }
}
