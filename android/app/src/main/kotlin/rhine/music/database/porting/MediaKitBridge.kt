package rhine.music.database.porting

import android.app.Notification
import android.app.Service
import android.content.Context
import android.content.Intent
import android.os.Build
import android.util.Log
import com.moriafly.mediakit.core.MediaKit
import com.moriafly.mediakit.core.MediaNotificationPost
import com.moriafly.mediakit.core.UnstableMediaKitApi
import com.moriafly.mediakit.core.WakeLockManager
import com.moriafly.mediakit.core.android.AudioSystem
import com.moriafly.mediakit.core.oem.MiPlayAudioSupport

/**
 * media-kit 的唯一直接调用边界。
 *
 * LGPL 模块保持固定提交、原样编译；本项目其余源码只依赖本文件暴露的适配结果。
 * Flutter 侧协议见 lib/platform/media_kit.dart，通道见 MediaKitChannel.kt。
 */
object MediaKitPlatformBridge {
    private const val TAG = "RhineMediaKit"

    /**
     * 用 media-kit 的贪婪启动策略替换单一的 startForegroundService 调用。
     * true 只表示系统已受理启动；通知是否可见仍由 UPDATE/POST_NOTIFICATIONS 决定。
     */
    @OptIn(UnstableMediaKitApi::class)
    fun tryStartService(context: Context, intent: Intent): Boolean {
        return try {
            MediaKit.tryStartService(context, intent) != null
        } catch (failure: Exception) {
            Log.w(TAG, "media-kit service start rejected", failure)
            false
        }
    }

    /**
     * 给 Flutter 的能力快照。所有探测都按失败即未知处理，不让 OEM/Hidden API
     * 差异冒泡成通道异常。
     */
    @OptIn(UnstableMediaKitApi::class)
    fun capabilities(context: Context): Map<String, Any?> {
        val applicationContext = context.applicationContext
        val miPlaySupported = runCatching {
            MiPlayAudioSupport.supportMiPlay(applicationContext)
        }.getOrDefault(false)
        val sampleRateHzMin = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            runCatching { AudioSystem.getSampleRateHzMin() }.getOrNull()
        } else {
            null
        }
        val sampleRateHzMax = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            runCatching { AudioSystem.getSampleRateHzMax() }.getOrNull()
        } else {
            null
        }
        return mapOf(
            "available" to true,
            "serviceLauncher" to "media-kit",
            "notificationLifecycle" to "media-kit",
            "wakeLock" to true,
            "miPlaySupported" to miPlaySupported,
            "sampleRateHzMin" to sampleRateHzMin,
            "sampleRateHzMax" to sampleRateHzMax,
        )
    }
}

/**
 * Service 生命周期内的 media-kit 适配器。
 *
 * media-kit 的媒体通知和唤醒锁 API 都要求主线程；本项目所有调用点也都在主线程。
 */
@OptIn(UnstableMediaKitApi::class)
internal class MediaKitServiceBridge(private val service: Service) {
    private val notificationPost =
        MediaNotificationPost(service, MediaSessionHost.NOTIFICATION_ID)
    private val wakeLockManager = WakeLockManager(service)

    init {
        notificationPost.onForegroundServiceStartNotAllowedException = {
            Log.w(
                "RhineMediaKit",
                "foreground promotion rejected; media-kit retained a normal notification",
            )
        }
        wakeLockManager.setEnabled(true)
    }

    /**
     * 保持现有产品语义：播放、暂停和待机都保持前台通知。
     * media-kit 负责前台提升、失败降级、重复通知和后续停止。
     */
    fun publish(notification: Notification): Boolean {
        return try {
            notificationPost.postNotification(
                notification,
                MediaNotificationPost.Strategy.InForeground,
            )
            true
        } catch (failure: Exception) {
            Log.w("RhineMediaKit", "media-kit notification publish failed", failure)
            false
        }
    }

    fun setPlaying(playing: Boolean) {
        wakeLockManager.setStayAwake(playing)
    }

    fun removeNotification() {
        try {
            notificationPost.removeNotification()
        } catch (failure: Exception) {
            Log.w("RhineMediaKit", "media-kit notification removal failed", failure)
        }
    }

    fun release() {
        wakeLockManager.setStayAwake(false)
        wakeLockManager.setEnabled(false)
    }
}
