package rhine.music.database.lite

import android.app.Activity
import android.content.Context
import android.os.Handler
import android.os.Looper
import android.util.Log
import io.flutter.FlutterInjector
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.embedding.engine.dart.DartExecutor

/**
 * 状态栏歌词设置页使用的进程级预热引擎。
 *
 * Lite 主页面首帧完成后在后台创建独立引擎并启动 `statusBarLyricsMain`；打开设置
 * Activity 时通过 `provideFlutterEngine` 直接挂载这个已运行引擎，
 * 避免每次点击都等待 native engine、Dart isolate 与插件初始化。
 */
internal object StatusBarLyricsSettingsEngine {
    const val DART_ENTRYPOINT = "statusBarLyricsMain"
    private const val TAG = "RhineStatusBarLyrics"
    private const val WARMUP_DELAY_MS = 200L

    private val mainHandler = Handler(Looper.getMainLooper())
    private var engine: FlutterEngine? = null
    private var channel: StatusBarLyricsChannel? = null

    fun scheduleWarmUp(context: Context) {
        val appContext = context.applicationContext
        mainHandler.postDelayed(
            { warmUp(appContext) },
            WARMUP_DELAY_MS,
        )
    }

    fun warmUp(context: Context) {
        if (engine != null) {
            return
        }
        try {
            getOrCreate(context)
        } catch (error: Throwable) {
            Log.w(TAG, "prewarm settings engine failed", error)
        }
    }

    fun getOrCreate(context: Context): FlutterEngine {
        val existing = engine
        if (existing != null) {
            return existing
        }
        val appContext = context.applicationContext
        val created = FlutterEngine(appContext)
        val installed = StatusBarLyricsChannel.install(
            context = appContext,
            messenger = created.dartExecutor.binaryMessenger,
        )
        try {
            val bundlePath =
                FlutterInjector.instance().flutterLoader().findAppBundlePath()
            created.dartExecutor.executeDartEntrypoint(
                DartExecutor.DartEntrypoint(bundlePath, DART_ENTRYPOINT),
            )
        } catch (error: Throwable) {
            installed.dispose()
            created.destroy()
            throw error
        }
        engine = created
        channel = installed
        return created
    }

    fun bind(activity: Activity): StatusBarLyricsChannel? {
        val installed = channel ?: return null
        installed.bind(activity)
        return installed
    }

    fun unbind(activity: Activity) {
        channel?.unbind(activity)
    }
}
