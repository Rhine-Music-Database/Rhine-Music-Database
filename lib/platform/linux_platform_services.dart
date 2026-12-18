// [file] linux_platform_services.dart - 区块索引: [linux-settings-host] [linux-settings-port] [linux-media-session]
import 'dart:async';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:package_info_plus/package_info_plus.dart';
import 'package:path_provider/path_provider.dart';
import 'package:shared_preferences/shared_preferences.dart';

import '../data/settings/basic_settings_port.dart';
import 'media_session.dart';

typedef LinuxPackageInfoLoader = Future<PackageInfo> Function();
typedef LinuxProcessRunner =
    Future<ProcessResult> Function(String executable, List<String> arguments);

// [linux-settings-host] LinuxBasicSettingsHostPort
/// Desktop implementation of the settings host capabilities that Android gets
/// from BasicSettingsChannel.kt.
class LinuxBasicSettingsHostPort implements BasicSettingsHostPort {
  const LinuxBasicSettingsHostPort({
    this.loadPackageInfo,
    this.runProcess,
    this.openTimeout = const Duration(seconds: 5),
  });

  final LinuxPackageInfoLoader? loadPackageInfo;
  final LinuxProcessRunner? runProcess;
  final Duration openTimeout;

  @override
  Future<BasicSettingsPackageInfo> packageInfo() async {
    try {
      final PackageInfo info = await (loadPackageInfo ??
          PackageInfo.fromPlatform)();
      return BasicSettingsPackageInfo(
        packageName: info.packageName,
        versionName: info.version,
        versionCode: int.tryParse(info.buildNumber) ?? 0,
        debuggable: kDebugMode,
      );
    } on Object {
      return BasicSettingsPackageInfo.unknown;
    }
  }

  static bool isOpenableUrl(String value) {
    final Uri? uri = Uri.tryParse(value.trim());
    return uri != null &&
        (uri.scheme == 'http' || uri.scheme == 'https') &&
        uri.hasAuthority;
  }

  @override
  Future<bool> openUrl(String url) async {
    final String trimmed = url.trim();
    if (!isOpenableUrl(trimmed)) {
      return false;
    }
    try {
      final ProcessResult result =
          await (runProcess ?? _runXdgOpen)('xdg-open', <String>[trimmed]).timeout(
            openTimeout,
          );
      return result.exitCode == 0;
    } on Object {
      return false;
    }
  }
}

Future<ProcessResult> _runXdgOpen(
  String executable,
  List<String> arguments,
) => Process.run(executable, arguments, runInShell: false);

// [linux-settings-port] LinuxBasicSettingsPort
/// SharedPreferences persistence plus Linux package information and URL opening.
class LinuxBasicSettingsPort implements BasicSettingsPort {
  LinuxBasicSettingsPort({
    Future<SharedPreferences> Function()? preferences,
    BasicSettingsHostPort? host,
  }) : _delegate = SharedPreferencesBasicSettingsPort(
         preferences: preferences,
         host: host ?? const LinuxBasicSettingsHostPort(),
       );

  final SharedPreferencesBasicSettingsPort _delegate;

  @override
  Future<Map<String, String>> readAll() => _delegate.readAll();

  @override
  Future<bool> write(String key, String value) => _delegate.write(key, value);

  @override
  Future<void> remove(String key) => _delegate.remove(key);

  @override
  Future<BasicSettingsPackageInfo> packageInfo() => _delegate.packageInfo();

  @override
  Future<bool> openUrl(String url) => _delegate.openUrl(url);
}

// [linux-media-session] LinuxMediaSessionPort
/// Linux currently has no system media-control integration in this Flutter
/// host. This port keeps media DTO calls harmless while supplying the real
/// application cache directory that artwork caching depends on.
class LinuxMediaSessionPort implements MediaSessionPort {
  LinuxMediaSessionPort({Future<String?> Function()? cacheDirectory})
    : _cacheDirectory = cacheDirectory ?? _defaultLinuxCacheDirectory;

  final Future<String?> Function() _cacheDirectory;

  @override
  Stream<String> get actions => Stream<String>.empty();

  @override
  Future<bool> ensureStarted() async => false;

  @override
  Future<void> update(MediaSessionState state) async {}

  @override
  Future<void> stop() async {}

  @override
  Future<String?> cacheDirectory() async {
    try {
      return await _cacheDirectory();
    } on Object {
      return null;
    }
  }

  @override
  Future<void> dispose() async {}
}

Future<String?> _defaultLinuxCacheDirectory() async {
  final Directory directory = await getApplicationCacheDirectory();
  await directory.create(recursive: true);
  return directory.path;
}
