import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import '../app/lite_theme.dart';
import '../audio/widgets/lite_audio_controls.dart';
import '../status_bar_lyrics/status_bar_lyrics_platform.dart';
import '../widgets/lite_controls.dart';
import '../widgets/lite_frosted.dart';

/// 状态栏歌词独立 Activity 的设置页。
class StatusBarLyricsPage extends StatefulWidget {
  const StatusBarLyricsPage({super.key, required this.port});

  final StatusBarLyricsPort port;

  @override
  State<StatusBarLyricsPage> createState() => _StatusBarLyricsPageState();
}

class _StatusBarLyricsPageState extends State<StatusBarLyricsPage> {
  StatusBarLyricsConfig _config = const StatusBarLyricsConfig();
  StatusBarLyricsConfig _confirmed = const StatusBarLyricsConfig();
  StreamSubscription<StatusBarLyricsConfig>? _subscription;
  bool _loading = true;
  bool _busy = false;
  int _saveGeneration = 0;
  String? _error;

  @override
  void initState() {
    super.initState();
    _subscription = widget.port.configChanges.listen(
      _onRemoteConfig,
      onError: (Object _, StackTrace _) {
        // 事件流不可用不阻塞显式 getConfig/setConfig 调用。
      },
    );
    unawaited(_load());
  }

  @override
  void dispose() {
    unawaited(_subscription?.cancel());
    super.dispose();
  }

  Future<void> _load() async {
    if (mounted) {
      setState(() {
        _loading = true;
        _error = null;
      });
    }
    try {
      final StatusBarLyricsConfig config = await widget.port.readConfig();
      if (!mounted) return;
      setState(() {
        _config = config;
        _confirmed = config;
        _loading = false;
      });
    } on Object catch (error) {
      if (!mounted) return;
      setState(() {
        _loading = false;
        _error = '读取状态栏歌词设置失败：${statusBarLyricsErrorText(error)}';
      });
    }
  }

  void _onRemoteConfig(StatusBarLyricsConfig config) {
    if (!mounted || _loading || _busy) return;
    if (config == _confirmed && config == _config) return;
    setState(() {
      _config = config;
      _confirmed = config;
    });
  }

  Future<void> _toggle(bool value) async {
    if (_busy || _loading) return;
    setState(() {
      _busy = true;
      _error = null;
    });
    try {
      final StatusBarLyricsConfig config = await widget.port.setEnabled(value);
      if (!mounted) return;
      setState(() {
        _busy = false;
        _config = config;
        _confirmed = config;
      });
    } on Object catch (error) {
      if (!mounted) return;
      setState(() {
        _busy = false;
        _error =
            '${value ? '无法开启' : '无法关闭'}状态栏歌词：'
            '${statusBarLyricsErrorText(error)}';
      });
    }
  }

  void _setDraft(StatusBarLyricsConfig draft) {
    setState(() {
      _config = draft;
      _error = null;
    });
  }

  Future<void> _commitDraft(StatusBarLyricsConfig draft) async {
    final int generation = ++_saveGeneration;
    try {
      final StatusBarLyricsConfig updated = await widget.port.updateConfig(
        x: draft.x,
        y: draft.y,
        widthPercent: draft.widthPercent,
        fontSize: draft.fontSize,
        textColor: draft.textColor,
        textOpacityPercent: draft.textOpacityPercent,
        backgroundColor: draft.backgroundColor,
        backgroundOpacityPercent: draft.backgroundOpacityPercent,
      );
      if (!mounted || generation != _saveGeneration) return;
      setState(() {
        _config = updated;
        _confirmed = updated;
      });
    } on Object catch (error) {
      if (!mounted || generation != _saveGeneration) return;
      setState(() {
        _config = _confirmed;
        _error = '保存状态栏歌词设置失败：${statusBarLyricsErrorText(error)}';
      });
    }
  }

  StatusBarLyricsConfig _draftWithWidth(int widthPercent) {
    final double width = widthPercent
        .clamp(_config.minWidthPercent, _config.maxWidthPercent)
        .toDouble();
    final double overlayWidth = _config.screenWidth * width / 100;
    final double maxX = math.max(0.0, (_config.screenWidth - overlayWidth) / 2);
    return _config.copyWith(
      widthPercent: width.round(),
      overlayWidth: overlayWidth,
      maxX: maxX,
      x: _config.x.clamp(-maxX, maxX).toDouble(),
    );
  }

  Future<void> _pickColor(
    BuildContext context, {
    required bool background,
  }) async {
    final int initialColor = background
        ? _config.backgroundColor
        : _config.textColor;
    int draftColor = initialColor;
    final int? action = await showLiteDialog<int>(
      context: context,
      title: background ? '背景遮罩颜色' : '文字颜色',
      child: StatefulBuilder(
        builder: (BuildContext _, StateSetter setDialogState) =>
            _ColorPickerBody(
              color: draftColor,
              onChanged: (int color) {
                setDialogState(() => draftColor = color);
              },
            ),
      ),
      actions: const <LiteDialogAction<int>>[
        LiteDialogAction<int>('取消', _colorPickerCancel),
        LiteDialogAction<int>('确定', _colorPickerConfirm, primary: true),
      ],
    );
    if (action != _colorPickerConfirm || !mounted) return;
    final StatusBarLyricsConfig draft = background
        ? _config.copyWith(backgroundColor: draftColor)
        : _config.copyWith(textColor: draftColor);
    _setDraft(draft);
    unawaited(_commitDraft(draft));
  }

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final double maxX = math.max(0.0, _config.maxX);
    final double maxY = math.max(
      0.0,
      math.min(
        _config.maxY,
        _config.screenHeight * statusBarLyricsMaxYPercent / 100,
      ),
    );
    final bool canEditX = maxX > 0;
    final bool canEditY = maxY > 0;
    final double xMin = canEditX ? -maxX : 0;
    final double xMax = canEditX ? maxX : 1;
    final double yMax = canEditY ? maxY : 1;
    final double clampedX = _config.x.clamp(-maxX, maxX).toDouble();
    final double clampedY = _config.y.clamp(0, maxY).toDouble();
    return Scaffold(
      backgroundColor: palette.paper,
      body: SafeArea(
        bottom: false,
        child: ListView(
          key: const PageStorageKey<String>('status-bar-lyrics-settings'),
          physics: const AlwaysScrollableScrollPhysics(
            parent: LiteScrollPhysics(),
          ),
          padding: const EdgeInsets.only(bottom: liteDetailBottomInset),
          children: <Widget>[
            LitePageHeading(
              title: '状态栏歌词',
              index: 'LY',
              caption: 'STATUS BAR LYRICS',
              trailing: Semantics(
                button: true,
                label: '返回',
                child: InkWell(
                  key: const ValueKey<String>('status-bar-lyrics-back'),
                  onTap: () => SystemNavigator.pop(),
                  child: Padding(
                    padding: const EdgeInsets.all(6),
                    child: LiteIcon(
                      LiteGlyph.back,
                      size: 20,
                      color: palette.ink,
                    ),
                  ),
                ),
              ),
            ),
            if (_loading)
              const Padding(
                padding: EdgeInsets.symmetric(vertical: 72),
                child: Center(
                  child: SizedBox.square(
                    dimension: 26,
                    child: CircularProgressIndicator(strokeWidth: 2),
                  ),
                ),
              )
            else ...<Widget>[
              if (_error case final String error) _buildErrorLine(error),
              if (_error != null)
                Padding(
                  padding: const EdgeInsets.fromLTRB(20, 0, 20, 8),
                  child: Align(
                    alignment: Alignment.centerLeft,
                    child: LiteTerminalButton(label: '重新读取', onPressed: _load),
                  ),
                ),
              const LiteSectionHeading(
                index: '01',
                title: '启用',
                caption: 'ENABLE',
              ),
              _buildEnableCard(),
              const LiteSectionHeading(
                index: '02',
                title: '位置与尺寸',
                caption: 'POSITION / SIZE',
              ),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: LiteSurfaceCard(
                  child: Column(
                    children: <Widget>[
                      LiteAudioSliderRow(
                        key: const ValueKey<String>('status-bar-lyrics-x-row'),
                        title: 'X',
                        valueLabel: _xLabel(clampedX),
                        sliderKey: const ValueKey<String>(
                          'status-bar-lyrics-x-slider',
                        ),
                        value: clampedX,
                        min: xMin,
                        max: xMax,
                        divisions: canEditX
                            ? math.max(1, (maxX * 2).round())
                            : 1,
                        onChanged: canEditX
                            ? (double value) {
                                _setDraft(
                                  _config.copyWith(
                                    x: value.clamp(-maxX, maxX).roundToDouble(),
                                  ),
                                );
                              }
                            : null,
                        onChangeEnd: canEditX
                            ? (double value) {
                                final StatusBarLyricsConfig draft = _config
                                    .copyWith(
                                      x: value
                                          .clamp(-maxX, maxX)
                                          .roundToDouble(),
                                    );
                                _setDraft(draft);
                                unawaited(_commitDraft(draft));
                              }
                            : null,
                      ),
                      LiteAudioSliderRow(
                        key: const ValueKey<String>('status-bar-lyrics-y-row'),
                        title: 'Y',
                        valueLabel: _yLabel(clampedY),
                        sliderKey: const ValueKey<String>(
                          'status-bar-lyrics-y-slider',
                        ),
                        min: 0,
                        max: yMax,
                        divisions: canEditY ? math.max(1, maxY.round()) : 1,
                        value: clampedY,
                        onChanged: canEditY
                            ? (double value) {
                                _setDraft(
                                  _config.copyWith(
                                    y: value.clamp(0, maxY).roundToDouble(),
                                  ),
                                );
                              }
                            : null,
                        onChangeEnd: canEditY
                            ? (double value) {
                                final StatusBarLyricsConfig draft = _config
                                    .copyWith(
                                      y: value.clamp(0, maxY).roundToDouble(),
                                    );
                                _setDraft(draft);
                                unawaited(_commitDraft(draft));
                              }
                            : null,
                      ),
                      LiteAudioSliderRow(
                        key: const ValueKey<String>(
                          'status-bar-lyrics-width-row',
                        ),
                        title: '宽度',
                        valueLabel: '${_config.widthPercent}%',
                        sliderKey: const ValueKey<String>(
                          'status-bar-lyrics-width-slider',
                        ),
                        min: _config.minWidthPercent.toDouble(),
                        max: _config.maxWidthPercent.toDouble(),
                        divisions:
                            _config.maxWidthPercent - _config.minWidthPercent,
                        value: _config.widthPercent
                            .clamp(
                              _config.minWidthPercent,
                              _config.maxWidthPercent,
                            )
                            .toDouble(),
                        onChanged: (double value) {
                          _setDraft(_draftWithWidth(value.round()));
                        },
                        onChangeEnd: (double value) {
                          final StatusBarLyricsConfig draft = _draftWithWidth(
                            value.round(),
                          );
                          _setDraft(draft);
                          unawaited(_commitDraft(draft));
                        },
                      ),
                      LiteAudioSliderRow(
                        key: const ValueKey<String>(
                          'status-bar-lyrics-font-row',
                        ),
                        title: '字号',
                        valueLabel: '${_config.fontSize.round()} sp',
                        sliderKey: const ValueKey<String>(
                          'status-bar-lyrics-font-slider',
                        ),
                        min: _config.minFontSize,
                        max: _config.maxFontSize,
                        divisions: (_config.maxFontSize - _config.minFontSize)
                            .round(),
                        value: _config.fontSize
                            .clamp(_config.minFontSize, _config.maxFontSize)
                            .toDouble(),
                        onChanged: (double value) {
                          _setDraft(
                            _config.copyWith(fontSize: value.roundToDouble()),
                          );
                        },
                        onChangeEnd: (double value) {
                          final StatusBarLyricsConfig draft = _config.copyWith(
                            fontSize: value.roundToDouble(),
                          );
                          _setDraft(draft);
                          unawaited(_commitDraft(draft));
                        },
                      ),
                    ],
                  ),
                ),
              ),
              const LiteSectionHeading(
                index: '03',
                title: '颜色与遮罩',
                caption: 'COLOR / MASK',
              ),
              Padding(
                padding: const EdgeInsets.symmetric(horizontal: 20),
                child: LiteSurfaceCard(
                  child: Column(
                    children: <Widget>[
                      _ColorSettingRow(
                        rowKey: const ValueKey<String>(
                          'status-bar-lyrics-text-color-row',
                        ),
                        label: '文字颜色',
                        color: _config.textColor,
                        valueText: _formatColorHex(_config.textColor),
                        onTap: () => _pickColor(context, background: false),
                      ),
                      LiteAudioSliderRow(
                        key: const ValueKey<String>(
                          'status-bar-lyrics-text-opacity-row',
                        ),
                        title: '文字不透明度',
                        valueLabel: '${_config.textOpacityPercent}%',
                        sliderKey: const ValueKey<String>(
                          'status-bar-lyrics-text-opacity-slider',
                        ),
                        min: 0,
                        max: 100,
                        divisions: 100,
                        value: _config.textOpacityPercent
                            .clamp(0, 100)
                            .toDouble(),
                        onChanged: (double value) {
                          _setDraft(
                            _config.copyWith(textOpacityPercent: value.round()),
                          );
                        },
                        onChangeEnd: (double value) {
                          final StatusBarLyricsConfig draft = _config.copyWith(
                            textOpacityPercent: value.round(),
                          );
                          _setDraft(draft);
                          unawaited(_commitDraft(draft));
                        },
                      ),
                      _ColorSettingRow(
                        rowKey: const ValueKey<String>(
                          'status-bar-lyrics-background-color-row',
                        ),
                        label: '背景遮罩颜色',
                        color: _config.backgroundColor,
                        valueText: _formatColorHex(_config.backgroundColor),
                        onTap: () => _pickColor(context, background: true),
                      ),
                      LiteAudioSliderRow(
                        key: const ValueKey<String>(
                          'status-bar-lyrics-background-opacity-row',
                        ),
                        title: '遮罩不透明度',
                        valueLabel: '${_config.backgroundOpacityPercent}%',
                        sliderKey: const ValueKey<String>(
                          'status-bar-lyrics-background-opacity-slider',
                        ),
                        min: 0,
                        max: 100,
                        divisions: 100,
                        value: _config.backgroundOpacityPercent
                            .clamp(0, 100)
                            .toDouble(),
                        onChanged: (double value) {
                          _setDraft(
                            _config.copyWith(
                              backgroundOpacityPercent: value.round(),
                            ),
                          );
                        },
                        onChangeEnd: (double value) {
                          final StatusBarLyricsConfig draft = _config.copyWith(
                            backgroundOpacityPercent: value.round(),
                          );
                          _setDraft(draft);
                          unawaited(_commitDraft(draft));
                        },
                      ),
                    ],
                  ),
                ),
              ),
            ],
          ],
        ),
      ),
    );
  }

  Widget _buildEnableCard() {
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 20),
      child: LiteSurfaceCard(
        accent: _config.enabled,
        child: LiteAudioToggleRow(
          key: const ValueKey<String>('status-bar-lyrics-enabled-toggle'),
          title: '启用状态栏歌词',
          subtitle: 'STATUS BAR LYRICS',
          description: _busy ? '正在等待悬浮窗权限申请返回…' : '',
          value: _config.enabled,
          enabled: !_busy && !_loading,
          last: true,
          onChanged: _toggle,
        ),
      ),
    );
  }

  Widget _buildErrorLine(String error) {
    final LitePalette palette = LitePalette.of(context);
    const Color danger = Color(0xffb84335);
    return Semantics(
      liveRegion: true,
      label: error,
      child: Container(
        key: const ValueKey<String>('status-bar-lyrics-error'),
        margin: const EdgeInsets.fromLTRB(20, 0, 20, 8),
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 9),
        decoration: BoxDecoration(
          color: palette.surface,
          border: Border(
            left: BorderSide(color: danger, width: 2),
            top: BorderSide(color: palette.line, width: .7),
            right: BorderSide(color: palette.line, width: .7),
            bottom: BorderSide(color: palette.line, width: .7),
          ),
        ),
        child: Text(
          error,
          key: const ValueKey<String>('status-bar-lyrics-error-message'),
          style: TextStyle(color: palette.ink, fontSize: 10, height: 1.5),
        ),
      ),
    );
  }

  static String _xLabel(double value) {
    final int rounded = value.round();
    if (rounded == 0) return '0 dp · 居中';
    return '${rounded > 0 ? '+' : ''}$rounded dp';
  }

  static String _yLabel(double value) {
    final int rounded = value.round();
    if (rounded == 0) return '0 dp · 顶部';
    return '$rounded dp';
  }
}

const int _colorPickerCancel = -1;
const int _colorPickerConfirm = -2;
const List<int> _lyricColorPresets = <int>[
  0x000000,
  0xFFFFFF,
  0x808080,
  0xFF3B30,
  0xFF9500,
  0xC79B39,
  0x34C759,
  0x00C7BE,
  0x007AFF,
  0x5856D6,
  0xAF52DE,
  0xFF2D55,
];

String _formatColorHex(int color) =>
    '#${(color & 0xFFFFFF).toRadixString(16).padLeft(6, '0').toUpperCase()}';

int _composeRgb(int red, int green, int blue) =>
    ((red & 0xFF) << 16) | ((green & 0xFF) << 8) | (blue & 0xFF);

class _ColorSettingRow extends StatelessWidget {
  const _ColorSettingRow({
    required this.rowKey,
    required this.label,
    required this.color,
    required this.valueText,
    required this.onTap,
  });

  final Key rowKey;
  final String label;
  final int color;
  final String valueText;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return InkWell(
      key: rowKey,
      onTap: onTap,
      child: Padding(
        padding: const EdgeInsets.symmetric(vertical: 8),
        child: Row(
          children: <Widget>[
            Expanded(
              child: Text(
                label,
                style: TextStyle(
                  color: palette.ink,
                  fontSize: 12,
                  fontWeight: FontWeight.w600,
                ),
              ),
            ),
            Container(
              width: 20,
              height: 20,
              decoration: BoxDecoration(
                color: Color(0xFF000000 | (color & 0xFFFFFF)),
                border: Border.all(color: palette.line, width: .8),
              ),
            ),
            const SizedBox(width: 8),
            Text(
              valueText,
              style: TextStyle(
                color: palette.ink,
                fontSize: 10,
                fontWeight: FontWeight.w600,
                fontFeatures: const <FontFeature>[FontFeature.tabularFigures()],
              ),
            ),
            const SizedBox(width: 6),
            LiteIcon(LiteGlyph.chevronRight, size: 14, color: palette.muted),
          ],
        ),
      ),
    );
  }
}

class _ColorPickerBody extends StatelessWidget {
  const _ColorPickerBody({required this.color, required this.onChanged});

  final int color;
  final ValueChanged<int> onChanged;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    final int red = (color >> 16) & 0xFF;
    final int green = (color >> 8) & 0xFF;
    final int blue = color & 0xFF;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: <Widget>[
        Row(
          children: <Widget>[
            Container(
              key: const ValueKey<String>('status-bar-lyrics-color-preview'),
              width: 48,
              height: 48,
              decoration: BoxDecoration(
                color: Color(0xFF000000 | (color & 0xFFFFFF)),
                border: Border.all(color: palette.line, width: .8),
              ),
            ),
            const SizedBox(width: 12),
            Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: <Widget>[
                Text(
                  _formatColorHex(color),
                  style: TextStyle(
                    color: palette.ink,
                    fontSize: 15,
                    fontWeight: FontWeight.w700,
                  ),
                ),
                const SizedBox(height: 3),
                Text(
                  'RGB $red, $green, $blue',
                  style: TextStyle(color: palette.muted, fontSize: 10),
                ),
              ],
            ),
          ],
        ),
        const SizedBox(height: 16),
        Text(
          '常用颜色',
          style: TextStyle(
            color: palette.muted,
            fontSize: 10,
            fontWeight: FontWeight.w600,
          ),
        ),
        const SizedBox(height: 8),
        Wrap(
          spacing: 8,
          runSpacing: 8,
          children: <Widget>[
            for (final int preset in _lyricColorPresets)
              _ColorSwatch(
                color: preset,
                selected: preset == (color & 0xFFFFFF),
                onTap: () => onChanged(preset),
              ),
          ],
        ),
        const SizedBox(height: 10),
        LiteAudioSliderRow(
          title: '红 R',
          valueLabel: '$red',
          sliderKey: const ValueKey<String>(
            'status-bar-lyrics-color-red-slider',
          ),
          min: 0,
          max: 255,
          divisions: 255,
          value: red.toDouble(),
          onChanged: (double value) {
            onChanged(_composeRgb(value.round(), green, blue));
          },
          onChangeEnd: null,
        ),
        LiteAudioSliderRow(
          title: '绿 G',
          valueLabel: '$green',
          sliderKey: const ValueKey<String>(
            'status-bar-lyrics-color-green-slider',
          ),
          min: 0,
          max: 255,
          divisions: 255,
          value: green.toDouble(),
          onChanged: (double value) {
            onChanged(_composeRgb(red, value.round(), blue));
          },
          onChangeEnd: null,
        ),
        LiteAudioSliderRow(
          title: '蓝 B',
          valueLabel: '$blue',
          sliderKey: const ValueKey<String>(
            'status-bar-lyrics-color-blue-slider',
          ),
          min: 0,
          max: 255,
          divisions: 255,
          value: blue.toDouble(),
          onChanged: (double value) {
            onChanged(_composeRgb(red, green, value.round()));
          },
          onChangeEnd: null,
        ),
      ],
    );
  }
}

class _ColorSwatch extends StatelessWidget {
  const _ColorSwatch({
    required this.color,
    required this.selected,
    required this.onTap,
  });

  final int color;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final LitePalette palette = LitePalette.of(context);
    return Semantics(
      button: true,
      selected: selected,
      label: '颜色 ${_formatColorHex(color)}',
      child: InkWell(
        key: ValueKey<String>(
          'status-bar-lyrics-color-preset-${_formatColorHex(color).substring(1)}',
        ),
        onTap: onTap,
        child: Container(
          width: 32,
          height: 32,
          decoration: BoxDecoration(
            color: Color(0xFF000000 | (color & 0xFFFFFF)),
            border: Border.all(
              color: selected ? LitePalette.amber : palette.line,
              width: selected ? 2.4 : .8,
            ),
          ),
        ),
      ),
    );
  }
}
