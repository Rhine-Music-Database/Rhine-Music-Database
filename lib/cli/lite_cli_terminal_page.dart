// [file] lite_cli_terminal_page.dart - 区块索引: [cli-terminal]
/// 通用 CLI Agent 终端环境：只提供命令输入/输出，不提供平台专属快捷按钮。
///
/// 命令由后端 Node 环境解析执行（支持 npm、node、全局安装的 JS 命令、管道与
/// 重定向）；长驻命令的输出会流式显示在终端内。
library;

import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../lite/app/lite_theme.dart';
import '../lite/widgets/lite_controls.dart';
import 'cli_models.dart';
import 'cli_port.dart';

// [cli-terminal] CliConsoleTarget
/// 终端目标的端口与标题。
class CliConsoleTarget {
  const CliConsoleTarget({required this.port, required this.title});

  final CliPort port;
  final String title;
}

// [cli-terminal] LiteCliTerminalPage
class LiteCliTerminalPage extends StatefulWidget {
  const LiteCliTerminalPage({super.key, required this.target});

  final CliConsoleTarget target;

  @override
  State<LiteCliTerminalPage> createState() => _LiteCliTerminalPageState();
}

class _LiteCliTerminalPageState extends State<LiteCliTerminalPage> {
  static const int _maxTerminalChars = 2 * 1024 * 1024;

  final TextEditingController _input = TextEditingController();
  final ScrollController _scroll = ScrollController();
  String _terminal = '';
  Timer? _pollTimer;
  String _jobId = '';
  int _offset = 0;
  bool _running = false;
  bool _polling = false;
  bool _followTail = true;

  @override
  void initState() {
    super.initState();
    _terminal =
        'Rhine Agent 终端环境已就绪。\n'
        '支持 npm、node、全局及项目内 CLI，以及常用 Unix 命令；输入 help 查看命令。\n';
    _scroll.addListener(_onScroll);
  }

  @override
  void dispose() {
    _pollTimer?.cancel();
    _scroll.removeListener(_onScroll);
    _input.dispose();
    _scroll.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Scaffold(
      backgroundColor: palette.paper,
      appBar: AppBar(
        backgroundColor: Colors.transparent,
        foregroundColor: palette.ink,
        title: Text(widget.target.title),
        actions: <Widget>[
          _AppBarAction(
            child: LiteTerminalButton(
              label: '复制',
              onPressed: _terminal.isEmpty ? null : _copyAll,
            ),
          ),
          if (_running)
            _AppBarAction(
              child: LiteTerminalButton(label: '中断', onPressed: _cancel),
            ),
          const SizedBox(width: 10),
        ],
      ),
      body: Column(
        children: <Widget>[
          Expanded(
            child: SelectionArea(
              child: SingleChildScrollView(
                controller: _scroll,
                physics: const AlwaysScrollableScrollPhysics(),
                padding: const EdgeInsets.fromLTRB(20, 12, 20, 8),
                child: SizedBox(
                  width: double.infinity,
                  child: Text.rich(
                    TextSpan(
                      style: _terminalStyle(palette),
                      children: _ansiSpans(_terminal, palette),
                    ),
                    key: const ValueKey<String>('cli-terminal-output'),
                    softWrap: true,
                  ),
                ),
              ),
            ),
          ),
          Padding(
            padding: const EdgeInsets.fromLTRB(20, 8, 20, 18),
            child: Row(
              children: <Widget>[
                Expanded(
                  child: TextField(
                    controller: _input,
                    style: TextStyle(
                      color: palette.ink,
                      fontSize: 12,
                      fontFamily: 'monospace',
                    ),
                    decoration: InputDecoration(
                      labelText: _running ? '输入到当前进程' : '输入命令',
                      hintText: _running ? null : '例如 npm --version',
                      border: OutlineInputBorder(
                        borderSide: BorderSide(color: palette.line),
                      ),
                    ),
                    textInputAction: TextInputAction.send,
                    onSubmitted: (_) => _submit(),
                  ),
                ),
                const SizedBox(width: 10),
                LiteTerminalButton(
                  label: _running ? '发送' : '执行',
                  primary: true,
                  onPressed: _running && _jobId.isEmpty ? null : _submit,
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  TextStyle _terminalStyle(LitePalette palette) => TextStyle(
    color: palette.ink,
    fontSize: 11,
    fontFamily: 'monospace',
    height: 1.3,
  );

  Future<void> _copyAll() async {
    await Clipboard.setData(
      ClipboardData(
        text: _terminal.replaceAll(RegExp(r'\x1B\[[0-9;?]*[A-Za-z]'), ''),
      ),
    );
    if (!mounted) return;
    ScaffoldMessenger.of(context)
      ..hideCurrentSnackBar()
      ..showSnackBar(
        const SnackBar(
          content: Text('终端输出已复制'),
          duration: Duration(seconds: 1),
        ),
      );
  }

  void _submit() {
    if (_running) {
      if (_jobId.isEmpty) return;
      final String line = _input.text;
      final String payload = '$line\r';
      _input.clear();
      _appendOutput('$line\n');
      setState(() {});
      _scrollToBottom();
      unawaited(
        widget.target.port.writeCommand(_jobId, payload).catchError((
          Object error,
        ) {
          if (!mounted) return;
          _appendError(error);
          setState(() {});
          _scrollToBottom();
        }),
      );
      return;
    }
    _startCommand(_input.text);
  }

  Future<void> _startCommand(String command) async {
    final String trimmed = command.trim();
    if (trimmed.isEmpty) return;
    _input.clear();
    _stopPoll();
    _jobId = '';
    _offset = 0;
    _followTail = true;
    setState(() {
      _running = true;
      _appendLine('> $trimmed');
    });
    _scrollToBottom(force: true);
    try {
      final CliTerminalStart start = await widget.target.port.startCommand(
        trimmed,
      );
      if (!mounted) return;
      if (start.jobId.isEmpty) {
        throw const CliException('终端环境未返回任务 id');
      }
      _jobId = start.jobId;
      _startPoll();
    } on Object catch (error) {
      if (!mounted) return;
      _appendError(error);
      setState(() {
        _running = false;
        _jobId = '';
      });
      _scrollToBottom();
    }
  }

  void _startPoll() {
    _pollTimer?.cancel();
    _pollTimer = Timer.periodic(
      const Duration(milliseconds: 200),
      (_) => _poll(),
    );
    unawaited(_poll());
  }

  void _stopPoll() {
    _pollTimer?.cancel();
    _pollTimer = null;
  }

  Future<void> _poll() async {
    if (_polling || !_running || _jobId.isEmpty) return;
    _polling = true;
    final String jobId = _jobId;
    try {
      final CliTerminalChunk chunk = await widget.target.port.pollCommand(
        jobId,
        _offset,
      );
      if (!mounted || _jobId != jobId) return;
      if (chunk.clear) {
        _terminal = '';
        _offset = 0;
        _followTail = true;
      }
      _offset = chunk.offset;
      _appendOutput(chunk.output);
      if (chunk.done) {
        _stopPoll();
        if (chunk.exitCode != null && chunk.exitCode != 0) {
          _appendLine('[退出码 ${chunk.exitCode}]');
        }
        setState(() {
          _running = false;
          _jobId = '';
        });
      } else {
        setState(() {});
      }
      _scrollToBottom();
    } on Object catch (error) {
      if (!mounted || _jobId != jobId) return;
      _stopPoll();
      _appendError(error);
      setState(() {
        _running = false;
        _jobId = '';
      });
      _scrollToBottom();
    } finally {
      _polling = false;
    }
  }

  Future<void> _cancel() async {
    if (!_running || _jobId.isEmpty) return;
    try {
      await widget.target.port.cancelCommand(_jobId);
    } on Object {
      // 轮询会给出最终状态；中断请求失败不额外打断 UI。
    }
    if (!mounted) return;
    _appendOutput('^C\n');
    setState(() {});
    _scrollToBottom();
  }

  void _appendOutput(String chunk) {
    if (chunk.isEmpty) return;
    final String normalized = chunk.replaceAll('\r\n', '\n');
    final List<String> parts = normalized.split('\n');
    for (int index = 0; index < parts.length; index += 1) {
      final String piece = parts[index];
      final int carriage = piece.lastIndexOf('\r');
      if (carriage >= 0) {
        final int lineStart = _terminal.lastIndexOf('\n') + 1;
        _terminal =
            _terminal.substring(0, lineStart) + piece.substring(carriage + 1);
      } else {
        _terminal += piece;
      }
      if (index < parts.length - 1) {
        _terminal += '\n';
      }
    }
    _trimTerminal();
  }

  void _appendLine(String line) {
    if (_terminal.isNotEmpty && !_terminal.endsWith('\n')) {
      _terminal += '\n';
    }
    _terminal += '$line\n';
    _trimTerminal();
  }

  void _appendError(Object error) {
    final String message =
        error is CliException && error.message.trim().isNotEmpty
        ? error.message.trim()
        : '终端命令执行失败';
    _appendLine('错误：$message');
  }

  void _trimTerminal() {
    if (_terminal.length <= _maxTerminalChars) return;
    _terminal = _terminal.substring(_terminal.length - _maxTerminalChars);
    final int firstLine = _terminal.indexOf('\n');
    if (firstLine >= 0 && firstLine < 256) {
      _terminal = _terminal.substring(firstLine + 1);
    }
  }

  void _onScroll() {
    if (!_scroll.hasClients) return;
    final ScrollPosition position = _scroll.position;
    _followTail = position.maxScrollExtent - position.pixels <= 72;
  }

  void _scrollToBottom({bool force = false}) {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted || !_scroll.hasClients || (!force && !_followTail)) return;
      _scroll.jumpTo(_scroll.position.maxScrollExtent);
    });
  }

  static const List<Color> _ansiColors = <Color>[
    Colors.black,
    Colors.red,
    Colors.green,
    Colors.yellow,
    Colors.blue,
    Color(0xFFFF00FF),
    Colors.cyan,
    Colors.white,
  ];

  List<InlineSpan> _ansiSpans(String text, LitePalette palette) {
    final RegExp pattern = RegExp(r'\x1B\[([0-9;?]*)([A-Za-z])');
    final List<InlineSpan> spans = <InlineSpan>[];
    Color? foreground;
    Color? background;
    bool bold = false;
    int last = 0;

    TextStyle style() => TextStyle(
      color: foreground ?? palette.ink,
      backgroundColor: background,
      fontWeight: bold ? FontWeight.w600 : FontWeight.w400,
    );

    for (final RegExpMatch match in pattern.allMatches(text)) {
      if (match.start > last) {
        spans.add(
          TextSpan(text: text.substring(last, match.start), style: style()),
        );
      }
      last = match.end;
      if (match.group(2) != 'm') {
        continue;
      }
      final String codeText = match.group(1) ?? '';
      final List<int> codes = codeText.isEmpty
          ? <int>[0]
          : codeText
                .split(';')
                .map((String item) => int.tryParse(item) ?? 0)
                .toList();
      for (int index = 0; index < codes.length; index += 1) {
        final int code = codes[index];
        if (code == 0) {
          foreground = null;
          background = null;
          bold = false;
        } else if (code == 1) {
          bold = true;
        } else if (code == 22) {
          bold = false;
        } else if (code == 39) {
          foreground = null;
        } else if (code == 49) {
          background = null;
        } else if (code >= 30 && code <= 37) {
          foreground = _ansiColors[code - 30];
        } else if (code >= 90 && code <= 97) {
          foreground = _ansiColors[code - 90].withValues(alpha: .75);
        } else if (code >= 40 && code <= 47) {
          background = _ansiColors[code - 40];
        } else if (code >= 100 && code <= 107) {
          background = _ansiColors[code - 100];
        } else if (code == 38 || code == 48) {
          final bool isForeground = code == 38;
          if (codes[index + 1] == 2 && index + 4 < codes.length) {
            final Color color = Color.fromARGB(
              255,
              codes[index + 2].clamp(0, 255),
              codes[index + 3].clamp(0, 255),
              codes[index + 4].clamp(0, 255),
            );
            if (isForeground) {
              foreground = color;
            } else {
              background = color;
            }
            index += 4;
          } else if (codes[index + 1] == 5 && index + 2 < codes.length) {
            final int colorIndex = codes[index + 2].clamp(0, 255);
            final Color color = colorIndex < 16
                ? _ansiColors[colorIndex % 8]
                : Color.fromARGB(255, colorIndex, colorIndex, colorIndex);
            if (isForeground) {
              foreground = color;
            } else {
              background = color;
            }
            index += 2;
          }
        }
      }
    }
    if (last < text.length) {
      spans.add(TextSpan(text: text.substring(last), style: style()));
    }
    if (spans.isEmpty) {
      spans.add(TextSpan(text: ' ', style: style()));
    }
    return spans;
  }
}

class _AppBarAction extends StatelessWidget {
  const _AppBarAction({required this.child});

  final Widget child;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.only(left: 8),
      child: Center(child: child),
    );
  }
}
