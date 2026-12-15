// [file] lite_ncm_account_panel.dart - 区块索引: [ncm-account-panel]
/// ncm 专属账号面板：凭证配置 → 扫码登录 → 会话展示 + 控制台入口。
///
/// 约束：
/// - appId/privateKey 只存在于运行时数据目录（ncm-cli config），UI 不回显。
/// - 登录只走二维码（ncm-cli login 输出解析），不显示任何链接文本。
/// - 终端按钮打开的是当前 ncm 服务，不会新开 ncm 进程。
library;

import 'dart:async';

import 'package:flutter/material.dart';
import 'package:qr/qr.dart';

import '../lite/app/lite_theme.dart';
import '../lite/widgets/lite_controls.dart';
import '../provider/provider_descriptor.dart';
import 'lite_ncm_terminal_page.dart';
import 'ncm_cli_models.dart';
import 'ncm_cli_port.dart';

// [ncm-account-panel] kNcmOpenPlatformDocsUrl
/// 开放平台文档（OpenClaw ncm-cli 快速上手）。
const String kNcmOpenPlatformDocsUrl =
    'https://developer.music.163.com/st/developer/document?docId=f29d362acaa7459ab6ce050eb4d34e26';

// [ncm-account-panel] LiteNcmAccountPanel
class LiteNcmAccountPanel extends StatefulWidget {
  const LiteNcmAccountPanel({
    super.key,
    required this.descriptor,
    required this.port,
    this.onOpenUrl,
  });

  final ProviderDescriptor descriptor;
  final NcmCliPort port;
  final Future<bool> Function(String url)? onOpenUrl;

  @override
  State<LiteNcmAccountPanel> createState() => _LiteNcmAccountPanelState();
}

class _LiteNcmAccountPanelState extends State<LiteNcmAccountPanel> {
  final TextEditingController _appId = TextEditingController();
  final TextEditingController _privateKey = TextEditingController();
  NcmCliStatus? _status;
  NcmLoginTicket? _ticket;
  NcmLoginPoll? _poll;
  String _error = '';
  bool _busy = false;
  Timer? _pollTimer;

  bool get _configured => _status?.readyForLogin ?? false;
  bool get _loggedIn => _status?.loggedIn ?? false;

  @override
  void initState() {
    super.initState();
    _refreshStatus();
  }

  @override
  void dispose() {
    _pollTimer?.cancel();
    _appId.dispose();
    _privateKey.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 20),
          child: LiteSurfaceCard(
            accent: true,
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: <Widget>[
                Text(
                  '仅作为 ncm-cli 运行环境外壳',
                  style: TextStyle(
                    color: LitePalette.of(context).ink,
                    fontSize: 15,
                    fontWeight: FontWeight.w600,
                  ),
                ),
                const SizedBox(height: 6),
                Text(
                  widget.descriptor.text('runtimeShell').isNotEmpty
                      ? widget.descriptor.text('runtimeShell')
                      : '登录、播放与账号行为均由 ncm-cli 执行。',
                  style: TextStyle(
                    color: LitePalette.of(context).muted,
                    fontSize: 11,
                  ),
                ),
                const SizedBox(height: 12),
                Wrap(
                  spacing: 8,
                  children: <Widget>[
                    LiteTerminalButton(
                      label: 'ncm-cli 终端',
                      onPressed: _openTerminal,
                    ),
                    LiteTerminalButton(
                      label: '开放平台文档',
                      onPressed: _openDocs,
                    ),
                  ],
                ),
              ],
            ),
          ),
        ),
        if (!_configured) ...<Widget>[
          _NcmField(controller: _appId, label: 'appId', obscure: false),
          _NcmField(controller: _privateKey, label: 'privateKey', obscure: true),
          if (_error.isNotEmpty)
            _buildError(
              context,
              const EdgeInsets.fromLTRB(20, 2, 20, 4),
            ),
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 20),
            child: Align(
              alignment: AlignmentDirectional.centerEnd,
              child: LiteTerminalButton(
                label: _busy ? '配置中…' : '保存并继续',
                primary: true,
                onPressed: _busy ? null : () => _configure(),
              ),
            ),
          ),
        ] else if (!_loggedIn)
          _buildQrSection(context)
        else
          _buildAccountSection(context),
      ],
    );
  }

  Widget _buildQrSection(BuildContext context) {
    final String hint = widget.descriptor.text('scanHint').isNotEmpty
        ? widget.descriptor.text('scanHint')
        : '请使用网易云音乐 App 扫码并确认登录';
    final bool expired = _poll?.status == 'expired';
    final String statusText;
    if (_poll?.status == 'confirmed') {
      statusText = _poll?.message.isEmpty ?? true ? '登录成功' : _poll!.message;
    } else if (expired) {
      statusText = _poll?.message.isEmpty ?? true
          ? '登录会话已结束，请重新生成二维码'
          : _poll!.message;
    } else if (_ticket == null) {
      statusText = '尚未开始扫码登录';
    } else {
      statusText = _poll?.message.isEmpty ?? true ? '等待扫码…' : _poll!.message;
    }
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          const SizedBox(height: 10),
          Center(
            child: Container(
              width: 232,
              padding: const EdgeInsets.all(14),
              color: Colors.white,
              child: expired
                  ? const SizedBox.square(
                      dimension: 200,
                      child: Center(child: Text('二维码已过期')),
                    )
                  : _NcmQr(qrText: _ticket?.qrText ?? ''),
            ),
          ),
          const SizedBox(height: 8),
          Text(
            hint,
            textAlign: TextAlign.center,
            style: TextStyle(color: LitePalette.of(context).muted, fontSize: 11),
          ),
          const SizedBox(height: 6),
          Text(
            statusText,
            textAlign: TextAlign.center,
            style: TextStyle(
              color: _poll?.status == 'confirmed' || expired
                  ? LitePalette.amber
                  : LitePalette.of(context).muted,
              fontSize: 11,
            ),
          ),
          if (_error.isNotEmpty) ...<Widget>[
            const SizedBox(height: 8),
            _buildError(context, EdgeInsets.zero),
          ],
          const SizedBox(height: 12),
          Row(
            children: <Widget>[
              Expanded(
                flex: 3,
                child: LiteTerminalButton(
                  label: _busy ? '处理中…' : '重新生成二维码',
                  primary: true,
                  onPressed: _busy ? null : () => _beginLogin(),
                ),
              ),
              if (_ticket != null) ...<Widget>[
                const SizedBox(width: 8),
                Expanded(
                  flex: 2,
                  child: LiteTerminalButton(
                    label: '取消登录',
                    onPressed: _busy ? null : () => _cancel(),
                  ),
                ),
              ],
            ],
          ),
        ],
      ),
    );
  }

  Widget _buildAccountSection(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: <Widget>[
            Text(
              _status?.nickname.isEmpty ?? true ? '已登录' : _status!.nickname,
              style: TextStyle(
                color: LitePalette.of(context).ink,
                fontSize: 17,
                fontWeight: FontWeight.w600,
              ),
            ),
            const SizedBox(height: 5),
            Text(
              _status?.accountId ?? '',
              style: TextStyle(color: LitePalette.of(context).muted, fontSize: 10),
            ),
            if (_error.isNotEmpty) ...<Widget>[
              const SizedBox(height: 10),
              _buildError(context, EdgeInsets.zero),
            ],
            const SizedBox(height: 16),
            Align(
              alignment: AlignmentDirectional.centerEnd,
              child: LiteTerminalButton(
                label: _busy ? '处理中…' : '退出登录',
                onPressed: _busy ? null : () => _logout(),
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildError(BuildContext context, EdgeInsets padding) => Padding(
    padding: padding,
    child: Text(
      _error,
      key: const ValueKey<String>('ncm-account-error'),
      style: TextStyle(
        color: LitePalette.of(context).ink,
        fontSize: 11,
        fontWeight: FontWeight.w600,
      ),
    ),
  );

  Future<NcmCliStatus?> _refreshStatus() async {
    try {
      final NcmCliStatus status = await widget.port.status();
      if (!mounted) return null;
      setState(() {
        _status = status;
        _error = status.error;
        if (!status.readyForLogin) {
          _ticket = null;
          _poll = null;
        }
      });
      if (status.loggedIn) {
        _stopPoll();
      }
      return status;
    } on Object catch (error) {
      _fail(_messageFor(error, '读取 ncm-cli 状态失败'));
      return null;
    }
  }

  Future<void> _configure() async {
    FocusScope.of(context).unfocus();
    await _guard(() async {
      await widget.port.configure(appId: _appId.text, privateKey: _privateKey.text);
      final NcmCliStatus? status = await _refreshStatus();
      if (!mounted) return;
      if (status == null) {
        if (_error.isEmpty) _fail('读取 ncm-cli 状态失败');
        return;
      }
      if (!status.readyForLogin) {
        throw NcmCliException(
          status.error.trim().isNotEmpty
              ? status.error.trim()
              : 'ncm-cli 配置未生效，请重新填写 appId 和 privateKey',
        );
      }
      await _doBeginLogin();
    });
  }

  Future<void> _beginLogin() async {
    await _guard(_doBeginLogin);
  }

  Future<void> _doBeginLogin() async {
    final NcmLoginTicket ticket = await widget.port.beginLogin();
    if (!mounted) return;
    if (ticket.qrText.trim().isEmpty) {
      throw const NcmCliException('ncm-cli 未返回登录二维码');
    }
    setState(() {
      _ticket = ticket;
      _poll = null;
    });
    _startPoll();
  }

  Future<void> _cancel() async {
    await _guard(() async {
      await widget.port.cancelLogin();
      if (mounted) {
        setState(() => _ticket = null);
      }
    });
    _stopPoll();
  }

  Future<void> _logout() async {
    await _guard(() async {
      await widget.port.logout();
      _ticket = null;
      await _refreshStatus();
    });
  }

  void _startPoll() {
    _pollTimer?.cancel();
    _pollTimer = Timer.periodic(
      Duration(milliseconds: widget.descriptor.loginPollIntervalMs.clamp(500, 60000)),
      (_) => _pollOnce(),
    );
  }

  void _stopPoll() {
    _pollTimer?.cancel();
    _pollTimer = null;
  }

  Future<void> _pollOnce() async {
    final NcmLoginTicket? ticket = _ticket;
    if (ticket == null || _busy) {
      return;
    }
    try {
      final NcmLoginPoll poll = await widget.port.pollLogin(ticket.token);
      if (!mounted || _ticket?.token != ticket.token) return;
      setState(() => _poll = poll);
      if (poll.status == 'confirmed') {
        _stopPoll();
        await _refreshStatus();
      } else if (poll.status == 'expired') {
        _stopPoll();
      }
    } on Object catch (error) {
      if (!mounted || _ticket?.token != ticket.token) return;
      _stopPoll();
      _fail(_messageFor(error, '查询登录状态失败'));
    }
  }

  Future<void> _guard(Future<void> Function() action) async {
    if (_busy) return;
    setState(() {
      _busy = true;
      _error = '';
    });
    try {
      await action();
    } on Object catch (error) {
      _fail(_messageFor(error, 'ncm-cli 操作失败'));
    } finally {
      if (mounted) {
        setState(() => _busy = false);
      }
    }
  }

  String _messageFor(Object error, String fallback) {
    if (error is NcmCliException && error.message.trim().isNotEmpty) {
      return error.message.trim();
    }
    return fallback;
  }

  void _fail(String message) {
    if (mounted) {
      setState(() => _error = message);
    }
  }

  Future<void> _openTerminal() async {
    await Navigator.of(context).push(
      MaterialPageRoute<void>(
        builder: (_) => LiteNcmTerminalPage(
          target: NcmConsoleTarget(
            port: widget.port,
            title: widget.descriptor.text('terminalTitle').isNotEmpty
                ? widget.descriptor.text('terminalTitle')
                : 'ncm-cli 控制台',
          ),
        ),
      ),
    );
    await _refreshStatus();
  }

  Future<void> _openDocs() async {
    final Future<bool> Function(String url)? onOpenUrl = widget.onOpenUrl;
    if (onOpenUrl == null) {
      _fail('当前构建不支持外部链接');
      return;
    }
    try {
      final bool opened = await onOpenUrl(kNcmOpenPlatformDocsUrl);
      if (!opened) {
        _fail('未找到可打开链接的应用');
      }
    } on Object catch (error) {
      _fail('打开文档失败：$error');
    }
  }
}

class _NcmField extends StatelessWidget {
  const _NcmField({required this.controller, required this.label, required this.obscure});

  final TextEditingController controller;
  final String label;
  final bool obscure;

  @override
  Widget build(BuildContext context) => Container(
    margin: const EdgeInsets.fromLTRB(20, 10, 20, 10),
    padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 4),
    decoration: BoxDecoration(
      color: LitePalette.of(context).surface,
      border: Border.all(color: LitePalette.of(context).line, width: .8),
    ),
    child: TextField(
      controller: controller,
      obscureText: obscure,
      keyboardType: obscure ? TextInputType.visiblePassword : TextInputType.text,
      autocorrect: false,
      enableSuggestions: false,
      style: TextStyle(color: LitePalette.of(context).ink),
      decoration: InputDecoration(labelText: label, border: InputBorder.none),
    ),
  );
}

class _NcmQr extends StatelessWidget {
  const _NcmQr({required this.qrText});

  final String qrText;

  @override
  Widget build(BuildContext context) {
    if (qrText.isEmpty) {
      return const SizedBox.square(
        dimension: 200,
        child: Center(child: Text('正在获取二维码…')),
      );
    }
    try {
      final QrImage code = QrImage(
        QrCode(
          payload: QrPayload.fromString(qrText),
          errorCorrectLevel: QrErrorCorrectLevel.medium,
        ),
      );
      return CustomPaint(
        size: const Size.square(200),
        painter: _NcmQrPainter(code),
      );
    } on Exception {
      return const SizedBox.square(
        dimension: 200,
        child: Center(child: Text('二维码生成失败')),
      );
    }
  }
}

class _NcmQrPainter extends CustomPainter {
  const _NcmQrPainter(this.code);

  final QrImage code;

  @override
  void paint(Canvas canvas, Size size) {
    final double cell = (size.shortestSide / (code.moduleCount + 8)).floorToDouble();
    final double inset = ((size.shortestSide - code.moduleCount * cell) / 2).floorToDouble();
    final Paint ink = Paint()..color = Colors.black;
    canvas.drawRect(Offset.zero & size, Paint()..color = Colors.white);
    for (int y = 0; y < code.moduleCount; y += 1) {
      for (int x = 0; x < code.moduleCount; x += 1) {
        if (code.isDark(y, x)) {
          canvas.drawRect(
            Rect.fromLTWH(inset + x * cell, inset + y * cell, cell, cell),
            ink,
          );
        }
      }
    }
  }

  @override
  bool shouldRepaint(covariant _NcmQrPainter oldDelegate) => false;
}
