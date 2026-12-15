// [file] ncm_cli_models.dart - 区块索引: [ncm-cli-models]
/// ncm-cli 兼容层的纯数据模型。
///
/// 字段与 `MusicBridge/ncm/module.cjs` 的返回值一一对应；解析逻辑集中在
/// [NcmCliParser]（见 ncm_cli_parser.dart），UI 与网关只消费模型。
///
/// 凭证（appId/privateKey）只以方法参数形式进入通道，不落任何模型；
/// 模型里最多出现「是否已配置」这样的布尔，用于登录页显示真话。
library;

// [ncm-cli-models] NcmCliStatus
/// ncm-cli 运行环境状态（status 的返回）。
class NcmCliStatus {
  const NcmCliStatus({
    this.version = '',
    this.runtimeReady = false,
    this.configured = false,
    this.loggedIn = false,
    this.nickname = '',
    this.accountId = '',
    this.error = '',
  });

  /// ncm-cli 版本（固定 0.1.7；空串表示运行时未就绪）。
  final String version;

  /// 兼容层/运行时是否就绪（false 时 UI 不该继续请求登录）。
  final bool runtimeReady;

  /// appId/privateKey 是否已配置（不回传任何值）。
  final bool configured;

  /// 是否已登录（ncm-cli login 的会话态）。
  final bool loggedIn;

  /// 登录成功后的昵称。
  final String nickname;

  /// 登录成功后的账号 id。
  final String accountId;

  /// 最近一次错误文案；空串表示无错误。
  final String error;

  /// 已配置且运行时就绪（登录页据此显示二维码区）。
  bool get readyForLogin => runtimeReady && configured;
}

// [ncm-cli-models] NcmLoginTicket
/// 一次扫码登录会话（ncm-cli login 进程的句柄 + 二维码）。
class NcmLoginTicket {
  const NcmLoginTicket({this.token = '', this.qrText = ''});

  /// 轮询/取消用的会话令牌（由运行时生成，不是上游 token）。
  final String token;

  /// 二维码内容（ncm-cli login 输出里的短链）。UI 只渲染二维码，不显示链接。
  final String qrText;
}

// [ncm-cli-models] NcmLoginPoll
/// 登录轮询结果。
class NcmLoginPoll {
  const NcmLoginPoll({
    this.status = 'waiting',
    this.message = '',
    this.accountId = '',
    this.nickname = '',
  });

  /// `waiting` / `confirmed` / `expired`。
  final String status;

  /// 最近一次可显示文案（失败时也在这里）。
  final String message;

  /// 登录成功后的账号 id。
  final String accountId;

  /// 登录成功后的昵称。
  final String nickname;
}

// [ncm-cli-models] NcmPlaybackState
/// ncm-cli daemon 的当前播放状态。
class NcmPlaybackState {
  const NcmPlaybackState({
    this.isPlaying = false,
    this.isPaused = false,
    this.timePosMs = 0,
    this.durationMs = 0,
    this.title = '',
    this.encryptedId = '',
  });

  final bool isPlaying;
  final bool isPaused;

  /// daemon 回复的是秒；这里统一换算成毫秒。
  final int timePosMs;

  /// 同上。
  final int durationMs;
  final String title;

  /// daemon 在 play-session.json / queue 里维护的加密 ID。
  final String encryptedId;
}

// [ncm-cli-models] NcmQueueItem
/// 队列条目（getQueue 的应答投影）。
class NcmQueueItem {
  const NcmQueueItem({
    required this.encryptedId,
    this.title = '',
    this.durationMs = 0,
    this.current = false,
  });

  final String encryptedId;
  final String title;
  final int durationMs;
  final bool current;
}

// [ncm-cli-models] NcmPlaybackSource
/// 一次 playback 操作解析出的直链。
class NcmPlaybackSource {
  const NcmPlaybackSource({this.url = '', this.title = '', this.cover = ''});

  /// 解析出的音频直链。
  final String url;
  final String title;
  final String cover;
}
