// [file] main.dart - 区块索引: [entry]
// [entry] Lite root；Android 双入口表负责保留。
import '../core/diagnostics/flutter_bootstrap.dart';
import 'app/lite_app.dart';
import 'audio/flick/lite_flick_runtime.dart';

Future<void> main() async {
  await LiteFlickRuntime.instance.ensureInitialized();
  await runRhineApp(const LiteApp());
}
