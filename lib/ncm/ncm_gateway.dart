// [file] ncm_gateway.dart - 区块索引: [ncm-gateway]
/// ncm 的 [ProviderGateway] 兼容层。
///
/// 首期只接**登录/账号/控制台**；ncm-cli daemon 的播放 URL 还没接到
/// [BasicAudioPort]，所以 capabilities 里 playback/search/detail 都关着，
/// 网关对这些操作诚实抛错，绝不伪造数据。
library;

import '../provider/provider_descriptor.dart';
import '../provider/provider_gateway.dart';
import 'ncm_cli_models.dart';
import 'ncm_cli_port.dart';

// [ncm-gateway] NcmCompatGateway
class NcmCompatGateway implements ProviderGateway {
  const NcmCompatGateway({required this.descriptor, required this.port});

  final ProviderDescriptor descriptor;
  final NcmCliPort port;

  @override
  String get providerId => descriptor.id;

  @override
  bool capability(String key, {bool fallback = true}) =>
      descriptor.capability(key, fallback: fallback);

  @override
  bool operation(String key, {bool fallback = false}) =>
      descriptor.operation(key, fallback: fallback);

  @override
  List<ProviderLoginMethod> get loginMethods => <ProviderLoginMethod>[
        for (final Map<String, Object?> method in descriptor.loginMethods)
          ProviderLoginMethod.parse(method, fallbackCooldownMs: descriptor.loginPollIntervalMs),
      ];

  @override
  Future<ProviderAccount> account() async {
    final NcmCliStatus status = await port.status();
    return ProviderAccount(id: status.accountId, nickname: status.nickname);
  }

  @override
  Future<ProviderLoginSession> beginLogin(String method) async {
    if (method.isEmpty || !loginMethods.any((ProviderLoginMethod item) => item.id == method)) {
      throw const ProviderUnavailableError('ncm 未声明该登录方式');
    }
    final NcmLoginTicket ticket = await port.beginLogin();
    return ProviderLoginSession(
      token: ticket.token,
      qrText: ticket.qrText,
      pollIntervalMs: descriptor.loginPollIntervalMs,
    );
  }

  @override
  Future<ProviderLoginPoll> pollLogin(String token) async {
    final NcmLoginPoll poll = await port.pollLogin(token);
    return ProviderLoginPoll(
      status: poll.status,
      message: poll.message,
      accountId: poll.accountId,
      nickname: poll.nickname,
    );
  }

  @override
  Future<void> cancelLogin() => port.cancelLogin();

  @override
  Future<void> logout() => port.logout();

  @override
  Future<List<Map<String, Object?>>> search({
    required String query,
    required ProviderSearchKind kind,
    required int start,
  }) {
    throw const ProviderUnavailableError('ncm 检索链路尚未接入');
  }

  @override
  Future<String> playback({
    required String trackId,
    String quality = '',
    bool alternative = false,
  }) async {
    final NcmPlaybackSource source = await port.playback(trackId, quality: quality);
    if (source.url.isEmpty) {
      throw const ProviderUnavailableError('ncm 未返回可用音源');
    }
    return source.url;
  }

  @override
  Future<ProviderCommentPage> comments({
    required String trackId,
    required ProviderCommentSort sort,
    required int page,
    String cursor = '',
  }) {
    throw const ProviderUnavailableError('ncm 评论链路尚未接入');
  }

  @override
  Future<ProviderRepliesPage> replies({required String commentId, required int page}) {
    throw const ProviderUnavailableError('ncm 评论链路尚未接入');
  }

  @override
  Future<List<ProviderMvVersion>> mvVersions({required String trackId}) {
    throw const ProviderUnavailableError('ncm MV 链路尚未接入');
  }

  @override
  Future<ProviderMvTrack> mv({required String trackId, required String versionId}) {
    throw const ProviderUnavailableError('ncm MV 链路尚未接入');
  }

  @override
  Future<Map<String, Object?>> discover({
    required String tab,
    int start = 0,
    String category = '',
    String area = '',
  }) {
    throw const ProviderUnavailableError('ncm 发现页尚未接入');
  }

  @override
  Future<List<String>> discoverCategories() {
    throw const ProviderUnavailableError('ncm 发现页分类尚未接入');
  }

  @override
  Future<Map<String, Object?>> lyricsByTrack(Map<String, Object?> track) {
    throw const ProviderUnavailableError('ncm 歌词链路尚未接入');
  }

  @override
  Future<Map<String, Object?>> playbackReport(Map<String, Object?> payload) {
    throw const ProviderUnavailableError('ncm 播放上报尚未接入');
  }

  @override
  Future<List<String>> likedTrackIds({String uid = ''}) {
    throw const ProviderUnavailableError('ncm 收藏链路尚未接入');
  }

  @override
  Future<List<Map<String, Object?>>> userPlaylists({String uid = ''}) {
    throw const ProviderUnavailableError('ncm 歌单链路尚未接入');
  }

  @override
  Future<List<Map<String, Object?>>> likedAlbums({
    String uid = '',
    int offset = 0,
    int limit = 60,
  }) {
    throw const ProviderUnavailableError('ncm 收藏链路尚未接入');
  }

  @override
  Future<List<String>> likedState(List<String> trackIds) {
    throw const ProviderUnavailableError('ncm 收藏链路尚未接入');
  }

  @override
  Future<bool> setTrackLiked({required String trackId, required bool liked}) {
    throw const ProviderUnavailableError('ncm 收藏链路尚未接入');
  }

  @override
  Future<List<Map<String, Object?>>> songsByIds(List<String> ids) {
    throw const ProviderUnavailableError('ncm 曲目检索尚未接入');
  }

  @override
  Future<Map<String, Object?>> mutate(String route, Map<String, Object?> values) {
    throw const ProviderUnavailableError('ncm 写操作尚未接入');
  }

  @override
  Future<List<Map<String, Object?>>> detailSongs(Map<String, Object?> item) {
    throw const ProviderUnavailableError('ncm 目录详情尚未接入');
  }

  @override
  Future<Map<String, Object?>> wiki({required String trackId}) {
    throw const ProviderUnavailableError('ncm 歌曲百科尚未接入');
  }

  @override
  Future<Map<String, Object?>> albumInfo({required String albumId}) {
    throw const ProviderUnavailableError('ncm 专辑信息尚未接入');
  }

  @override
  Future<void> sendLoginCode(String phone, String method) {
    throw const ProviderUnavailableError('ncm 不支持短信登录');
  }

  @override
  Future<void> submitLoginCode(String phone, String code, String method) {
    throw const ProviderUnavailableError('ncm 不支持短信登录');
  }
}
