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
        preferences.getString('${basicSettingsPreferencePrefix}theme') == 'dark';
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

class StatusBarLyricsApp extends StatelessWidget {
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
  Widget build(BuildContext context) {
    final StatusBarLyricsPort lyricsPort =
        port ?? MethodChannelStatusBarLyricsPort();
    return MaterialApp(
      debugShowCheckedModeBanner: false,
      theme: LitePalette.light.theme(Brightness.light),
      darkTheme: LitePalette.dark.theme(Brightness.dark),
      themeMode: dark ? ThemeMode.dark : ThemeMode.light,
      builder: (BuildContext context, Widget? child) =>
          LiteDisplayScaleViewport(
            scale: uiScale,
            child: child ?? const SizedBox.shrink(),
          ),
      home: StatusBarLyricsPage(port: lyricsPort),
    );
  }
}
