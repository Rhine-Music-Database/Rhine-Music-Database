import 'dart:async';

import 'package:flutter/services.dart';

const String statusBarLyricsChannelName =
    'rhine.music.database/status_bar_lyrics';
const String statusBarLyricsEventChannelName =
    'rhine.music.database/status_bar_lyrics/events';
const int statusBarLyricsMinWidthPercent = 10;
const int statusBarLyricsMaxWidthPercent = 100;
const double statusBarLyricsMinFontSize = 10;
const double statusBarLyricsMaxFontSize = 36;
const int statusBarLyricsDefaultWidthPercent = 70;
const double statusBarLyricsDefaultFontSize = 16;
const int statusBarLyricsDefaultTextColor = 0x000000;
const int statusBarLyricsDefaultTextOpacityPercent = 100;
const int statusBarLyricsDefaultBackgroundColor = 0xFFFFFF;
const int statusBarLyricsDefaultBackgroundOpacityPercent = 0;
const int statusBarLyricsMaxYPercent = 10;

/// 状态栏歌词配置与当前屏幕可移动范围（空间单位均为 dp，字号为 sp）。
class StatusBarLyricsConfig {
  const StatusBarLyricsConfig({
    this.enabled = false,
    this.permissionGranted = false,
    this.x = 0,
    this.y = 0,
    this.widthPercent = statusBarLyricsDefaultWidthPercent,
    this.fontSize = statusBarLyricsDefaultFontSize,
    this.textColor = statusBarLyricsDefaultTextColor,
    this.textOpacityPercent = statusBarLyricsDefaultTextOpacityPercent,
    this.backgroundColor = statusBarLyricsDefaultBackgroundColor,
    this.backgroundOpacityPercent =
        statusBarLyricsDefaultBackgroundOpacityPercent,
    this.screenWidth = 400,
    this.screenHeight = 800,
    this.overlayWidth = 280,
    this.overlayHeight = 28,
    this.maxX = 60,
    this.maxY = 80,
    this.minWidthPercent = statusBarLyricsMinWidthPercent,
    this.maxWidthPercent = statusBarLyricsMaxWidthPercent,
    this.minFontSize = statusBarLyricsMinFontSize,
    this.maxFontSize = statusBarLyricsMaxFontSize,
  });

  factory StatusBarLyricsConfig.fromMap(Map<Object?, Object?> raw) {
    final int width = _intValue(
      raw['widthPercent'],
      statusBarLyricsDefaultWidthPercent,
    ).clamp(statusBarLyricsMinWidthPercent, statusBarLyricsMaxWidthPercent);
    final double font = _doubleValue(
      raw['fontSize'],
      statusBarLyricsDefaultFontSize,
    ).clamp(statusBarLyricsMinFontSize, statusBarLyricsMaxFontSize);
    final double screenWidth = _doubleValue(
      raw['screenWidth'],
      400,
    ).clamp(1, 10000);
    final double screenHeight = _doubleValue(
      raw['screenHeight'],
      800,
    ).clamp(1, 20000);
    final double maxX = _doubleValue(raw['maxX'], 0).clamp(0, double.infinity);
    final double maxYLimit = screenHeight * statusBarLyricsMaxYPercent / 100;
    final double maxY = _doubleValue(
      raw['maxY'],
      maxYLimit,
    ).clamp(0, maxYLimit);
    final double x = _doubleValue(raw['x'], 0).clamp(-maxX, maxX);
    final double y = _doubleValue(raw['y'], 0).clamp(0, maxY);
    return StatusBarLyricsConfig(
      enabled: raw['enabled'] == true,
      permissionGranted: raw['permissionGranted'] == true,
      x: x,
      y: y,
      widthPercent: width,
      fontSize: font,
      textColor: _intValue(
        raw['textColor'],
        statusBarLyricsDefaultTextColor,
      ).clamp(0, 0xFFFFFF),
      textOpacityPercent: _intValue(
        raw['textOpacityPercent'],
        statusBarLyricsDefaultTextOpacityPercent,
      ).clamp(0, 100),
      backgroundColor: _intValue(
        raw['backgroundColor'],
        statusBarLyricsDefaultBackgroundColor,
      ).clamp(0, 0xFFFFFF),
      backgroundOpacityPercent: _intValue(
        raw['backgroundOpacityPercent'],
        statusBarLyricsDefaultBackgroundOpacityPercent,
      ).clamp(0, 100),
      screenWidth: screenWidth,
      screenHeight: screenHeight,
      overlayWidth: _doubleValue(
        raw['overlayWidth'],
        width * 4.0,
      ).clamp(1, 10000),
      overlayHeight: _doubleValue(raw['overlayHeight'], 28).clamp(1, 10000),
      maxX: maxX,
      maxY: maxY,
      minWidthPercent: statusBarLyricsMinWidthPercent,
      maxWidthPercent: statusBarLyricsMaxWidthPercent,
      minFontSize: statusBarLyricsMinFontSize,
      maxFontSize: statusBarLyricsMaxFontSize,
    );
  }

  final bool enabled;
  final bool permissionGranted;
  final double x;
  final double y;
  final int widthPercent;
  final double fontSize;
  final int textColor;
  final int textOpacityPercent;
  final int backgroundColor;
  final int backgroundOpacityPercent;
  final double screenWidth;
  final double screenHeight;
  final double overlayWidth;
  final double overlayHeight;
  final double maxX;
  final double maxY;
  final int minWidthPercent;
  final int maxWidthPercent;
  final double minFontSize;
  final double maxFontSize;

  StatusBarLyricsConfig copyWith({
    bool? enabled,
    bool? permissionGranted,
    double? x,
    double? y,
    int? widthPercent,
    double? fontSize,
    int? textColor,
    int? textOpacityPercent,
    int? backgroundColor,
    int? backgroundOpacityPercent,
    double? screenWidth,
    double? screenHeight,
    double? overlayWidth,
    double? overlayHeight,
    double? maxX,
    double? maxY,
  }) => StatusBarLyricsConfig(
    enabled: enabled ?? this.enabled,
    permissionGranted: permissionGranted ?? this.permissionGranted,
    x: x ?? this.x,
    y: y ?? this.y,
    widthPercent: widthPercent ?? this.widthPercent,
    fontSize: fontSize ?? this.fontSize,
    textColor: textColor ?? this.textColor,
    textOpacityPercent: textOpacityPercent ?? this.textOpacityPercent,
    backgroundColor: backgroundColor ?? this.backgroundColor,
    backgroundOpacityPercent:
        backgroundOpacityPercent ?? this.backgroundOpacityPercent,
    screenWidth: screenWidth ?? this.screenWidth,
    screenHeight: screenHeight ?? this.screenHeight,
    overlayWidth: overlayWidth ?? this.overlayWidth,
    overlayHeight: overlayHeight ?? this.overlayHeight,
    maxX: maxX ?? this.maxX,
    maxY: maxY ?? this.maxY,
    minWidthPercent: minWidthPercent,
    maxWidthPercent: maxWidthPercent,
    minFontSize: minFontSize,
    maxFontSize: maxFontSize,
  );

  @override
  bool operator ==(Object other) =>
      other is StatusBarLyricsConfig &&
      other.enabled == enabled &&
      other.permissionGranted == permissionGranted &&
      other.x == x &&
      other.y == y &&
      other.widthPercent == widthPercent &&
      other.fontSize == fontSize &&
      other.textColor == textColor &&
      other.textOpacityPercent == textOpacityPercent &&
      other.backgroundColor == backgroundColor &&
      other.backgroundOpacityPercent == backgroundOpacityPercent &&
      other.screenWidth == screenWidth &&
      other.screenHeight == screenHeight &&
      other.overlayWidth == overlayWidth &&
      other.overlayHeight == overlayHeight &&
      other.maxX == maxX &&
      other.maxY == maxY;

  @override
  int get hashCode => Object.hash(
    enabled,
    permissionGranted,
    x,
    y,
    widthPercent,
    fontSize,
    textColor,
    textOpacityPercent,
    backgroundColor,
    backgroundOpacityPercent,
    screenWidth,
    screenHeight,
    overlayWidth,
    overlayHeight,
    maxX,
    maxY,
  );
}

double _doubleValue(Object? value, double fallback) {
  if (value is num && value.isFinite) {
    return value.toDouble();
  }
  return fallback;
}

int _intValue(Object? value, int fallback) {
  if (value is num && value.isFinite) {
    return value.round();
  }
  return fallback;
}

/// 跨语言设置端口的 Dart 抽象；测试可注入内存实现。
abstract interface class StatusBarLyricsPort {
  Future<StatusBarLyricsConfig> readConfig();

  /// 开启前由原生侧检查并在需要时发起悬浮窗权限申请。
  Future<StatusBarLyricsConfig> setEnabled(bool enabled);

  Future<StatusBarLyricsConfig> updateConfig({
    double? x,
    double? y,
    int? widthPercent,
    double? fontSize,
    int? textColor,
    int? textOpacityPercent,
    int? backgroundColor,
    int? backgroundOpacityPercent,
  });

  Future<void> updateLyrics(
    String primary,
    String translation, {
    required bool playing,
  });

  Future<void> openSettings();

  Stream<StatusBarLyricsConfig> get configChanges;
}

class MethodChannelStatusBarLyricsPort implements StatusBarLyricsPort {
  MethodChannelStatusBarLyricsPort({
    MethodChannel? channel,
    EventChannel? eventChannel,
  }) : _channel = channel ?? const MethodChannel(statusBarLyricsChannelName),
       _eventChannel =
           eventChannel ?? const EventChannel(statusBarLyricsEventChannelName);

  final MethodChannel _channel;
  final EventChannel _eventChannel;

  @override
  Future<StatusBarLyricsConfig> readConfig() async {
    final Object? raw = await _channel.invokeMethod<Object?>('getConfig');
    return _decodeConfig(raw, 'getConfig');
  }

  @override
  Future<StatusBarLyricsConfig> setEnabled(bool enabled) async {
    final Object? raw = await _channel.invokeMethod<Object?>(
      'setEnabled',
      enabled,
    );
    return _decodeConfig(raw, 'setEnabled');
  }

  @override
  Future<StatusBarLyricsConfig> updateConfig({
    double? x,
    double? y,
    int? widthPercent,
    double? fontSize,
    int? textColor,
    int? textOpacityPercent,
    int? backgroundColor,
    int? backgroundOpacityPercent,
  }) async {
    final Map<String, Object?> arguments = <String, Object?>{
      'x': ?x,
      'y': ?y,
      'widthPercent': ?widthPercent,
      'fontSize': ?fontSize,
      'textColor': ?textColor,
      'textOpacityPercent': ?textOpacityPercent,
      'backgroundColor': ?backgroundColor,
      'backgroundOpacityPercent': ?backgroundOpacityPercent,
    };
    final Object? raw = await _channel.invokeMethod<Object?>(
      'setConfig',
      arguments,
    );
    return _decodeConfig(raw, 'setConfig');
  }

  @override
  Future<void> updateLyrics(
    String primary,
    String translation, {
    required bool playing,
  }) async {
    await _channel.invokeMethod<Object?>('updateLyrics', <String, Object?>{
      'primary': primary,
      'secondary': translation,
      'playing': playing,
    });
  }

  @override
  Future<void> openSettings() async {
    await _channel.invokeMethod<void>('openSettings');
  }

  @override
  Stream<StatusBarLyricsConfig> get configChanges => _eventChannel
      .receiveBroadcastStream()
      .map<StatusBarLyricsConfig>((Object? event) {
        if (event is! Map) {
          throw PlatformException(
            code: 'invalid_event',
            message: '状态栏歌词事件不是配置对象：${event.runtimeType}',
            details: event?.toString(),
          );
        }
        return StatusBarLyricsConfig.fromMap(event);
      });

  StatusBarLyricsConfig _decodeConfig(Object? raw, String method) {
    if (raw is Map) {
      return StatusBarLyricsConfig.fromMap(raw);
    }
    throw PlatformException(
      code: 'invalid_response',
      message: '$method 返回了非配置对象：${raw.runtimeType}',
      details: raw?.toString(),
    );
  }
}

/// 保留平台错误原始 message/code/details，面板不要用固定文案覆盖它们。
String statusBarLyricsErrorText(Object error) {
  if (error is PlatformException) {
    final String message = error.message?.trim() ?? '';
    final String code = error.code.trim();
    final Object? details = error.details;
    if (message.isNotEmpty) {
      final StringBuffer out = StringBuffer(message);
      final String detailText = details?.toString().trim() ?? '';
      if (detailText.isNotEmpty) {
        out.write('（$detailText）');
      }
      if (code.isNotEmpty) {
        out.write(' [$code]');
      }
      return out.toString();
    }
    if (code.isNotEmpty) {
      return 'PlatformException($code)';
    }
  }
  return '$error';
}
