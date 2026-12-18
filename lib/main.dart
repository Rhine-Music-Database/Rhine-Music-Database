// [file] main.dart - 区块索引: [run-rhine-app]
// Flutter 启动入口：Android 交接原生宿主，Linux 在当前进程内启动模式。
import 'core/diagnostics/flutter_bootstrap.dart';
import 'entry/platform_entry.dart';

// [run-rhine-app] runRhineApp
Future<void> main() => runRhineApp(const PlatformEntryApp());
