library;

import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';

import '../../basic/platform_playback.dart';
import '../../data/settings/basic_settings_port.dart';
import '../debug/lite_perf.dart';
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
  LiteEngineStatus _engineStatus = const LiteEngineStatus();
  LiteDspStatus _dspStatus = const LiteDspStatus();
  LiteUac2Status _uac2Status = LiteUac2Status.disconnected;
  List<LiteUac2Device> _uac2Devices = const <LiteUac2Device>[];
  bool _loaded = false;
  bool _disposed = false;
  int _applyGeneration = 0;
  int? _lastAppliedSessionId;
  int? _observedAudioGeneration;
  bool _audioListenerAttached = false;
  bool _sessionProbeInFlight = false;
  Timer? _commitTimer;
  Completer<bool>? _commitCompleter;
  Future<bool>? _commitInFlight;

  LiteAudioConfig get config => _config;
  LiteEngineStatus get engineStatus => _engineStatus;
  LiteDspStatus get dspStatus => _dspStatus;
  LiteUac2Status get uac2Status => _uac2Status;
  List<LiteUac2Device> get uac2Devices => _uac2Devices;
  bool get loaded => _loaded;

  Future<void> load() async {
    final Map<String, String> values = await storage.readAll();
    if (_disposed) return;
    final String? raw = values[storageKey];
    _config = LiteAudioConfig.fromJson(raw == null ? null : jsonDecode(raw));
    _loaded = true;
    if (!_audioListenerAttached) {
      audio.addListener(_audioStateChanged);
      _audioListenerAttached = true;
    }
    notifyListeners();
    await refreshUac2();
    await configureEngine();
    await applyDsp();
  }

  Future<bool> update(LiteAudioConfig value) {
    if (_disposed || !_loaded) return Future<bool>.value(false);
    _config = value;
    notifyListeners();
    final Completer<bool> completer =
        _commitCompleter ??= Completer<bool>();
    _commitTimer?.cancel();
    _commitTimer = Timer(const Duration(milliseconds: 80), () {
      unawaited(_commit());
    });
    return completer.future;
  }

  Future<bool> flush() {
    _commitTimer?.cancel();
    _commitTimer = null;
    return _commitInFlight ?? _commit();
  }

  Future<bool> _commit() async {
    final Future<bool>? running = _commitInFlight;
    if (running != null) return running;
    final Completer<bool>? completer = _commitCompleter;
    _commitCompleter = null;
    if (completer == null || _disposed || !_loaded) {
      return false;
    }
    final Stopwatch persistWatch = Stopwatch()..start();
    final Future<bool> operation = _commitNow(completer);
    _commitInFlight = operation;
    try {
      return await operation;
    } finally {
      persistWatch.stop();
      if (kDebugMode) {
        LitePerfMonitor.duration('audio_persist', persistWatch.elapsed);
      }
      if (identical(_commitInFlight, operation)) _commitInFlight = null;
    }
  }

  Future<bool> _commitNow(Completer<bool> completer) async {
    final LiteAudioConfig snapshot = _config;
    final bool written = await storage.write(
      storageKey,
      jsonEncode(snapshot.toJson()),
    );
    if (!written) {
      if (!completer.isCompleted) completer.complete(false);
      return false;
    }
    await uac2.updateSettings(snapshot.uac2);
    await configureEngine();
    await applyDsp();
    if (!completer.isCompleted) completer.complete(true);
    return true;
  }

  Future<void> configureEngine() async {
    if (_disposed || !_loaded) return;
    _engineStatus = await dsp.configureEngine(
      _config.engine,
      deviceId: _config.engine == LiteAudioEngine.usbDac
          ? _uac2Status.deviceId
          : null,
    );
    if (_disposed) return;
    notifyListeners();
  }

  Future<void> manualPause() async {
    if (_disposed || !audio.state.playing) return;
    final int generation = audio.state.generation;
    await LiteAudioFade.pause(
      durationMs: fadeDurationMs ?? _config.fade.durationMs,
      baseVolume: audio.state.volume,
      setVolume: _setAudioVolume,
      pause: () => audio.pause(generation: generation),
    );
  }

  Future<void> manualResume() async {
    if (_disposed || audio.state.playing) return;
    final int generation = audio.state.generation;
    await LiteAudioFade.resume(
      durationMs: fadeDurationMs ?? _config.fade.durationMs,
      baseVolume: audio.state.volume,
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
      _config = _config.copyWith(engine: LiteAudioEngine.androidManaged);
      await storage.write(storageKey, jsonEncode(_config.toJson()));
      await configureEngine();
      await applyDsp();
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
    if (_uac2Status.active) {
      _config = _config.copyWith(engine: LiteAudioEngine.usbDac);
      await storage.write(storageKey, jsonEncode(_config.toJson()));
      await configureEngine();
      await applyDsp();
    }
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
    _lastAppliedSessionId = sessionId;
    final Stopwatch watch = Stopwatch()..start();
    _dspStatus = await dsp.apply(
      buildLiteAudioPayload(_config, audioSessionId: sessionId),
    );
    watch.stop();
    if (kDebugMode) {
      LitePerfMonitor.duration('audio_dsp_apply', watch.elapsed);
      LitePerfMonitor.event('audio_dsp_apply', <String, Object?>{
        'session': sessionId ?? 0,
        'applied': _dspStatus.applied.length,
        'skipped': _dspStatus.skipped.length,
        'us': watch.elapsedMicroseconds,
      });
    }
    if (!_disposed) notifyListeners();
  }

  void _audioStateChanged(BasicAudioState state) {
    if (_disposed || !_loaded) return;
    final bool generationChanged = _observedAudioGeneration != state.generation;
    _observedAudioGeneration = state.generation;
    if (!generationChanged && _lastAppliedSessionId != null) return;
    if (_sessionProbeInFlight) return;
    _sessionProbeInFlight = true;
    unawaited(_applyForCurrentSession());
  }

  Future<void> _applyForCurrentSession() async {
    try {
      final int? sessionId = await dsp.audioSessionId();
      if (_disposed ||
          sessionId == null ||
          sessionId == _lastAppliedSessionId) {
        return;
      }
      await applyDsp();
    } finally {
      _sessionProbeInFlight = false;
    }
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
    if (_audioListenerAttached) {
      audio.removeListener(_audioStateChanged);
      _audioListenerAttached = false;
    }
    _commitTimer?.cancel();
    _commitCompleter?.complete(false);
    _commitCompleter = null;
    super.dispose();
  }
}
