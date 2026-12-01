import 'dart:async';

import 'package:flutter/material.dart';

import '../../plugin/plugin_manager.dart';
import '../../plugin/plugin_models.dart';
import '../app/lite_theme.dart';
import '../widgets/lite_controls.dart';

/// Full counterpart: `lib/basic/basic_plugins_portrait.dart`.
/// The marketplace and installed state come from the same PluginManager.
class LitePluginsPage extends StatefulWidget {
  const LitePluginsPage({
    super.key,
    required this.manager,
    required this.onPlugin,
  });

  final PluginManager manager;
  final ValueChanged<String> onPlugin;

  @override
  State<LitePluginsPage> createState() => _LitePluginsPageState();
}

class _LitePluginsPageState extends State<LitePluginsPage> {
  @override
  void initState() {
    super.initState();
    _scheduleInitialRefresh();
  }

  @override
  void didUpdateWidget(LitePluginsPage oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.manager != oldWidget.manager) _scheduleInitialRefresh();
  }

  void _scheduleInitialRefresh() {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      final PluginManager manager = widget.manager;
      if (!manager.loading && manager.market.isEmpty) {
        unawaited(manager.refreshMarket());
      }
    });
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: widget.manager,
    builder: (BuildContext context, Widget? child) {
      final PluginSnapshot state = widget.manager.snapshot();
      final Set<String> installedIds = state.installed
          .map((InstalledPlugin plugin) => plugin.id)
          .toSet();
      return RefreshIndicator(
        onRefresh: widget.manager.refreshMarket,
        child: ListView(
          key: const PageStorageKey<String>('lite-plugins'),
          physics: const BouncingScrollPhysics(
            parent: AlwaysScrollableScrollPhysics(),
          ),
          padding: EdgeInsets.zero,
          children: <Widget>[
            LitePageHeading(
              title: '插件管理',
              index: 'PL',
              caption: 'PLUGINS / 扩展终端',
              trailing: InkWell(
                onTap: state.loading ? null : widget.manager.refreshMarket,
                child: Padding(
                  padding: const EdgeInsets.all(8),
                  child: LiteIcon(
                    LiteGlyph.refresh,
                    size: 20,
                    color: state.loading
                        ? LitePalette.of(context).muted
                        : LitePalette.of(context).ink,
                  ),
                ),
              ),
            ),
            if (state.status.isNotEmpty)
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
                child: Text(
                  state.status,
                  style: TextStyle(
                    color: LitePalette.of(context).muted,
                    fontSize: 10,
                  ),
                ),
              ),
            if (state.loading)
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: LinearProgressIndicator(
                  color: LitePalette.amber,
                  backgroundColor: LitePalette.of(context).line,
                ),
              ),
            if (state.progress.installing)
              Padding(
                padding: const EdgeInsets.all(20),
                child: _InstallProgress(progress: state.progress),
              ),
            if (state.message.isNotEmpty)
              Padding(
                padding: const EdgeInsets.fromLTRB(20, 12, 20, 0),
                child: Text(state.message),
              ),
            const LiteSectionHeading(
              index: '01',
              title: '已安装',
              caption: 'INSTALLED',
            ),
            if (state.installed.isEmpty)
              _notice(context, '暂无已安装插件')
            else
              for (final InstalledPlugin plugin in state.installed)
                LiteSettingRow(
                  title: plugin.name,
                  subtitle:
                      '${plugin.version} · ${plugin.enabled ? '已启用' : '已禁用'}',
                  value: plugin.updateAvailable ? '可更新' : '详情',
                  icon: plugin.updateAvailable
                      ? LiteGlyph.download
                      : LiteGlyph.chevronRight,
                  onTap: () => widget.onPlugin(plugin.id),
                ),
            const LiteSectionHeading(
              index: '02',
              title: '插件市场',
              caption: 'MARKETPLACE',
            ),
            for (final MarketPluginEntry plugin in state.market)
              if (!installedIds.contains(plugin.id))
                LiteSettingRow(
                  title: plugin.label,
                  subtitle: plugin.description,
                  value: plugin.version,
                  onTap: () => widget.onPlugin(plugin.id),
                ),
            const SizedBox(height: 24),
          ],
        ),
      );
    },
  );

  static Widget _notice(BuildContext context, String text) => Padding(
    padding: const EdgeInsets.fromLTRB(20, 12, 20, 4),
    child: Text(
      text,
      style: TextStyle(color: LitePalette.of(context).muted, fontSize: 11),
    ),
  );
}

class LitePluginDetailPage extends StatefulWidget {
  const LitePluginDetailPage({
    super.key,
    required this.manager,
    required this.pluginId,
    required this.onBack,
  });

  final PluginManager manager;
  final String pluginId;
  final VoidCallback onBack;

  @override
  State<LitePluginDetailPage> createState() => _LitePluginDetailPageState();
}

class _LitePluginDetailPageState extends State<LitePluginDetailPage> {
  bool _busy = false;

  Future<void> _run(
    Future<String> Function() action, {
    bool close = false,
  }) async {
    if (_busy) return;
    setState(() => _busy = true);
    try {
      final String result = await action();
      if (!mounted) return;
      if (result.isNotEmpty) {
        ScaffoldMessenger.of(context)
            .showSnackBar(SnackBar(content: Text(result)));
      } else if (close) {
        widget.onBack();
      }
    } on Exception {
      if (mounted) {
        ScaffoldMessenger.of(context)
            .showSnackBar(const SnackBar(content: Text('插件操作失败，请重试')));
      }
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  Future<void> _confirmUninstall(InstalledPlugin plugin) async {
    final bool confirmed =
        await showLiteDialog<bool>(
          context: context,
          title: '卸载插件',
          child: Text('确认卸载 ${plugin.name}？'),
          actions: const <LiteDialogAction<bool>>[
            LiteDialogAction<bool>('取消', false),
            LiteDialogAction<bool>('确认卸载', true, primary: true),
          ],
        ) ??
        false;
    if (!mounted || !confirmed) return;
    await _run(() => widget.manager.uninstall(plugin.id), close: true);
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: widget.manager,
    builder: (BuildContext context, Widget? child) {
      final PluginManager manager = widget.manager;
      final PluginSnapshot state = manager.snapshot();
      final String id = widget.pluginId;
      final InstalledPlugin? installed = state.installedById(id);
      final MarketPluginEntry? market = state.marketById(id);
      final String title = installed?.name ?? market?.label ?? id;
      final String version = installed?.version ?? market?.version ?? '';
      final String publisher =
          installed?.manifest.publisher ?? market?.publisher ?? '';
      final String license =
          installed?.manifest.license ?? market?.license ?? '';
      final List<String> capabilities =
          installed?.manifest.capabilities ?? const <String>[];
      final bool busy = _busy || state.progress.installing;
      return ListView(
        key: PageStorageKey<String>('lite-plugin-$id'),
        padding: EdgeInsets.zero,
        children: <Widget>[
          LitePageHeading(
            title: title,
            index: 'PL',
            caption: 'PLUGIN / $id',
            trailing: InkWell(
              onTap: widget.onBack,
              child: Padding(
                padding: const EdgeInsets.all(8),
                child: LiteIcon(
                  LiteGlyph.back,
                  size: 20,
                  color: LitePalette.of(context).ink,
                ),
              ),
            ),
          ),
          if (installed == null && market == null)
            Padding(
              padding: const EdgeInsets.all(20),
              child: Text(
                '此插件暂无详情',
                style: TextStyle(color: LitePalette.of(context).muted),
              ),
            ),
          if (version.isNotEmpty) LiteSettingRow(title: '版本', value: version),
          if (publisher.isNotEmpty)
            LiteSettingRow(title: '发布者', value: publisher),
          if (license.isNotEmpty) LiteSettingRow(title: '许可', value: license),
          if (market != null && market.description.isNotEmpty)
            LiteSettingRow(title: '说明', value: market.description),
          if (capabilities.isNotEmpty)
            LiteSettingRow(title: '功能', value: capabilities.join(' · ')),
          if (installed != null)
            LiteSettingRow(
              title: '启用插件',
              value: installed.enabled ? '已启用' : '已禁用',
              control: LiteChoiceBox(
                label: installed.enabled ? '关闭' : '开启',
                selected: installed.enabled,
                onTap: busy
                    ? () {}
                    : () => _run(() async {
                        await manager.setEnabled(id, !installed.enabled);
                        return '';
                      }),
              ),
            ),
          if (state.progress.installing && state.progress.id == id)
            Padding(
              padding: const EdgeInsets.all(20),
              child: _InstallProgress(progress: state.progress),
            ),
          Padding(
            padding: const EdgeInsets.all(20),
            child: Wrap(
              spacing: 8,
              runSpacing: 8,
              children: <Widget>[
                if (market != null &&
                    (installed == null || installed.updateAvailable))
                  LiteTerminalButton(
                    label: installed == null ? '安装' : '更新至 ${market.version}',
                    primary: true,
                    icon: LiteGlyph.download,
                    onPressed: busy
                        ? null
                        : () => _run(() => manager.install(id)),
                  ),
                if (installed != null && manager.hasRollback(id))
                  LiteTerminalButton(
                    label: '回滚',
                    onPressed: busy
                        ? null
                        : () => _run(() => manager.rollback(id)),
                  ),
                if (installed?.userInstalled == true)
                  LiteTerminalButton(
                    label: '卸载',
                    onPressed: busy
                        ? null
                        : () => _confirmUninstall(installed!),
                  ),
              ],
            ),
          ),
          if (state.message.isNotEmpty)
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 0, 20, 20),
              child: Text(state.message),
            ),
        ],
      );
    },
  );
}

class _InstallProgress extends StatelessWidget {
  const _InstallProgress({required this.progress});

  final PluginInstallProgress progress;

  @override
  Widget build(BuildContext context) => Column(
    crossAxisAlignment: CrossAxisAlignment.stretch,
    children: <Widget>[
      LinearProgressIndicator(
        color: LitePalette.amber,
        backgroundColor: LitePalette.of(context).line,
        value: progress.filesTotal == 0
            ? null
            : progress.progress.clamp(0, 1).toDouble(),
      ),
      const SizedBox(height: 8),
      Text(
        '正在安装 ${progress.id} · ${progress.filesDone}/${progress.filesTotal}',
        style: TextStyle(color: LitePalette.of(context).muted, fontSize: 10),
      ),
      if (progress.file.isNotEmpty)
        Text(
          progress.file,
          maxLines: 1,
          overflow: TextOverflow.ellipsis,
          style: TextStyle(color: LitePalette.of(context).muted, fontSize: 9),
        ),
    ],
  );
}
