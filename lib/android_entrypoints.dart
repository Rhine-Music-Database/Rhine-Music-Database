// The Android bundle keeps both roots. Neither root imports the other.
import 'lite/main.dart' as lite;
import 'main.dart' as full;

Future<void> main() => full.main();

@pragma('vm:entry-point')
Future<void> liteMain() => lite.main();
