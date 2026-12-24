package rhine.music.database.lite

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.Settings
import android.util.Log
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.EventChannel
import io.flutter.plugin.common.MethodCall
import io.flutter.plugin.common.MethodChannel
import kotlin.math.roundToInt

/**
 * Dart ↔ Android 的状态栏歌词桥。
 *
 * 主 Lite 引擎用 `updateLyrics` 推当前行；独立设置 Activity 用配置/开关方法。
 * 设置页引擎会提前预热，因此 Activity 在引擎启动后再绑定/解绑；只有权限申请
 * 和跨 Activity 跳转需要当前 Activity，其余配置读写只依赖 Application Context。
 * 所有失败都携带原始异常类型和消息返回 PlatformException，不在 Dart 侧收敛成
 * 单一固定文案。
 */
internal class StatusBarLyricsChannel private constructor(
    context: Context,
    private val overlay: StatusBarLyricsOverlay,
) : MethodChannel.MethodCallHandler, EventChannel.StreamHandler {
    private val appContext = context.applicationContext
    private var activity: Activity? = null
    private var methodChannel: MethodChannel? = null
    private var eventChannel: EventChannel? = null
    private var eventSink: EventChannel.EventSink? = null
    private var pendingPermissionResult: MethodChannel.Result? = null
    private var disposed = false

    private val configListener: (StatusBarLyricsConfig) -> Unit = {
        emitConfig()
    }

    fun bind(activity: Activity) {
        this.activity = activity
    }

    fun unbind(activity: Activity) {
        if (this.activity !== activity) {
            return
        }
        this.activity = null
        pendingPermissionResult?.error(
            "activity_destroyed",
            "设置页在悬浮窗权限返回前已关闭",
            null,
        )
        pendingPermissionResult = null
    }

    override fun onMethodCall(call: MethodCall, result: MethodChannel.Result) {
        try {
            when (call.method) {
                "getConfig" -> {
                    val config = overlay.reconcilePermission()
                    result.success(
                        configPayload(config, overlay.isPermissionGranted()),
                    )
                }
                "setEnabled" -> handleSetEnabled(call, result)
                "setConfig" -> handleSetConfig(call, result)
                "updateLyrics" -> handleUpdateLyrics(call, result)
                "openSettings" -> handleOpenSettings(result)
                else -> result.notImplemented()
            }
        } catch (error: StatusBarLyricsException) {
            result.error(error.code, error.message ?: error.code, error.details)
        } catch (error: Throwable) {
            Log.w(TAG, "method ${call.method} failed", error)
            result.error(
                "status_bar_lyrics_failed",
                error.message ?: error.toString(),
                mapOf("exception" to error.javaClass.name),
            )
        }
    }

    private fun handleSetEnabled(
        call: MethodCall,
        result: MethodChannel.Result,
    ) {
        val enabled = call.arguments as? Boolean
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "setEnabled 需要布尔参数，实际为 ${valueType(call.arguments)}",
            )
        if (!enabled) {
            val config = overlay.setEnabled(false)
            result.success(configPayload(config, overlay.isPermissionGranted()))
            return
        }
        if (overlay.isPermissionGranted()) {
            val config = overlay.setEnabled(true)
            result.success(configPayload(config, true))
            return
        }
        requestOverlayPermission(result)
    }

    private fun requestOverlayPermission(result: MethodChannel.Result) {
        if (pendingPermissionResult != null) {
            throw StatusBarLyricsException(
                code = "permission_request_busy",
                message = "上一次悬浮窗权限申请尚未返回，不能重复发起",
            )
        }
        pendingPermissionResult = result
        try {
            launchOverlayPermissionSettings()
        } catch (error: Throwable) {
            pendingPermissionResult = null
            throw error
        }
    }

    private fun launchOverlayPermissionSettings() {
        val host = requireActivity("发起悬浮窗权限申请")
        val packageUri = Uri.parse("package:${appContext.packageName}")
        val intents = listOf(
            Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, packageUri),
            Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION),
        )
        val failures = mutableListOf<Map<String, Any?>>()
        var firstFailure: Throwable? = null
        for (intent in intents) {
            try {
                host.startActivityForResult(intent, REQUEST_OVERLAY_PERMISSION)
                return
            } catch (error: Throwable) {
                if (firstFailure == null) {
                    firstFailure = error
                }
                failures.add(
                    mapOf(
                        "exception" to error.javaClass.name,
                        "message" to (error.message ?: error.toString()),
                    ),
                )
            }
        }
        val summary = failures.joinToString("；") { failure ->
            val type = failure["exception"]?.toString()?.substringAfterLast('.')
            "${type ?: "Throwable"}: ${failure["message"]}"
        }
        val code = when (firstFailure) {
            is ActivityNotFoundException -> "permission_settings_unavailable"
            is SecurityException -> "permission_settings_security"
            else -> "permission_request_failed"
        }
        throw StatusBarLyricsException(
            code = code,
            message = "无法发起悬浮窗权限申请：$summary",
            details = mapOf("failures" to failures),
            cause = firstFailure,
        )
    }

    fun onActivityResult(requestCode: Int, resultCode: Int): Boolean {
        if (requestCode != REQUEST_OVERLAY_PERMISSION) {
            return false
        }
        val pending = pendingPermissionResult ?: return true
        pendingPermissionResult = null
        if (disposed) {
            pending.error("activity_destroyed", "设置页已关闭，权限申请结果被丢弃", null)
            return true
        }
        try {
            val granted = overlay.isPermissionGranted()
            if (!granted) {
                val reason = when (resultCode) {
                    Activity.RESULT_CANCELED -> "用户返回时仍未授予"
                    Activity.RESULT_OK -> "系统返回成功但权限仍未授予"
                    else -> "系统返回 resultCode=$resultCode，权限仍未授予"
                }
                pending.error(
                    "overlay_permission_denied",
                    "悬浮窗权限申请未通过：$reason（Settings.canDrawOverlays=false）",
                    mapOf(
                        "resultCode" to resultCode,
                        "permissionGranted" to false,
                    ),
                )
                return true
            }
            val config = overlay.setEnabled(true)
            pending.success(configPayload(config, true))
        } catch (error: StatusBarLyricsException) {
            pending.error(error.code, error.message ?: error.code, error.details)
        } catch (error: Throwable) {
            Log.w(TAG, "enable after permission failed", error)
            pending.error(
                "overlay_enable_failed",
                error.message ?: error.toString(),
                mapOf("exception" to error.javaClass.name),
            )
        }
        return true
    }

    private fun handleSetConfig(
        call: MethodCall,
        result: MethodChannel.Result,
    ) {
        val arguments = call.arguments as? Map<*, *>
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "setConfig 需要参数表，实际为 ${valueType(call.arguments)}",
            )
        val xDp = optionalFloat(arguments, "x")
        val yDp = optionalFloat(arguments, "y")
        val fontSize = optionalFloat(arguments, "fontSize")
        val width = optionalInt(arguments, "widthPercent")
        val textColor = optionalInt(arguments, "textColor")
        val textOpacity = optionalInt(arguments, "textOpacityPercent")
        val backgroundColor = optionalInt(arguments, "backgroundColor")
        val backgroundOpacity = optionalInt(arguments, "backgroundOpacityPercent")
        if (
            xDp == null &&
            yDp == null &&
            fontSize == null &&
            width == null &&
            textColor == null &&
            textOpacity == null &&
            backgroundColor == null &&
            backgroundOpacity == null
        ) {
            throw StatusBarLyricsException(
                code = "bad_args",
                message =
                    "setConfig 至少需要 x、y、widthPercent、fontSize、textColor、" +
                        "textOpacityPercent、backgroundColor、backgroundOpacityPercent 之一",
            )
        }
        val config = overlay.updateConfig(
            xDp = xDp,
            yDp = yDp,
            widthPercent = width,
            fontSizeSp = fontSize,
            textColor = textColor,
            textOpacityPercent = textOpacity,
            backgroundColor = backgroundColor,
            backgroundOpacityPercent = backgroundOpacity,
        )
        result.success(configPayload(config, overlay.isPermissionGranted()))
    }

    private fun handleUpdateLyrics(
        call: MethodCall,
        result: MethodChannel.Result,
    ) {
        val arguments = call.arguments as? Map<*, *>
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "updateLyrics 需要参数表，实际为 ${valueType(call.arguments)}",
            )
        val primary = arguments["primary"] as? String
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "updateLyrics.primary 需要字符串，实际为 ${valueType(arguments["primary"])}",
            )
        val secondary = arguments["secondary"] as? String
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "updateLyrics.secondary 需要字符串，实际为 ${valueType(arguments["secondary"])}",
            )
        val playing = arguments["playing"] as? Boolean
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "updateLyrics.playing 需要布尔值，实际为 ${valueType(arguments["playing"])}",
            )
        overlay.updateLyrics(primary, secondary, playing)
        result.success(true)
    }

    private fun handleOpenSettings(result: MethodChannel.Result) {
        try {
            val host = requireActivity("打开状态栏歌词设置页")
            val intent = Intent(host, StatusBarLyricsActivity::class.java)
            host.startActivity(intent)
            result.success(true)
        } catch (error: Throwable) {
            throw StatusBarLyricsException(
                code = "settings_launch_failed",
                message = "无法打开状态栏歌词设置 Activity：${error.message ?: error.toString()}",
                details = mapOf("exception" to error.javaClass.name),
                cause = error,
            )
        }
    }

    private fun requireActivity(action: String): Activity {
        return activity ?: throw StatusBarLyricsException(
            code = "activity_unavailable",
            message = "当前没有可用于${action}的 Activity",
        )
    }

    private fun optionalFloat(arguments: Map<*, *>, key: String): Float? {
        if (!arguments.containsKey(key)) {
            return null
        }
        val raw = arguments[key]
        val number = raw as? Number
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "setConfig.$key 需要数值，实际为 ${valueType(raw)}",
            )
        val value = number.toFloat()
        if (!value.isFinite()) {
            throw StatusBarLyricsException(
                code = "bad_args",
                message = "setConfig.$key 不能是 NaN 或 Infinity",
            )
        }
        return value
    }

    private fun optionalInt(arguments: Map<*, *>, key: String): Int? {
        if (!arguments.containsKey(key)) {
            return null
        }
        val raw = arguments[key]
        val number = raw as? Number
            ?: throw StatusBarLyricsException(
                code = "bad_args",
                message = "setConfig.$key 需要数值，实际为 ${valueType(raw)}",
            )
        val value = number.toDouble()
        if (!value.isFinite()) {
            throw StatusBarLyricsException(
                code = "bad_args",
                message = "setConfig.$key 不能是 NaN 或 Infinity",
            )
        }
        return value.roundToInt()
    }

    private fun configPayload(
        config: StatusBarLyricsConfig,
        permissionGranted: Boolean,
    ): Map<String, Any?> {
        val metrics = overlay.metrics()
        return mapOf(
            "enabled" to config.enabled,
            "permissionGranted" to permissionGranted,
            "x" to config.xDp.toDouble(),
            "y" to config.yDp.toDouble(),
            "widthPercent" to config.widthPercent,
            "fontSize" to config.fontSizeSp.toDouble(),
            "textColor" to config.textColor,
            "textOpacityPercent" to config.textOpacityPercent,
            "backgroundColor" to config.backgroundColor,
            "backgroundOpacityPercent" to config.backgroundOpacityPercent,
            "screenWidth" to metrics.screenWidthDp.toDouble(),
            "screenHeight" to metrics.screenHeightDp.toDouble(),
            "overlayWidth" to metrics.overlayWidthDp.toDouble(),
            "overlayHeight" to metrics.overlayHeightDp.toDouble(),
            "maxX" to metrics.maxXDp.toDouble(),
            "maxY" to metrics.maxYDp.toDouble(),
            "minWidthPercent" to StatusBarLyricsLimits.MIN_WIDTH_PERCENT,
            "maxWidthPercent" to StatusBarLyricsLimits.MAX_WIDTH_PERCENT,
            "minFontSize" to StatusBarLyricsLimits.MIN_FONT_SP.toDouble(),
            "maxFontSize" to StatusBarLyricsLimits.MAX_FONT_SP.toDouble(),
        )
    }

    private fun valueType(value: Any?): String =
        value?.javaClass?.name ?: "null"

    override fun onListen(arguments: Any?, events: EventChannel.EventSink?) {
        eventSink = events
        overlay.addListener(configListener)
        emitConfig()
    }

    override fun onCancel(arguments: Any?) {
        overlay.removeListener(configListener)
        eventSink = null
    }

    private fun emitConfig() {
        val sink = eventSink ?: return
        try {
            sink.success(
                configPayload(
                    overlay.currentConfig(),
                    overlay.isPermissionGranted(),
                ),
            )
        } catch (error: StatusBarLyricsException) {
            sink.error(error.code, error.message, error.details)
        } catch (error: Throwable) {
            sink.error(
                "status_bar_lyrics_event_failed",
                error.message ?: error.toString(),
                mapOf("exception" to error.javaClass.name),
            )
        }
    }

    fun dispose() {
        disposed = true
        activity = null
        pendingPermissionResult?.error(
            "activity_destroyed",
            "设置页在悬浮窗权限返回前已关闭",
            null,
        )
        pendingPermissionResult = null
        overlay.removeListener(configListener)
        eventSink = null
        methodChannel?.setMethodCallHandler(null)
        eventChannel?.setStreamHandler(null)
        methodChannel = null
        eventChannel = null
    }

    companion object {
        const val METHOD_CHANNEL = "rhine.music.database/status_bar_lyrics"
        const val EVENT_CHANNEL = "rhine.music.database/status_bar_lyrics/events"
        private const val TAG = "RhineStatusBarLyrics"
        private const val REQUEST_OVERLAY_PERMISSION = 4301

        fun install(
            activity: Activity,
            messenger: BinaryMessenger,
        ): StatusBarLyricsChannel = install(
            context = activity.applicationContext,
            messenger = messenger,
        ).also { it.bind(activity) }

        fun install(
            context: Context,
            messenger: BinaryMessenger,
        ): StatusBarLyricsChannel {
            val channel = StatusBarLyricsChannel(
                context = context.applicationContext,
                overlay = StatusBarLyricsOverlay.get(context.applicationContext),
            )
            channel.methodChannel = MethodChannel(messenger, METHOD_CHANNEL).apply {
                setMethodCallHandler(channel)
            }
            channel.eventChannel = EventChannel(messenger, EVENT_CHANNEL).apply {
                setStreamHandler(channel)
            }
            return channel
        }
    }
}
