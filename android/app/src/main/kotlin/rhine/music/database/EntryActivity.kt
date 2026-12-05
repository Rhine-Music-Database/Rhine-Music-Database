package rhine.music.database

import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

/** Flutter-only launch surface. The selected mode starts a separate Activity. */
class EntryActivity : FlutterActivity() {
    private var modeChannel: MethodChannel? = null
    private var launchChannel: MethodChannel? = null

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        val messenger = flutterEngine.dartExecutor.binaryMessenger
        modeChannel = ModeChannel.install(messenger, applicationContext)
        launchChannel = EntryLaunchChannel.install(this, messenger)
    }

    override fun onDestroy() {
        modeChannel?.setMethodCallHandler(null)
        launchChannel?.setMethodCallHandler(null)
        modeChannel = null
        launchChannel = null
        super.onDestroy()
    }
}
