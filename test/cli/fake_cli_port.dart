import 'package:rhine_music_database/cli/cli_models.dart';
import 'package:rhine_music_database/cli/cli_port.dart';

/// 终端端口测试替身：记录命令、输入与中断，不触网、不落盘。
class FakeCliPort implements CliPort {
  FakeCliPort({List<CliTerminalChunk>? chunks})
      : chunks = chunks ?? <CliTerminalChunk>[];

  final List<CliTerminalChunk> chunks;
  Object? startError;
  final List<String> startedCommands = <String>[];
  final List<String> written = <String>[];
  final List<String> canceled = <String>[];
  final Map<String, Object?> backendResponses = <String, Object?>{};
  final List<String> backendCalls = <String>[];
  Object? backendError;
  int pollCalls = 0;
  String jobId = 'job-1';

  @override
  Future<CliTerminalStart> startCommand(String command) async {
    startedCommands.add(command);
    if (startError != null) {
      throw startError!;
    }
    return CliTerminalStart(jobId: jobId);
  }

  @override
  Future<CliTerminalChunk> pollCommand(String jobId, int offset) async {
    pollCalls += 1;
    if (chunks.isEmpty) {
      return CliTerminalChunk(offset: offset, done: true, exitCode: 0, cwd: '/env');
    }
    return chunks.removeAt(0);
  }

  @override
  Future<void> writeCommand(String jobId, String text) async {
    written.add('$jobId:$text');
  }

  @override
  Future<void> cancelCommand(String jobId) async {
    canceled.add(jobId);
  }

  @override
  Future<Object?> invokeBackend(
    String operation, [
    List<Object?> args = const <Object?>[],
  ]) async {
    backendCalls.add(operation);
    if (backendError != null) {
      throw backendError!;
    }
    return backendResponses[operation];
  }
}
