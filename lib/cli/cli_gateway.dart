// [file] cli_gateway.dart - 区块索引: [cli-gateway]
/// 通用 CLI 终端平台的 [ProviderGateway] 兼容桥接层。
///
/// CLI 平台为 Android 本地 OpenClaw 或类似程序提供 MCP 能力桥与终端环境。
/// 它不提供音乐搜索、播放或图形化账号登录；所有未实现路径诚实抛错，不伪造数据。
library;

import '../provider/provider_descriptor.dart';
import '../provider/provider_gateway.dart';

const String kCliTerminalOnlyMessage =
    'CLI 平台仅提供 Agent 终端与 MCP 能力桥，请在终端中运行命令';

// [cli-gateway] CliCompatGateway
class CliCompatGateway implements ProviderGateway {
  const CliCompatGateway({required this.descriptor});

  final ProviderDescriptor descriptor;

  @override
  String get providerId => descriptor.id;

  @override
  bool capability(String key, {bool fallback = true}) =>
      descriptor.capability(key, fallback: fallback);

  @override
  bool operation(String key, {bool fallback = false}) =>
      descriptor.operation(key, fallback: fallback);

  @override
  List<ProviderLoginMethod> get loginMethods => const <ProviderLoginMethod>[];

  @override
  Future<ProviderAccount> account() async => const ProviderAccount();

  @override
  Future<ProviderLoginSession> beginLogin(String method) {
    throw const ProviderUnavailableError('CLI 平台不支持图形化登录，请在终端中运行命令');
  }

  @override
  Future<ProviderLoginPoll> pollLogin(String token) {
    throw const ProviderUnavailableError('CLI 平台不支持图形化登录');
  }

  @override
  Future<void> cancelLogin() {
    throw const ProviderUnavailableError('CLI 平台不支持图形化登录');
  }

  @override
  Future<void> logout() {
    throw const ProviderUnavailableError('CLI 平台不支持图形化账号操作，请在终端中运行命令');
  }

  @override
  Future<List<Map<String, Object?>>> search({
    required String query,
    required ProviderSearchKind kind,
    required int start,
  }) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<String> playback({
    required String trackId,
    String quality = '',
    bool alternative = false,
  }) {
    throw const ProviderUnavailableError('CLI 平台不提供音频播放后端');
  }

  @override
  Future<ProviderCommentPage> comments({
    required String trackId,
    required ProviderCommentSort sort,
    required int page,
    String cursor = '',
  }) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<ProviderRepliesPage> replies({required String commentId, required int page}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<ProviderMvVersion>> mvVersions({required String trackId}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<ProviderMvTrack> mv({required String trackId, required String versionId}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<Map<String, Object?>> discover({
    required String tab,
    int start = 0,
    String category = '',
    String area = '',
  }) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<String>> discoverCategories() {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<Map<String, Object?>> lyricsByTrack(Map<String, Object?> track) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<Map<String, Object?>> playbackReport(Map<String, Object?> payload) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<String>> likedTrackIds({String uid = ''}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<Map<String, Object?>>> userPlaylists({String uid = ''}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<Map<String, Object?>>> likedAlbums({
    String uid = '',
    int offset = 0,
    int limit = 60,
  }) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<String>> likedState(List<String> trackIds) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<bool> setTrackLiked({required String trackId, required bool liked}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<Map<String, Object?>>> songsByIds(List<String> ids) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<Map<String, Object?>> mutate(String route, Map<String, Object?> values) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<Map<String, Object?>>> detailSongs(Map<String, Object?> item) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<Map<String, Object?>> wiki({required String trackId}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<Map<String, Object?>> albumInfo({required String albumId}) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<void> sendLoginCode(String phone, String method) {
    throw const ProviderUnavailableError('CLI 平台不支持图形化短信登录');
  }

  @override
  Future<void> submitLoginCode(String phone, String code, String method) {
    throw const ProviderUnavailableError('CLI 平台不支持图形化短信登录');
  }
}
