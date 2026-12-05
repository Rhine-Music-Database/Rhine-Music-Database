package rhine.music.database

import android.app.Activity
import android.content.Intent
import io.flutter.plugin.common.BinaryMessenger
import io.flutter.plugin.common.MethodChannel

internal fun launchModeActivity(activity: Activity, mode: RhineMode) {
    ModeLaunchSession.allow(mode)
    val intent = ModeLaunchSession.intent(activity, mode)
    intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP or Intent.FLAG_ACTIVITY_SINGLE_TOP)
    activity.startActivity(intent)
}

internal object EntryLaunchChannel {
    const val NAME = "rhine.music/launch"

    fun install(activity: Activity, messenger: BinaryMessenger): MethodChannel {
        var launching = false
        return MethodChannel(messenger, NAME).apply {
            setMethodCallHandler { call, result ->
                when (call.method) {
                    "start" -> {
                        if (launching || activity.isFinishing || activity.isDestroyed) {
                            result.error("launch-busy", "Mode launch is already in progress", null)
                            return@setMethodCallHandler
                        }
                        val mode = RhineMode.parse(call.arguments)
                        if (mode == null) {
                            result.error("invalid-mode", "Unknown app mode", null)
                            return@setMethodCallHandler
                        }
                        if (!LiteModeStore(activity).write(mode)) {
                            result.error("write-failed", "Could not save app mode", null)
                            return@setMethodCallHandler
                        }
                        launching = true
                        try {
                            launchModeActivity(activity, mode)
                            result.success(null)
                            activity.finish()
                        } catch (error: Throwable) {
                            launching = false
                            result.error("launch-failed", error.message, null)
                        }
                    }
                    "exit" -> {
                        result.success(null)
                        activity.finishAffinity()
                    }
                    else -> result.notImplemented()
                }
            }
        }
    }
}
