library;

import 'package:flutter/services.dart';

import 'lite_audio_models.dart';

const String liteAudioChannelName = 'rhine.music.database/lite_audio';

class LiteAudioPayload {
  const LiteAudioPayload({
    required this.eq,
    required this.graphicEq,
    required this.compressor,
    required this.limiter,
    required this.fx,
    required this.convolver,
    required this.extendedVolume,
    required this.antiClip,
  });

  final LiteEqualizerConfig eq;
  final List<double> graphicEq;
  final LiteCompressorConfig compressor;
  final LiteLimiterConfig limiter;
  final LiteFxConfig fx;
  final LiteConvolverConfig convolver;
  final double extendedVolume;
  final bool antiClip;

  factory LiteAudioPayload.forConfig(LiteAudioConfig config) =>
      LiteAudioPayload(
        eq: config.eq,
        graphicEq: config.graphicEq,
        compressor: config.compressor,
        limiter: config.antlClip
            ? config.limiter.copyWith(
                enabled: true,
                ceilingDb: config.limiter.ceilingDb,
              )
            : config.limiter,
        fx: config.fx,
        convolver: config.convolver,
        extendedVolume: config.extendedVolume,
        antiClip: config.antlClip,
      );

  Map<String, Object?> toJson() => <String, Object?>{
    'eq': eq.toJson(),
    'graphicEq': graphicEq,
    'compressor': compressor.toJson(),
    'limiter': limiter.toJson(),
    'fx': fx.toJson(),
    'convolver': convolver.toJson(),
    'extendedVolume': extendedVolume,
    'antiClip': antiClip,
  };
}

abstract interface class LiteAudioPort {
  Future<int?> audioSessionId();

  Future<void> apply(LiteAudioPayload payload);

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
  Future<void> apply(LiteAudioPayload payload) async {
    try {
      await _channel.invokeMethod<void>('apply', payload.toJson());
    } on MissingPluginException {
      return;
    } on PlatformException {
      return;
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
