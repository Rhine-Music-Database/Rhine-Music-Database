// [file] cli_port.dart - 区块索引: [cli-port]
/// 通用 CLI Agent 终端环境的 Dart 侧端口。
///
/// 真实实现对端是 `MusicBridge/cli/module.cjs`（挂在现有内嵌 Node worker 的
/// `/native/cli/<operation>` 路由下）；端口只描述命令会话，不 import flutter，
/// 因此桌面/测试可用内存替身。
library;

import 'cli_models.dart';

// [cli-port] CliException
/// 终端环境/命令的可显示错误。
class CliException implements Exception {
  const CliException(this.message);

  final String message;

  @override
  String toString() => message;
}

// [cli-port] CliPort
abstract interface class CliPort {
  /// 在终端环境中启动一条命令，立即返回任务 id。
  ///
  /// 命令可以包含引号、重定向、管道与 `&&`/`||`/`;`，由 Node 环境解析执行。
  Future<CliTerminalStart> startCommand(String command);

  /// 拉取任务自 [offset] 起的新输出与完成状态。
  Future<CliTerminalChunk> pollCommand(String jobId, int offset);

  /// 向运行中的命令写入标准输入。
  Future<void> writeCommand(String jobId, String text);

  /// 中断当前命令。
  Future<void> cancelCommand(String jobId);

  /// 调用终端环境内的兼容后端。
  ///
  /// 后端是否启用由终端内的锁文件决定；未启用时操作返回“尚未配置”。
  Future<Object?> invokeBackend(
    String operation, [
    List<Object?> args = const <Object?>[],
  ]);
}
