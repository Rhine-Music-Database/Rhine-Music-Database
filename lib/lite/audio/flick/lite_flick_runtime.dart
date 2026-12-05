library;

import 'package:flutter/foundation.dart';

import '../../flick_bridge/api/audio_api.dart' as rust_audio;
import '../../flick_bridge/frb_generated.dart';

/// Loads the Rust/Oboe engine once for LiteMode.
///
/// FullMode never imports this file, so its MediaPlayer path is untouched.
class LiteFlickRuntime {
  LiteFlickRuntime._();

  static final LiteFlickRuntime instance = LiteFlickRuntime._();

  Future<void>? _initializing;
  bool _initialized = false;

  bool get initialized => _initialized;

  Future<void> ensureInitialized() {
    if (_initialized) return Future<void>.value();
    return _initializing ??= _initialize();
  }

  Future<void> _initialize() async {
    await RustLib.init();
    rust_audio.audioInit();
    rust_audio.audioSetHighResMode(enabled: false);
    rust_audio.audioSetDapBitPerfectEnabled(enabled: true);
    _initialized = true;
    if (kDebugMode) {
      debugPrint('LiteMode: Flick Rust audio engine initialized');
    }
  }
}
