// [file] lite_ncm_terminal_page.dart - 区块索引: [ncm-terminal]
/// ncm-cli 控制台：连接**当前** ncm 服务，不会新开进程。
///
/// 输入走 [NcmCliPort.console]；后端把命令映射到 player-daemon.sock 上的
/// JSON 控制协议（见 MusicBridge/ncm/ncm-cli-protocol.md），并把应答转成
/// 可显示文本。这里只负责“终端感”的展示：历史行、输入行与快捷键。
library;

import 'package:flutter/material.dart';

import '../lite/app/lite_theme.dart';
import '../lite/widgets/lite_controls.dart';
import 'ncm_cli_port.dart';

// [ncm-terminal] NcmConsoleTarget
/// 控制台目标（同一进程内的当前 ncm 服务）。
class NcmConsoleTarget {
  const NcmConsoleTarget({required this.port, required this.title});

  final NcmCliPort port;
  final String title;
}

// [ncm-terminal] LiteNcmTerminalPage
class LiteNcmTerminalPage extends StatefulWidget {
  const LiteNcmTerminalPage({super.key, required this.target});

  final NcmConsoleTarget target;

  @override
  State<LiteNcmTerminalPage> createState() => _LiteNcmTerminalPageState();
}

class _LiteNcmTerminalPageState extends State<LiteNcmTerminalPage> {
  final TextEditingController _input = TextEditingController();
  final ScrollController _scroll = ScrollController();
  final List<String> _lines = <String>[];
  bool _busy = false;

  static const List<(String, String)> _quickCommands = <(String, String)>[
    ('state', '状态'),
    ('pause', '暂停'),
    ('resume', '继续'),
    ('next', '下一首'),
    ('stop', '停止'),
  ];

  @override
  void initState() {
    super.initState();
    _lines.add('已连接 ${widget.target.title}（当前服务，不会新开 ncm）');
  }

  @override
  void dispose() {
    _input.dispose();
    _scroll.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      backgroundColor: LitePalette.of(context).paper,
      appBar: AppBar(
        backgroundColor: Colors.transparent,
        foregroundColor: LitePalette.of(context).ink,
        title: Text(widget.target.title),
      ),
      body: Column(
        children: <Widget>[
          Expanded(
            child: ListView.builder(
              controller: _scroll,
              padding: const EdgeInsets.fromLTRB(20, 12, 20, 8),
              itemCount: _lines.length,
              itemBuilder: (BuildContext context, int index) {
                final String line = _lines[index];
                final bool isCommand = line.startsWith('> ');
                return Padding(
                  padding: const EdgeInsets.symmetric(vertical: 2),
                  child: SelectableText(
                    line,
                    style: TextStyle(
                      color: isCommand
                          ? LitePalette.of(context).ink
                          : LitePalette.of(context).muted,
                      fontSize: 11,
                      fontWeight: isCommand ? FontWeight.w600 : FontWeight.w400,
                    ),
                  ),
                );
              },
            ),
          ),
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 12),
            child: Row(
              children: <Widget>[
                for (final (String command, String label) in _quickCommands)
                  Padding(
                    padding: const EdgeInsets.only(right: 8),
                    child: LiteTerminalButton(
                      label: label,
                      onPressed: _busy ? null : () => _send(command),
                    ),
                  ),
              ],
            ),
          ),
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 8, 20, 18),
            child: Row(
              children: <Widget>[
                Expanded(
                  child: TextField(
                    controller: _input,
                    enabled: !_busy,
                    style: TextStyle(color: LitePalette.of(context).ink, fontSize: 12),
                    decoration: InputDecoration(
                      labelText: '输入 ncm-cli 命令',
                      border: OutlineInputBorder(
                        borderSide: BorderSide(color: LitePalette.of(context).line),
                      ),
                    ),
                    onSubmitted: (_) => _send(_input.text),
                  ),
                ),
                const SizedBox(width: 10),
                LiteTerminalButton(
                  label: _busy ? '执行中' : '执行',
                  primary: true,
                  onPressed: _busy ? null : () => _send(_input.text),
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Future<void> _send(String command) async {
    final String trimmed = command.trim();
    if (trimmed.isEmpty) return;
    setState(() => _busy = true);
    _lines.add('> $trimmed');
    _scrollToBottom();
    try {
      final String output = await widget.target.port.console(trimmed);
      _lines.addAll(output.isEmpty ? const <String>['（无输出）'] : output.split('\n'));
    } on Object catch (error) {
      final String message = error is NcmCliException && error.message.trim().isNotEmpty
          ? error.message.trim()
          : 'ncm-cli 操作失败';
      _lines.add('错误：$message');
    } finally {
      _input.clear();
      setState(() => _busy = false);
      _scrollToBottom();
    }
  }

  void _scrollToBottom() {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!_scroll.hasClients) return;
      _scroll.jumpTo(_scroll.position.maxScrollExtent);
    });
  }
}
