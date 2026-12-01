package rhine.music.database

import android.app.Activity
import android.content.Context
import android.content.Intent
import androidx.core.app.CoreComponentFactory
import java.lang.ref.WeakReference

/** 主线程内的会话选择。设置写盘不会改变当前宿主。 */
internal object ModeLaunchSession {
    private const val FULL_COMPONENT = "rhine.music.database.MainActivity"
    private const val LITE_COMPONENT = "rhine.music.database.lite.MainActivity"
    private var allowed: RhineMode? = null
    private var host: WeakReference<Activity>? = null

    fun modeOf(className: String): RhineMode? = when (className) {
        FULL_COMPONENT -> RhineMode.FULL
        LITE_COMPONENT -> RhineMode.LITE
        else -> null
    }

    fun intent(context: Context, mode: RhineMode): Intent = Intent().setClassName(
        context,
        when (mode) {
            RhineMode.FULL -> FULL_COMPONENT
            RhineMode.LITE -> LITE_COMPONENT
        },
    )

    fun allow(mode: RhineMode) { allowed = mode }

    fun isAllowed(mode: RhineMode): Boolean = allowed == mode

    fun attach(activity: Activity, mode: RhineMode) {
        allow(mode)
        host = WeakReference(activity)
    }

    fun runningMode(): RhineMode? = allowed.takeIf {
        val activity = host?.get()
        activity != null && !activity.isFinishing && !activity.isDestroyed
    }

    fun detach(activity: Activity) {
        if (host?.get() !== activity) return
        host = null
        if (!activity.isChangingConfigurations) allowed = null
    }
}

/** API 28 起，由系统在构造 Activity 之前调用。没有当次模式会话时，旧的最近任务也先走 Gate。 */
class RhineComponentFactory : CoreComponentFactory() {
    override fun instantiateActivity(cl: ClassLoader, className: String, intent: Intent?): Activity {
        val mode = ModeLaunchSession.modeOf(className)
        if (mode != null && !ModeLaunchSession.isAllowed(mode)) {
            return ModeGateActivity().fromRestoredBusiness(mode)
        }
        return super.instantiateActivity(cl, className, intent)
    }
}
