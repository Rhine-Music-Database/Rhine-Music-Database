// [file] cli_bridge.dart - 区块索引: [cli-bridge]
/// [CliPort] 的真实实现：复用现有 `PluginBridgeClient`（`/native/cli/<op>`）。
library;

import '../provider/plugin_bridge.dart';
import 'cli_models.dart';
import 'cli_port.dart';

// [cli-bridge] PluginBridgeCliPort
class PluginBridgeCliPort implements CliPort {
  PluginBridgeCliPort({PluginBridgeClient? bridge})
      : _bridge = bridge ?? PluginBridgeClient();

  final PluginBridgeClient _bridge;

  @override
  Future<CliTerminalStart> startCommand(String command) async {
    final String trimmed = command.trim();
    if (trimmed.isEmpty) {
      throw const CliException('命令不能为空');
    }
    final Map<String, Object?> value = _value(await _call(
      'terminalStart',
      <Object?>[trimmed],
    ));
    final String jobId = _text(value['jobId']);
    if (jobId.isEmpty) {
      throw const CliException('终端环境未返回任务 id');
    }
    return CliTerminalStart(jobId: jobId);
  }

  @override
  Future<CliTerminalChunk> pollCommand(String jobId, int offset) async {
    if (jobId.isEmpty) {
      throw const CliException('终端任务 id 为空');
    }
    final Map<String, Object?> value = _value(await _call(
      'terminalPoll',
      <Object?>[jobId, offset],
    ));
    final Object? rawExit = value['exitCode'];
    final Object? rawOffset = value['offset'];
    return CliTerminalChunk(
      output: _text(value['output']),
      offset: rawOffset is num ? rawOffset.toInt() : offset,
      done: value['done'] == true,
      exitCode: rawExit is num ? rawExit.toInt() : null,
      cwd: _text(value['cwd']),
      clear: value['clear'] == true,
    );
  }

  @override
  Future<void> writeCommand(String jobId, String text) async {
    if (jobId.isEmpty) {
      throw const CliException('终端任务 id 为空');
    }
    await _call('terminalWrite', <Object?>[jobId, text]);
  }

  @override
  Future<void> cancelCommand(String jobId) async {
    if (jobId.isEmpty) {
      throw const CliException('终端任务 id 为空');
    }
    await _call('terminalCancel', <Object?>[jobId]);
  }

  @override
  Future<Object?> invokeBackend(
    String operation, [
    List<Object?> args = const <Object?>[],
  ]) async {
    final String trimmed = operation.trim();
    if (trimmed.isEmpty) {
      throw const CliException('后端操作不能为空');
    }
    final PluginBridgeReply reply = await _call(
      'backendInvoke',
      <Object?>[trimmed, args],
    );
    return reply.value;
  }

  Future<PluginBridgeReply> _call(
    String operation, [
    List<Object?> args = const <Object?>[],
  ]) async {
    final PluginBridgeReply reply = await _bridge.request('cli', operation, args);
    if (!reply.ok) {
      throw CliException(reply.error);
    }
    return reply;
  }

  Map<String, Object?> _value(PluginBridgeReply reply) => reply.map;

  String _text(Object? value) => value == null ? '' : '$value';
}
