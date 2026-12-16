// 通用 CLI Agent 终端环境的纯数据模型。
library;

// [cli-terminal-models] CliTerminalStart
/// 一次终端命令启动结果。
class CliTerminalStart {
  const CliTerminalStart({this.jobId = ''});

  /// 后台任务 id，用于轮询输出、写入 stdin 或中断任务。
  final String jobId;
}

// [cli-terminal-models] CliTerminalChunk
/// 一次终端轮询返回的增量输出与状态。
class CliTerminalChunk {
  const CliTerminalChunk({
    this.output = '',
    this.offset = 0,
    this.done = false,
    this.exitCode,
    this.cwd = '',
    this.clear = false,
  });

  /// 本次新增的输出文本（可含 ANSI 颜色序列）。
  final String output;

  /// 下次轮询应传的偏移量。
  final int offset;

  /// 任务是否结束。
  final bool done;

  /// 退出码；未结束或没有退出码时为空。
  final int? exitCode;

  /// 任务结束时的当前工作目录。
  final String cwd;

  /// 是否要求终端清屏（`clear` 命令）。
  final bool clear;
}
