package rhine.music.database.porting

import android.content.Context
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodChannel

/**
 * Flutter 读取 media-kit 能力快照的只读通道。
 *
 * 播放命令仍走 BasicAudioChannel；媒体控件命令仍走 MediaSessionChannel。
 * 本通道不新增播放器、队列或状态机。
 */
object MediaKitChannel {
    const val METHOD_CHANNEL = "rhine.music.database/media_kit"

    private const val METHOD_CAPABILITIES = "capabilities"

    private var installed: MethodChannel? = null
    private var appContext: Context? = null
    private var cachedCapabilities: Map<String, Any?>? = null
    private var host = java.lang.ref.WeakReference<Any>(null)

    fun install(messenger: BinaryMessenger, context: Context, host: Any? = null) {
        uninstall()
        if (host != null) {
            this.host = java.lang.ref.WeakReference(host)
        }
        appContext = context.applicationContext
        cachedCapabilities = null
        val channel = MethodChannel(messenger, METHOD_CHANNEL)
        installed = channel
        channel.setMethodCallHandler { call, result ->
            when (call.method) {
                METHOD_CAPABILITIES -> {
                    val application = appContext
                    if (application == null) {
                        result.success(
                            mapOf(
                                "available" to false,
                                "serviceLauncher" to "",
                                "notificationLifecycle" to "",
                                "wakeLock" to false,
                                "miPlaySupported" to false,
                                "sampleRateHzMin" to null,
                                "sampleRateHzMax" to null,
                            ),
                        )
                    } else {
                        val capabilities = cachedCapabilities
                            ?: MediaKitPlatformBridge.capabilities(application)
                                .also { cachedCapabilities = it }
                        result.success(capabilities)
                    }
                }

                else -> result.notImplemented()
            }
        }
    }

    fun uninstall(host: Any? = null) {
        if (host != null) {
            val current = this.host.get()
            if (current != null && current !== host) {
                return
            }
        }
        this.host.clear()
        installed?.setMethodCallHandler(null)
        installed = null
        appContext = null
        cachedCapabilities = null
    }
}
