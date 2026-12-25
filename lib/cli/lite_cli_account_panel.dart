// [file] lite_cli_account_panel.dart - 区块索引: [cli-account-panel]
/// 通用 CLI 平台面板：Agent 连接器说明 + 终端入口 + 外部文档。
///
/// 登录、配置与 npm 安装全部在终端环境内完成；这里不再渲染 appId/privateKey
/// 表单或二维码。
library;

import 'package:material_ui/material_ui.dart';

import '../domain/account/login_controller.dart';
import '../lite/app/lite_theme.dart';
import '../lite/widgets/lite_controls.dart';
import '../provider/provider_descriptor.dart';
import 'cli_port.dart';
import 'lite_cli_terminal_page.dart';

// [cli-account-panel] kCliOpenPlatformDocsUrl
/// 外部接入文档入口。
const String kCliOpenPlatformDocsUrl =
    'https://developer.music.163.com/st/developer/document?docId=f29d362acaa7459ab6ce050eb4d34e26';

// [cli-account-panel] LiteCliAccountPanel
class LiteCliAccountPanel extends StatefulWidget {
  const LiteCliAccountPanel({
    super.key,
    required this.descriptor,
    required this.port,
    this.login,
    this.onTerminalClosed,
    this.onOpenUrl,
  });

  final ProviderDescriptor descriptor;
  final CliPort port;
  final LoginController? login;
  final Future<void> Function()? onTerminalClosed;
  final Future<bool> Function(String url)? onOpenUrl;

  @override
  State<LiteCliAccountPanel> createState() => _LiteCliAccountPanelState();
}

class _LiteCliAccountPanelState extends State<LiteCliAccountPanel> {
  String _error = '';

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final String title = widget.descriptor.text('connectorTitle').isNotEmpty
        ? widget.descriptor.text('connectorTitle')
        : 'Agent 连接器 · MCP 能力桥';
    final String description = widget.descriptor.text('runtimeShell').isNotEmpty
        ? widget.descriptor.text('runtimeShell')
        : 'CLI 是通用终端型平台入口，为 Android 本地 OpenClaw 或类似程序提供 MCP 能力桥。';
    final LoginState? account = widget.login?.state.provider == widget.descriptor.id
        ? widget.login!.state
        : null;
    final String status = account?.status.trim() ?? '';
    return Padding(
      padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          LiteSurfaceCard(
            accent: true,
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: <Widget>[
                Text(
                  title,
                  style: TextStyle(
                    color: palette.ink,
                    fontSize: 15,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 6),
                Text(
                  description,
                  style: TextStyle(color: palette.muted, fontSize: 11, height: 1.45),
                ),
                if (account != null && status.isNotEmpty) ...<Widget>[
                  const SizedBox(height: 8),
                  Text(
                    status,
                    key: const ValueKey<String>('cli-backend-status'),
                    style: TextStyle(
                      color: account.phase == LoginPhase.failed
                          ? palette.ink
                          : palette.muted,
                      fontSize: 11,
                      fontWeight: account.phase == LoginPhase.failed
                          ? FontWeight.w600
                          : FontWeight.w400,
                      height: 1.4,
                    ),
                  ),
                ],
                const SizedBox(height: 12),
                Text(
                  '终端环境',
                  style: TextStyle(
                    color: palette.ink,
                    fontSize: 12,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 4),
                SelectableText(
                  'node --version\n'
                  'npm --version\n'
                  'npm install -g <package>\n'
                  '<command> --help',
                  style: TextStyle(
                    color: palette.muted,
                    fontSize: 10,
                    fontFamily: 'monospace',
                    height: 1.45,
                  ),
                ),
                const SizedBox(height: 10),
                // Text(
                //   'CLI 不随 APK 分发；首次执行 npm 会自动准备隔离的 Node/npm 运行时，安装与运行均在终端内完成。',
                //   style: TextStyle(color: palette.muted, fontSize: 10, height: 1.4),
                // ),
                const SizedBox(height: 12),
                Wrap(
                  spacing: 8,
                  runSpacing: 8,
                  children: <Widget>[
                    LiteTerminalButton(
                      label: '进入终端',
                      primary: true,
                      onPressed: _openTerminal,
                    ),
                    // LiteTerminalButton(
                    //   label: '开放平台文档',
                    //   onPressed: _openDocs,
                    // ),
                  ],
                ),
              ],
            ),
          ),
          if (_error.isNotEmpty)
            Padding(
              padding: const EdgeInsets.fromLTRB(0, 8, 0, 0),
              child: Text(
                _error,
                style: TextStyle(
                  color: palette.ink,
                  fontSize: 11,
                  fontWeight: FontWeight.w600,
                ),
              ),
            ),
        ],
      ),
    );
  }

  Future<void> _openTerminal() async {
    await Navigator.of(context).push(
      MaterialPageRoute<void>(
        builder: (_) => LiteCliTerminalPage(
          target: CliConsoleTarget(
            port: widget.port,
            title: widget.descriptor.text('terminalTitle').isNotEmpty
                ? widget.descriptor.text('terminalTitle')
                : 'CLI Agent 终端',
          ),
        ),
      ),
    );
    await widget.onTerminalClosed?.call();
    if (mounted) {
      setState(() => _error = '');
    }
  }

  Future<void> _openDocs() async {
    final Future<bool> Function(String url)? onOpenUrl = widget.onOpenUrl;
    if (onOpenUrl == null) {
      setState(() => _error = '当前构建不支持外部链接');
      return;
    }
    try {
      final bool opened = await onOpenUrl(kCliOpenPlatformDocsUrl);
      if (!opened && mounted) {
        setState(() => _error = '未找到可打开链接的应用');
      }
    } on Object catch (error) {
      if (mounted) {
        setState(() => _error = '打开文档失败：$error');
      }
    }
  }
}
