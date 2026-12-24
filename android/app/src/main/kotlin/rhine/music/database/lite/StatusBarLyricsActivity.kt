package rhine.music.database.lite

import android.content.Intent
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine

/**
 * 状态栏歌词设置独立 Activity。
 *
 * 由 Lite 主设置页经 MethodChannel 显式启动，不嵌入主 Flutter 页面树，也不复用
 * 主引擎；原生浮窗状态与已播放歌词都放在进程级 [StatusBarLyricsOverlay]。
 */
class StatusBarLyricsActivity : FlutterActivity() {
    private var channel: StatusBarLyricsChannel? = null

    override fun getDartEntrypointFunctionName(): String = "statusBarLyricsMain"

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        channel = StatusBarLyricsChannel.install(
            activity = this,
            messenger = flutterEngine.dartExecutor.binaryMessenger,
        )
    }

    override fun onActivityResult(
        requestCode: Int,
        resultCode: Int,
        data: Intent?,
    ) {
        if (channel?.onActivityResult(requestCode, resultCode) == true) {
            return
        }
        super.onActivityResult(requestCode, resultCode, data)
    }

    override fun onDestroy() {
        channel?.dispose()
        channel = null
        super.onDestroy()
    }
}
