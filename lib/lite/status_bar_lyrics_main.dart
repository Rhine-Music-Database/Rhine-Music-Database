import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:shared_preferences/shared_preferences.dart';

import '../data/settings/basic_settings_port.dart';
import 'app/lite_theme.dart';
import 'pages/status_bar_lyrics_page.dart';
import 'status_bar_lyrics/status_bar_lyrics_platform.dart';
import 'widgets/lite_display_scale.dart';

/// Android 独立 Activity 的 Dart 入口（`statusBarLyricsMain`）。
Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  bool dark = false;
  double uiScale = 1;
  try {
    final SharedPreferences preferences = await SharedPreferences.getInstance();
    dark =
        preferences.getString('${basicSettingsPreferencePrefix}theme') ==
        'dark';
    final int? scale = int.tryParse(
      preferences.getString('${basicSettingsPreferencePrefix}lite-ui-scale') ??
          '',
    );
    if (scale != null) {
      uiScale = scale.clamp(50, 300) / 100;
    }
  } on Object {
    // 读取主题/缩放失败时按亮色 100% 启动，设置页本身仍可正常读写配置。
  }
  SystemChrome.setSystemUIOverlayStyle(
    dark ? SystemUiOverlayStyle.light : SystemUiOverlayStyle.dark,
  );
  runApp(StatusBarLyricsApp(dark: dark, uiScale: uiScale));
}

class StatusBarLyricsApp extends StatefulWidget {
  const StatusBarLyricsApp({
    super.key,
    required this.dark,
    required this.uiScale,
    this.port,
  });

  final bool dark;
  final double uiScale;
  final StatusBarLyricsPort? port;

  @override
  State<StatusBarLyricsApp> createState() => _StatusBarLyricsAppState();
}

class _StatusBarLyricsAppState extends State<StatusBarLyricsApp>
    with WidgetsBindingObserver {
  late final StatusBarLyricsPort _port =
      widget.port ?? MethodChannelStatusBarLyricsPort();
  late bool _dark = widget.dark;
  late double _uiScale = widget.uiScale;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    super.dispose();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) {
      unawaited(_refreshAppearance());
    }
  }

  Future<void> _refreshAppearance() async {
    bool dark = _dark;
    double uiScale = _uiScale;
    try {
      final SharedPreferences preferences =
          await SharedPreferences.getInstance();
      await preferences.reload();
      dark =
          preferences.getString('${basicSettingsPreferencePrefix}theme') ==
          'dark';
      final int? scale = int.tryParse(
        preferences.getString(
              '${basicSettingsPreferencePrefix}lite-ui-scale',
            ) ??
            '',
      );
      if (scale != null) {
        uiScale = scale.clamp(50, 300) / 100;
      }
    } on Object {
      // 刷新失败时保持当前外观，不阻塞设置页交互。
    }
    if (!mounted) return;
    SystemChrome.setSystemUIOverlayStyle(
      dark ? SystemUiOverlayStyle.light : SystemUiOverlayStyle.dark,
    );
    if (_dark != dark || _uiScale != uiScale) {
      setState(() {
        _dark = dark;
        _uiScale = uiScale;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      debugShowCheckedModeBanner: false,
      theme: LitePalette.light.theme(Brightness.light),
      darkTheme: LitePalette.dark.theme(Brightness.dark),
      themeMode: _dark ? ThemeMode.dark : ThemeMode.light,
      builder: (BuildContext context, Widget? child) =>
          LiteDisplayScaleViewport(
            scale: _uiScale,
            child: child ?? const SizedBox.shrink(),
          ),
      home: StatusBarLyricsPage(port: _port),
    );
  }
}
