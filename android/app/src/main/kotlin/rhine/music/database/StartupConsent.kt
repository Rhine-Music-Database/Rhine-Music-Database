package rhine.music.database

import android.content.Context
import android.util.Log
import com.tencent.bugly.crashreport.CrashReport

internal sealed interface StartupConsent {
    data object Probe : StartupConsent
    data class Prompt(val region: Int) : StartupConsent
    data class Allowed(val region: Int) : StartupConsent

    companion object {
        fun fromStored(values: Map<String, *>): StartupConsent =
            if (values["granted"] == true) {
                Allowed(values["region"] as? Int ?: GeoIp.REGION_OTHER)
            } else {
                Probe
            }

        fun fromProbe(region: Int): StartupConsent = when (region) {
            GeoIp.REGION_CN, GeoIp.REGION_EU -> Prompt(region)
            else -> Allowed(GeoIp.REGION_OTHER)
        }
    }
}

/** Qt Android 的旧版许可可直接复用。地区探测结果不写入该文件。 */
internal class StartupConsentStore(context: Context) {
    private val preferences = context.getSharedPreferences("rhine-consent", Context.MODE_PRIVATE)

    fun read(): StartupConsent = StartupConsent.fromStored(preferences.all)

    fun grant(region: Int): Boolean {
        if (region != GeoIp.REGION_CN && region != GeoIp.REGION_EU) return false
        if (preferences.edit().putBoolean("granted", true).putInt("region", region).commit()) {
            return read() == StartupConsent.Allowed(region)
        }
        // commit 失败时 Android 仍可能已更新内存，不能让随后创建的 Gate 当作已同意。
        preferences.edit().remove("granted").remove("region").commit()
        return false
    }
}

/** Flutter 的 Clarity 和 Sentry 由业务 Dart 入口在原生启动许可放行后初始化。 */
internal object StartupBugly {
    private var started = false

    fun start(context: Context, region: Int) {
        if (region != GeoIp.REGION_CN || started) return
        started = true
        val application = context.applicationContext
        runCatching {
            val strategy = CrashReport.UserStrategy(application)
            strategy.setEnableNativeCrashMonitor(true)
            CrashReport.initCrashReport(application, "22c01c69b9", false, strategy)
        }.onSuccess {
            Log.i("RhineConsent", "Bugly initialized after consent (CN only)")
        }.onFailure { error ->
            Log.w("RhineConsent", "Bugly initialization failed", error)
        }
    }
}
