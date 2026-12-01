// 行动模式入口。Android 的独立构建入口表负责保留此 root。
import '../core/diagnostics/flutter_bootstrap.dart';
import 'app/lite_app.dart';

Future<void> main() => runRhineApp(const LiteApp());
