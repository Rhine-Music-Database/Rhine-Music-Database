library;

import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';

import '../../basic/platform_playback.dart';
import '../../data/settings/basic_settings_port.dart';
import 'lite_audio_dsp.dart';
import 'lite_audio_fade.dart';
import 'lite_audio_models.dart';
import 'lite_audio_ports.dart';

class LiteAudioLink extends ChangeNotifier {
  LiteAudioLink({
    required this.audio,
    required this.storage,
    required this.dsp,
    required this.uac2,
    this.storageKey = '${basicSettingsPreferencePrefix}lite-audio-config',
    this.fadeDurationMs,
  });

  final BasicAudioPort audio;
  final BasicSettingsPort storage;
  final LiteAudioPort dsp;
  final LiteUac2Port uac2;
  final String storageKey;
  final int? fadeDurationMs;

  LiteAudioConfig _config = const LiteAudioConfig();
  LiteUac2Status _uac2Status = LiteUac2Status.disconnected;
  List<LiteUac2Device> _uac2Devices = const <LiteUac2Device>[];
  bool _loaded = false;
  bool _disposed = false;
  int _applyGeneration = 0;

  LiteAudioConfig get config => _config;
  LiteUac2Status get uac2Status => _uac2Status;
  List<LiteUac2Device> get uac2Devices => _uac2Devices;
  bool get loaded => _loaded;

  Future<void> load() async {
    final Map<String, String> values = await storage.readAll();
    if (_disposed) return;
    final String? raw = values[storageKey];
    _config = LiteAudioConfig.fromJson(raw == null ? null : jsonDecode(raw));
    _loaded = true;
    notifyListeners();
    await refreshUac2();
    await applyDsp();
  }

  Future<bool> update(LiteAudioConfig value) async {
    if (_disposed || !_loaded) return false;
    _config = value;
    notifyListeners();
    final bool written = await storage.write(storageKey, jsonEncode(value.toJson()));
    if (!written) return false;
    await uac2.updateSettings(_config.uac2);
    await applyDsp();
    return true;
  }

  Future<void> manualPause() async {
    if (_disposed || !audio.state.playing) return;
    final int generation = audio.state.generation;
    await LiteAudioFade.pause(
      durationMs: fadeDurationMs ?? _config.fade.durationMs,
      baseVolume: 1,
      setVolume: _setAudioVolume,
      pause: () => audio.pause(generation: generation),
    );
  }

  Future<void> manualResume() async {
    if (_disposed || audio.state.playing) return;
    final int generation = audio.state.generation;
    await LiteAudioFade.resume(
      durationMs: fadeDurationMs ?? _config.fade.durationMs,
      baseVolume: 1,
      play: () => audio.play(generation: generation),
      setVolume: _setAudioVolume,
    );
  }

  Future<List<LiteUac2Device>> refreshUac2() async {
    final List<LiteUac2Device> devices = await uac2.devices();
    if (_disposed) return _uac2Devices;
    _uac2Devices = devices;
    notifyListeners();
    return devices;
  }

  Future<bool> routeUac2(String deviceId) async {
    if (deviceId.isEmpty) {
      _uac2Status = await uac2.clearRoute();
      notifyListeners();
      return true;
    }
    final bool allowed = await uac2.requestPermission(deviceId);
    if (!allowed) {
      _uac2Status = LiteUac2Status(
        deviceId: deviceId,
        error: '需要 USB 权限',
      );
      notifyListeners();
      return false;
    }
    _uac2Status = await uac2.route(deviceId, _config.uac2);
    notifyListeners();
    return _uac2Status.active;
  }

  Future<bool> updateUac2(LiteUac2Settings settings) async {
    final bool changed = await update(_config.copyWith(uac2: settings));
    if (changed && _uac2Status.active) {
      await routeUac2(_uac2Status.deviceId);
    }
    return changed;
  }

  Future<void> applyDsp() async {
    final int generation = ++_applyGeneration;
    final int? sessionId = await dsp.audioSessionId();
    if (_disposed || generation != _applyGeneration) return;
    await dsp.apply(buildLiteAudioPayload(_config, audioSessionId: sessionId));
  }

  Future<void> disposeAudio() async {
    await dsp.release();
    await audio.dispose();
  }

  Future<void> _setAudioVolume(double fraction) async {
    final BasicAudioVolumePort? volume = audio is BasicAudioVolumePort
        ? audio as BasicAudioVolumePort
        : null;
    if (volume != null) {
      await volume.setVolume(fraction);
    }
  }

  @override
  void dispose() {
    _disposed = true;
    super.dispose();
  }
}
