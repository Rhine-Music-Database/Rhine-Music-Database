package rhine.music.database.lite

import android.content.Context
import android.content.Intent
import android.util.Log
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine

/**
 * 状态栏歌词设置独立 Activity。
 *
 * 由 Lite 主设置页经 MethodChannel 显式启动，不嵌入主 Flutter 页面树。设置页使用
 * [StatusBarLyricsSettingsEngine] 预热的独立引擎，挂载时再绑定当前 Activity；
 * 原生浮窗状态与已播放歌词都放在进程级 [StatusBarLyricsOverlay]。
 */
class StatusBarLyricsActivity : FlutterActivity() {
    private var channel: StatusBarLyricsChannel? = null
    private var ownsFallbackChannel = false

    override fun getDartEntrypointFunctionName(): String =
        StatusBarLyricsSettingsEngine.DART_ENTRYPOINT

    override fun provideFlutterEngine(context: Context): FlutterEngine? {
        return try {
            StatusBarLyricsSettingsEngine.getOrCreate(context)
        } catch (error: Throwable) {
            Log.w(TAG, "prewarmed settings engine unavailable", error)
            null
        }
    }

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        val managed = StatusBarLyricsSettingsEngine.bind(this)
        if (managed != null) {
            channel = managed
            ownsFallbackChannel = false
            return
        }
        channel = StatusBarLyricsChannel.install(
            activity = this,
            messenger = flutterEngine.dartExecutor.binaryMessenger,
        )
        ownsFallbackChannel = true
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
        if (ownsFallbackChannel) {
            channel?.dispose()
        } else {
            StatusBarLyricsSettingsEngine.unbind(this)
        }
        channel = null
        ownsFallbackChannel = false
        super.onDestroy()
    }

    private companion object {
        const val TAG = "RhineStatusBarLyrics"
    }
}
