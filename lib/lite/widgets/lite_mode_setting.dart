import 'dart:async';

import 'package:flutter/material.dart';

import '../../core/mode/mode_settings_controller.dart';
import '../../core/mode/mode_store.dart';
import '../app/lite_theme.dart';
import 'lite_controls.dart';

/// Full counterpart: `lib/basic/basic_mode_setting.dart`.
class LiteModeSetting extends StatefulWidget {
  const LiteModeSetting({this.store = const AndroidModeStore(), super.key});

  final ModeStore store;

  @override
  State<LiteModeSetting> createState() => _LiteModeSettingState();
}

class _LiteModeSettingState extends State<LiteModeSetting> {
  late final ModeSettingsController _settings;

  @override
  void initState() {
    super.initState();
    _settings = ModeSettingsController(
      runningMode: RhineMode.lite,
      store: widget.store,
    );
    unawaited(_settings.load());
  }

  @override
  void dispose() {
    _settings.dispose();
    super.dispose();
  }

  Future<void> _choose() async {
    final String? selected = await showLiteDialog<String>(
      context: context,
      title: '模式切换',
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          for (final RhineMode mode in RhineMode.values)
            Padding(
              padding: const EdgeInsets.only(bottom: 8),
              child: LiteChoiceBox(
                label: modeLabel(mode),
                selected: mode == _settings.storedMode,
                onTap: () => Navigator.pop(context, mode.name),
              ),
            ),
        ],
      ),
      actions: const <LiteDialogAction<String>>[
        LiteDialogAction<String>('取消', ''),
      ],
    );
    if (selected == null || selected.isEmpty || !mounted) return;
    final RhineMode mode = selected == RhineMode.full.name
        ? RhineMode.full
        : RhineMode.lite;
    final bool saved = await _settings.select(mode);
    if (!mounted) return;
    ScaffoldMessenger.of(context)
      ..hideCurrentSnackBar()
      ..showSnackBar(
        SnackBar(content: Text(saved ? modeRestartHint : '未保存模式，请重试。')),
      );
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: _settings,
    builder: (BuildContext context, Widget? child) {
      final RhineMode? stored = _settings.storedMode;
      final LitePalette palette = LitePalette.of(context);
      final String value = _settings.retryRead
          ? '读取失败'
          : _settings.busy
          ? '读取中'
          : modeLabel(stored ?? RhineMode.lite);
      return Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: <Widget>[
          LiteSettingRow(
            title: '模式切换',
            subtitle: _settings.restartNeeded ? '完全退出后从桌面图标冷启生效' : '当前会话保持行动模式',
            value: value,
            icon: _settings.retryRead
                ? LiteGlyph.refresh
                : LiteGlyph.chevronRight,
            onTap: _settings.busy
                ? null
                : _settings.retryRead
                ? _settings.load
                : _settings.canChoose
                ? _choose
                : null,
          ),
          if (_settings.retryRead)
            Padding(
              padding: const EdgeInsets.fromLTRB(20, 10, 20, 0),
              child: Text(
                '无法读取已保存的模式。请重试。',
                style: TextStyle(color: palette.muted, fontSize: 10),
              ),
            ),
        ],
      );
    },
  );
}
