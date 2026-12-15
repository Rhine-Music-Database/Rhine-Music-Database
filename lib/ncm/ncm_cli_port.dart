// [file] ncm_cli_port.dart - 区块索引: [ncm-cli-port]
/// ncm-cli 运行环境的 Dart 侧端口。
///
/// 真实实现对端是 `MusicBridge/ncm/module.cjs`（挂在现有内嵌 Node worker 的
/// `/native/ncm/<operation>` 路由下）；端口只描述操作，不 import flutter，
/// 因此桌面/测试可用内存替身。
library;

import 'ncm_cli_models.dart';

// [ncm-cli-port] NcmCliException
/// 运行时/ncm-cli 的可显示错误。
class NcmCliException implements Exception {
  const NcmCliException(this.message);

  final String message;

  @override
  String toString() => message;
}

// [ncm-cli-port] NcmCliPort
abstract interface class NcmCliPort {
  /// 运行环境状态（配置是否就绪、是否已登录）。
  Future<NcmCliStatus> status();

  /// 把 appId/privateKey 写进 ncm-cli config（凭证只在运行时数据目录里，
  /// 不回传、不写工作区、不进日志）。
  Future<void> configure({required String appId, required String privateKey});

  /// 开始扫码登录；成功返回二维码短链文本（UI 只渲染二维码，不显示链接）。
  Future<NcmLoginTicket> beginLogin();

  /// 轮询登录结果。
  Future<NcmLoginPoll> pollLogin(String token);

  /// 取消当前登录会话。
  Future<void> cancelLogin();

  /// 退出登录。
  Future<void> logout();

  /// 解析曲目播放地址（ncm controller → daemon `play`）。
  Future<NcmPlaybackSource> playback(String encryptedId, {String quality = ''});

  /// 把宿主播放器的真实状态同步给 ncm daemon（time-pos/pause/duration）。
  ///
  /// 这不是 ncm-cli 自己的播放；只是让 `ncm-cli state`/队列/媒体通知看到的
  /// 状态与 Flick 实际播放一致。
  Future<void> reportPlaybackState(NcmPlaybackState state);

  /// 在当前兼容层 daemon 上执行一条 ncm-cli 子命令（worker 线程，不新开进程）。
  ///
  /// 返回命令输出文本；UI 只负责展示。
  Future<String> console(String command);
}
