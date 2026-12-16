// [file] cli_gateway.dart - 区块索引: [cli-gateway]
/// 通用 CLI 终端平台的 [ProviderGateway] 兼容桥接层。
///
/// CLI 平台为 Android 本地 OpenClaw 或类似程序提供 MCP 能力桥与终端环境；
/// 终端内锁文件存在时，通过兼容后端向现有资料库入口提供账号与集合数据。
/// 音频地址由兼容后端拦截现有 CLI 播放器的请求取得，再交给 Lite 现有音频后端；
/// 图形化登录等不适配路径继续诚实抛错，不伪造数据。
library;

import 'cli_port.dart';
import '../provider/provider_descriptor.dart';
import '../provider/provider_gateway.dart';

const String kCliTerminalOnlyMessage =
    'CLI 平台仅提供 Agent 终端与 MCP 能力桥，请在终端中运行命令';

// [cli-gateway] CliCompatGateway
class CliCompatGateway implements ProviderGateway {
  const CliCompatGateway({required this.descriptor, this.port});

  final ProviderDescriptor descriptor;
  final CliPort? port;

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
  Future<ProviderAccount> account() async {
    if (port == null) return const ProviderAccount();
    final Map<String, Object?> value = _map(await _invoke('account'));
    return ProviderAccount(
      id: _text(value['id']),
      nickname: _text(value['nickname']),
      vipLevel: _text(value['vipLevel']).isEmpty
          ? 'unknown'
          : _text(value['vipLevel']),
    );
  }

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
  }) async {
    final Object? value = await _invoke(
      'search',
      <Object?>[query, kind.id, start],
    );
    return _listOfMaps(value);
  }

  @override
  Future<String> playback({
    required String trackId,
    String quality = '',
    bool alternative = false,
  }) async {
    final Object? value = await _invoke(
      'playback',
      <Object?>[trackId, quality, alternative],
    );
    final Map<String, Object?> payload = _map(value);
    final String url = _text(
      value is Map
          ? (value['url'] ?? value['src'] ?? value['source'])
          : value,
    ).trim();
    if (url.isEmpty) {
      final String reason = _text(
        payload['message'] ??
            payload['reason'] ??
            payload['detail'] ??
            payload['error'],
      ).trim();
      throw ProviderUnavailableError(
        'CLI 播放未返回有效地址：${reason.isNotEmpty ? reason : '后端响应缺少 url/src/source 字段'}',
      );
    }
    final Uri? parsed = Uri.tryParse(url);
    if (parsed == null ||
        (parsed.scheme != 'http' && parsed.scheme != 'https') ||
        parsed.host.isEmpty) {
      throw const ProviderUnavailableError(
        'CLI 播放未返回有效地址：后端返回的内容不是 HTTP(S) 媒体链接',
      );
    }
    return url;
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
  Future<Map<String, Object?>> lyricsByTrack(
    Map<String, Object?> track,
  ) async {
    return _map(await _invoke('lyrics', <Object?>[track]));
  }

  @override
  Future<Map<String, Object?>> playbackReport(Map<String, Object?> payload) {
    throw const ProviderUnavailableError(kCliTerminalOnlyMessage);
  }

  @override
  Future<List<String>> likedTrackIds({String uid = ''}) async {
    final Object? value = await _invoke('likedIDs', <Object?>[uid]);
    final Object? raw = value is List ? value : _map(value)['items'];
    if (raw is! List) return const <String>[];
    return <String>[
      for (final Object? item in raw)
        if (_text(item).isNotEmpty) _text(item),
    ];
  }

  @override
  Future<List<Map<String, Object?>>> userPlaylists({String uid = ''}) async {
    return _listOfMaps(await _invoke('userPlaylists', <Object?>[uid]));
  }

  @override
  Future<List<Map<String, Object?>>> likedAlbums({
    String uid = '',
    int offset = 0,
    int limit = 60,
  }) async {
    return _listOfMaps(
      await _invoke('likedAlbums', <Object?>[offset, 100]),
    );
  }

  @override
  Future<List<String>> likedState(List<String> trackIds) async {
    final Object? value = await _invoke('likedState', <Object?>[trackIds]);
    final Object? raw = value is List ? value : _map(value)['items'];
    if (raw is! List) return const <String>[];
    return <String>[
      for (final Object? item in raw)
        if (_text(item).isNotEmpty) _text(item),
    ];
  }

  @override
  Future<bool> setTrackLiked({
    required String trackId,
    required bool liked,
  }) async {
    final Map<String, Object?> value = _map(
      await _invoke(
        'mutate',
        <Object?>[
          '/like',
          <String, Object?>{'id': trackId, 'like': liked},
        ],
      ),
    );
    return value['state'] == 'subscribed' || value['liked'] == true;
  }

  @override
  Future<List<Map<String, Object?>>> songsByIds(List<String> ids) async {
    return _listOfMaps(await _invoke('songs', <Object?>[ids]));
  }

  @override
  Future<Map<String, Object?>> mutate(
    String route,
    Map<String, Object?> values,
  ) async {
    return _map(await _invoke('mutate', <Object?>[route, values]));
  }

  @override
  Future<List<Map<String, Object?>>> detailSongs(
    Map<String, Object?> item,
  ) async {
    return _listOfMaps(await _invoke('detail', <Object?>[item]));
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

  Future<Object?> _invoke(
    String operation, [
    List<Object?> args = const <Object?>[],
  ]) async {
    final CliPort? source = port;
    if (source == null) {
      throw const ProviderUnavailableError('CLI 终端环境不可用');
    }
    try {
      return await source.invokeBackend(operation, args);
    } on CliException catch (error) {
      throw ProviderUnavailableError(error.message);
    }
  }

  Map<String, Object?> _map(Object? value) {
    if (value is Map<String, Object?>) return value;
    if (value is Map) {
      return value.map(
        (Object? key, Object? item) => MapEntry<String, Object?>('$key', item),
      );
    }
    return const <String, Object?>{};
  }

  List<Map<String, Object?>> _listOfMaps(Object? value) {
    final Object? raw = value is List ? value : _map(value)['items'];
    if (raw is! List) return const <Map<String, Object?>>[];
    return <Map<String, Object?>>[
      for (final Object? item in raw)
        if (item is Map) _map(item),
    ];
  }

  String _text(Object? value) => value == null ? '' : '$value';
}
