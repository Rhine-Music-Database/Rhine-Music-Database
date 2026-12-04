library;

import 'package:flutter/services.dart';

import 'lite_audio_dsp.dart';
import 'lite_audio_models.dart';

const String liteAudioChannelName = 'rhine.music.database/lite_audio';

abstract interface class LiteAudioPort {
  Future<int?> audioSessionId();

  Future<LiteEngineStatus> configureEngine(
    LiteAudioEngine engine, {
    String? deviceId,
  });

  Future<LiteDspStatus> apply(LiteAudioPayload payload);

  Future<void> release();
}

class MethodChannelLiteAudio implements LiteAudioPort {
  MethodChannelLiteAudio({MethodChannel? channel})
    : _channel = channel ?? const MethodChannel(liteAudioChannelName);

  final MethodChannel _channel;

  @override
  Future<int?> audioSessionId() async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'audioSessionId',
      );
      return value is int && value > 0 ? value : null;
    } on MissingPluginException {
      return null;
    } on PlatformException {
      return null;
    }
  }

  @override
  Future<LiteEngineStatus> configureEngine(
    LiteAudioEngine engine, {
    String? deviceId,
  }) async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'configureEngine',
        <String, Object?>{
          'engine': engine.name,
          'deviceId': deviceId,
        },
      );
      return LiteEngineStatus.fromMap(value);
    } on MissingPluginException {
      return LiteEngineStatus(engine: engine, error: 'Lite 音频通道不可用');
    } on PlatformException catch (error) {
      return LiteEngineStatus(
        engine: engine,
        error: error.message ?? error.code,
      );
    }
  }

  @override
  Future<LiteDspStatus> apply(LiteAudioPayload payload) async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'apply',
        payload.toJson(),
      );
      return LiteDspStatus.fromMap(value);
    } on MissingPluginException {
      return const LiteDspStatus(message: 'Lite 音频通道不可用');
    } on PlatformException {
      return const LiteDspStatus(message: 'Lite 音频效果应用失败');
    }
  }

  @override
  Future<void> release() async {
    try {
      await _channel.invokeMethod<void>('release');
    } on MissingPluginException {
      return;
    } on PlatformException {
      return;
    }
  }
}

abstract interface class LiteUac2Port {
  Future<List<LiteUac2Device>> devices();

  Future<bool> requestPermission(String deviceId);

  Future<LiteUac2Status> route(String deviceId, LiteUac2Settings settings);

  Future<LiteUac2Status> clearRoute();

  Future<void> updateSettings(LiteUac2Settings settings);
}

class MethodChannelLiteUac2 implements LiteUac2Port {
  MethodChannelLiteUac2({MethodChannel? channel})
    : _channel = channel ?? const MethodChannel(liteAudioChannelName);

  final MethodChannel _channel;

  static LiteUac2Device deviceFromMap(Object? value) =>
      LiteUac2Device.fromMap(value);

  @override
  Future<List<LiteUac2Device>> devices() async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>('uac2Devices');
      if (value is! List) return const <LiteUac2Device>[];
      return <LiteUac2Device>[
        for (final Object? item in value)
          if (item is Map) deviceFromMap(item),
      ];
    } on MissingPluginException {
      return const <LiteUac2Device>[];
    } on PlatformException {
      return const <LiteUac2Device>[];
    }
  }

  @override
  Future<bool> requestPermission(String deviceId) async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'uac2Permission',
        <String, Object?>{'deviceId': deviceId},
      );
      return value == true;
    } on MissingPluginException {
      return false;
    } on PlatformException {
      return false;
    }
  }

  @override
  Future<LiteUac2Status> route(
    String deviceId,
    LiteUac2Settings settings,
  ) async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'uac2Route',
        <String, Object?>{'deviceId': deviceId, 'settings': settings.toJson()},
      );
      return LiteUac2Status.fromMap(value);
    } on MissingPluginException {
      return LiteUac2Status.disconnected;
    } on PlatformException catch (error) {
      return LiteUac2Status(error: error.message ?? error.code);
    }
  }

  @override
  Future<LiteUac2Status> clearRoute() async {
    try {
      final Object? value = await _channel.invokeMethod<Object?>(
        'uac2ClearRoute',
      );
      return LiteUac2Status.fromMap(value);
    } on MissingPluginException {
      return LiteUac2Status.disconnected;
    } on PlatformException catch (error) {
      return LiteUac2Status(error: error.message ?? error.code);
    }
  }

  @override
  Future<void> updateSettings(LiteUac2Settings settings) async {
    try {
      await _channel.invokeMethod<void>('uac2Settings', settings.toJson());
    } on MissingPluginException {
      return;
    } on PlatformException {
      return;
    }
  }
}
