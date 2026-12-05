// 完全模式（过时） Flutter 入口；Android 原生启动门只负责选择 Full/Lite。
import 'basic/basic_app.dart';
import 'core/diagnostics/flutter_bootstrap.dart';

Future<void> main() => runRhineApp(const BasicApp());
