// [file] platform_entry.dart - 区块索引: [platform-entry-app] [linux-mode-host]
import 'dart:async';
import 'dart:ui' as ui;

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';

import '../basic/basic_app.dart';
import '../basic/platform_playback.dart';
import '../core/mode/mode_store.dart';
import '../lite/app/lite_app.dart';
import '../lite/audio/flick/lite_flick_audio_port.dart';
import '../platform/linux_platform_services.dart';
import '../platform/linux_plugin_bridge.dart';
import '../platform/linux_window.dart';
import '../platform/gallery.dart';
import '../provider/plugin_bridge.dart';
import 'entry_app.dart';

typedef RhineModeAppBuilder = Widget Function(ModeStore store);

BasicAudioPort _linuxFullAudio() => LiteFlickAudioPort();

const String linuxModeDescription =
    '驻派模式提供完整 HUD 与桌面包入口。\n'
    '行动模式使用 Flutter 独立音频链路，不提供 3D 界面。';

// [platform-entry-app] PlatformEntryApp
/// Chooses the launch surface by target platform.
///
/// Android keeps the native Activity handoff in [EntryApp]. Linux runs the
/// selected Flutter mode in-process because there is no native Activity to
/// launch.
class PlatformEntryApp extends StatelessWidget {
  const PlatformEntryApp({
    super.key,
    this.linuxStore,
    this.fullBuilder,
    this.liteBuilder,
    this.windowPort,
    this.exitApplication,
  });

  final ModeStore? linuxStore;
  final RhineModeAppBuilder? fullBuilder;
  final RhineModeAppBuilder? liteBuilder;
  final LinuxWindowPort? windowPort;
  final Future<void> Function()? exitApplication;

  @override
  Widget build(BuildContext context) {
    if (kIsWeb || defaultTargetPlatform != TargetPlatform.linux) {
      return const EntryApp();
    }
    return LinuxModeHost(
      store: linuxStore ?? const SharedPreferencesModeStore(),
      fullBuilder: fullBuilder,
      liteBuilder: liteBuilder,
      windowPort: windowPort,
      exitApplication: exitApplication,
    );
  }
}

// [linux-mode-host] LinuxModeHost
/// Runs the selected Flutter root directly on Linux.
class LinuxModeHost extends StatefulWidget {
  const LinuxModeHost({
    super.key,
    required this.store,
    this.fullBuilder,
    this.liteBuilder,
    this.windowPort,
    this.exitApplication,
  });

  final ModeStore store;
  final RhineModeAppBuilder? fullBuilder;
  final RhineModeAppBuilder? liteBuilder;
  final LinuxWindowPort? windowPort;
  final Future<void> Function()? exitApplication;

  @override
  State<LinuxModeHost> createState() => _LinuxModeHostState();
}

class _LinuxModeHostState extends State<LinuxModeHost> {
  RhineMode? _mode;
  late final ModeLauncher _launcher = _LinuxModeLauncher(
    onStart: _start,
    onExit: widget.exitApplication ?? _exitApplication,
  );
  late final LinuxBasicSettingsPort _settingsPort = LinuxBasicSettingsPort();
  late final LinuxWindowPort _windowPort =
      widget.windowPort ?? MethodChannelLinuxWindow();
  late final LinuxMediaSessionPort _mediaSessionPort = LinuxMediaSessionPort(
    onQuit: _exitApplication,
    onRaise: _windowPort.raiseWindow,
  );
  PluginBridgeClient? _pluginBridge;

  PluginBridgeClient _ensurePluginBridge() =>
      _pluginBridge ??= PluginBridgeClient(
        backend: LinuxPluginBridgeBackend(),
      );

  Future<void> _start(RhineMode mode) async {
    await widget.store.write(mode);
    if (!mounted) return;
    setState(() => _mode = mode);
  }

  static Future<void> _exitApplication() async {
    await ServicesBinding.instance.exitApplication(ui.AppExitType.required);
  }

  @override
  Widget build(BuildContext context) {
    final RhineMode? mode = _mode;
    if (mode == null) {
      return EntryApp(
        store: widget.store,
        launcher: _launcher,
        modeDescription: linuxModeDescription,
      );
    }
    return switch (mode) {
      RhineMode.full =>
        widget.fullBuilder?.call(widget.store) ??
            BasicApp(
              modeStore: widget.store,
              audioFactory: _linuxFullAudio,
              settingsPort: _settingsPort,
              mediaSessionPort: _mediaSessionPort,
              pluginBridge: _ensurePluginBridge(),
              windowPort: _windowPort,
            ),
      RhineMode.lite =>
        widget.liteBuilder?.call(widget.store) ??
            LiteApp(
              modeStore: widget.store,
              settingsPort: _settingsPort,
              mediaSessionPort: _mediaSessionPort,
              pluginBridge: _ensurePluginBridge(),
              gallery: const GalleryPort(saver: saveLinuxGalleryImage),
            ),
    };
  }

  @override
  void dispose() {
    final PluginBridgeClient? bridge = _pluginBridge;
    if (bridge != null) {
      unawaited(bridge.dispose());
    }
    super.dispose();
  }
}

class _LinuxModeLauncher implements ModeLauncher {
  const _LinuxModeLauncher({required this.onStart, required this.onExit});

  final Future<void> Function(RhineMode mode) onStart;
  final Future<void> Function() onExit;

  @override
  Future<void> start(RhineMode mode) => onStart(mode);

  @override
  Future<void> exit() => onExit();
}
